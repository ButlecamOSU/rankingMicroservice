#include "HTTPserver.h"
#include "sqliteStorage.h"
#include "ranking.h"
#include <nlohmann/json.hpp>
#include <crow.h>
#include <curl/curl.h>
#include <thread>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <stdexcept>

using json = nlohmann::json; // For convenience to use json directly in this file

using namespace std;

namespace http { // http server implementation details

using json = nlohmann::json;

static int64_t parseCreatedAtJson(const nlohmann::json& j) { // Helper function to parse the createdAt field from JSON, supporting both numeric timestamps and ISO 8601 strings
  if (j.is_number()) { // If it's a number, assume it's a Unix timestamp in seconds and return it as int64_t
    return j.get<int64_t>(); // Return the numeric timestamp as int64_t
  }
  if (j.is_string()) { // If it's a string, try to parse it as an ISO 8601 datetime (e.g., "2023-01-01T12:00:00Z") and convert to Unix timestamp
    std::string s = j.get<std::string>(); // Get the string value of createdAt from JSON
    std::tm tm = {}; // Initialize a tm struct to hold the parsed time components
    std::istringstream ss(s); // Create a stringstream from the input string to parse the datetime components

    // Try parse "YYYY-MM-DDTHH:MM:SS"
    ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%S"); // Parse the datetime string into the tm struct using the specified format
    if (ss.fail()) { 
      // If there's a trailing 'Z', remove it and try again
      auto pos = s.find('Z');
      if (pos != std::string::npos) { // If 'Z' is found, remove it and try parsing again to support UTC format
        s = s.substr(0, pos); // Remove the 'Z' character from the end of the string
        std::istringstream ss2(s); // Create a new stringstream with the modified string (without 'Z') to parse the datetime components again
        ss2 >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%S"); // Try parsing the datetime string again without the 'Z' character
        if (ss2.fail()) throw std::runtime_error("invalid createdAt format"); // If parsing still fails, throw an error indicating the createdAt format is invalid
      } else { // If there's no 'Z' and parsing failed, the format is invalid
        throw std::runtime_error("invalid createdAt format"); // Throw an error indicating the createdAt format is invalid
      }
    }

    // Convert tm (assumed UTC) to time_t
#if defined(_WIN32) // Windows does not have timegm, but _mkgmtime does the same thing (convert tm in UTC to time_t)
    time_t t = _mkgmtime(&tm); // Convert the tm struct (assumed to be in UTC) to a time_t timestamp using _mkgmtime on Windows
#else // On POSIX systems, we can use timegm to convert tm in UTC to time_t
    time_t t = timegm(&tm); // Convert the tm struct (assumed to be in UTC) to a time_t timestamp using timegm on POSIX systems
#endif // Check if the conversion was successful (timegm returns -1 on failure, but -1 can also be a valid timestamp, so we check errno to distinguish)
    if (t == (time_t)-1) throw std::runtime_error("failed to convert createdAt to epoch"); // If conversion failed, throw an error indicating the createdAt value could not be converted to epoch time
    return static_cast<int64_t>(t); // Return the converted timestamp as int64_t
  }
  throw std::runtime_error("invalid type for createdAt"); // If createdAt is neither a number nor a string, throw an error indicating the type is invalid
}

struct HTTPServer::Impl { // The actual implementation of the HTTP server, hidden behind the Pimpl idiom in the HTTPServer class
  Impl(ranking::RankingEngine& ranking, storage::SQLiteStorage& storage) // Constructor for the Impl struct, which initializes references to the ranking engine and storage, as well as the Crow application and server thread
    : ranking_(ranking), storage_(storage), app(), serverThread() {} // Initialize the Impl struct with references to the ranking engine and storage, and default-construct the Crow application and server thread

  ranking::RankingEngine& ranking_; // Reference to the in-memory ranking engine that will be updated with incoming events and used to serve the top N players
  storage::SQLiteStorage& storage_; // Reference to the SQLite storage that will be used to persist incoming events and load existing events on startup
  crow::SimpleApp app; // The Crow application instance that will be used to define routes and handle incoming HTTP requests
  thread serverThread; // The thread in which the Crow server will run when started in non-blocking mode

  void setup_routes() { // Define the HTTP routes for the server, including a health check endpoint, an endpoint to submit score events, and an endpoint to retrieve the top N players
    CROW_ROUTE(app, "/health").methods("GET"_method) // A simple health check endpoint that returns a JSON response indicating the server is running
    ([](const crow::request&, crow::response& res){ // Define a route for GET requests to "/health" that responds with a JSON object indicating the server is healthy
      res.code = 200; // Set the HTTP status code to 200 OK
      res.set_header("Content-Type", "application/json"); // Set the Content-Type header to indicate that the response body will be JSON
      res.write(R"({"status":"ok"})"); // Write a simple JSON response body indicating the server status is "ok"
      res.end(); // End the response, sending it back to the client
    });

    CROW_ROUTE(app, "/event").methods("POST"_method) // Define a route for POST requests to "/event" that accepts a JSON body representing a ScoreEvent
    ([this](const crow::request& req){ 
      crow::response res; // Create a response object that will be used to send the response back to the client after processing the request
      try {
        if (req.body.empty()) { // If the request body is empty, return a 400 Bad Request response indicating that the body is required
          res.code = 400; // Set the HTTP status code to 400 Bad Request
          res.write(R"({"error":"empty body"})"); 
          return res; 
        }

        auto j = json::parse(req.body); // Parse the request body as JSON, which should represent a ScoreEvent.

        if (!j.contains("playerId") || !j.contains("delta")) { // If the required fields "playerId" or "delta" are missing from the JSON, return a 400 Bad Request response indicating that these fields are required
          res.code = 400; // Set the HTTP status code to 400 Bad Request
          res.write(R"({"error":"missing playerId or delta"})"); // Write a JSON response body indicating the error
          return res; // Return the response to the client
        }

        ranking::ScoreEvent ev; // Create a ScoreEvent object that will be populated with the data from the JSON request body and then applied to the ranking engine and saved to storage
        ev.playerId = j.at("playerId").get<string>(); // Extract the playerId from the JSON and set it in the ScoreEvent object
        ev.delta = j.at("delta").get<int64_t>(); // Extract the delta (score change) from the JSON and set it in the ScoreEvent object
        if (j.contains("idempotencyKey") && !j.at("idempotencyKey").is_null()) // If the JSON contains an "idempotencyKey" field and it is not null, extract it and set it in the ScoreEvent object.
          ev.idempotencyKey = j.at("idempotencyKey").get<string>(); // Extract the idempotencyKey from the JSON and set it in the ScoreEvent object
        if (j.contains("createdAt"))
        {
          try
          {
            ev.createdAt = parseCreatedAtJson(j.at("createdAt")); // If the JSON contains a "createdAt" field, parse it using the helper function to convert it to a Unix timestamp and set it in the ScoreEvent object
          }
          catch (const std::exception &e) // If parsing the createdAt field fails, return a 400 Bad Request response indicating the error
          {
            res.code = 400;
            res.set_header("Content-Type", "application/json"); // Set the Content-Type header to indicate that the response body will be JSON
            nlohmann::json err;
            err["error"] = "invalid createdAt"; // Set the error field in the JSON response to indicate that the createdAt value is invalid
            err["detail"] = e.what(); 
            res.write(err.dump()); // Write the JSON response body containing the error message and details
            return res; // Return the response to the client
          }
        }
        else
        {
          ev.createdAt = 0;
        }

        auto payload = ev.toJson(); // Convert the ScoreEvent object to JSON format 
        storage_.saveEvent(payload, ev.idempotencyKey); // Save the event to storage, using the idempotencyKey to avoid duplicates
        ranking_.applyEvent(ev); // Apply the event to the ranking engine which will update the in-memory scores

        res.code = 201; 
        res.set_header("Content-Type", "application/json"); 
        res.write(R"({"status":"accepted"})");
        return res;
      }
      catch (const json::parse_error &) // If parsing the JSON body fails, return a 400 Bad Request
      {
        res.code = 400;
        res.set_header("Content-Type", "application/json"); 
        res.write(R"({"error":"invalid json"})");
        return res;
      }
      catch (const json::type_error &te)
      {
        res.code = 400;
        res.set_header("Content-Type", "application/json"); // Set the Content-Type header to indicate that the response body will be JSON
        nlohmann::json err;
        err["error"] = "invalid field type";
        err["detail"] = te.what();
        res.write(err.dump()); // Write a JSON response body containing the error message and details about the type error
        return res;
      }
      catch (const exception &e)
      {
        res.code = 500;
        nlohmann::json err;
        err["error"] = std::string("internal error: ") + e.what(); 
        res.set_header("Content-Type", "application/json"); // Set the Content-Type header to indicate that the response body will be JSON
        res.write(err.dump()); // Write a JSON response body containing the error message and details about the internal server error
        return res;
      }

    });

    CROW_ROUTE(app, "/top").methods("GET"_method) // Define a route for GET requests to "/top" that returns the top N players in the ranking as a JSON array, where N can be specified 
    ([this](const crow::request& req){ // Create a response object that will be used to send the response back to the client after processing the request
      crow::response res; // Default to top 10 if "n" parameter is not provided or invalid
      int n = 10;
      if (req.url_params.get("n")) { // If the "n" query parameter is provided, try to parse it as an integer to determine how many top players to return
        try { n = stoi(req.url_params.get("n")); } // Try to convert the "n" parameter to an integer using stoi
        catch (const exception&) { n = 10; } // If parsing fails (e.g., non-integer value), default back to 10
        catch(...) { n = 10; } // Catch any other exceptions that might occur during parsing and default back to 10, ensuring that the server does not crash due to malformed input
      }

      auto top = ranking_.topN(n); // Get the top N players from the ranking engine, which returns a vector of PlayerScore objects representing the top players and their scores
      json out = json::array(); // Create a JSON array that will be populated with the top players' information to be returned in the response body
      for (const auto& ps : top) { // Iterate over the top players and their scores, converting each PlayerScore object to a JSON object and adding it to the output array
        json item;
        item["playerId"] = ps.playerId;
        item["score"] = ps.score;
        out.push_back(item);
      }
      res.code = 200;
      res.set_header("Content-Type", "application/json");
      res.write(out.dump());
      return res;
    });
  }

  void run(unsigned short port, bool runBlocking) { // Set up the HTTP routes and start the Crow server on the specified port, either in blocking(running in the current thread) or non-blocking(running in a separate thread)
    setup_routes(); // Set up the HTTP routes for the server before starting it, so that it can handle incoming requests properly once it is running
    if (runBlocking) {
      app.port(port).multithreaded().run(); // Start the Crow server on the specified port, running in the current thread and multiple concurrent requests handled using multiple threads
    } else {
      serverThread = thread([this, port](){
        app.port(port).multithreaded().run(); //crow server starts on specified port, main thread continues and server runs in background, allowing for shutdown handling in main thread
      });
    }
  }

  void stop() {
    app.stop(); // stops the crow server, run() will return and if server is running seperately it will allow the server thread to finish
    if (serverThread.joinable()) serverThread.join(); //joins sever threads to allow them to finish to avoid potential shutdown issues
  }
};

HTTPServer::HTTPServer(ranking::RankingEngine& ranking, storage::SQLiteStorage& storage) // Constructor for the HTTPServer class
  : impl_(make_unique<Impl>(ranking, storage)), running_(false) {}  // initializes the Impl struct with references to the ranking engine and storage, and sets the running flag to false

HTTPServer::~HTTPServer() { // Destructor for the HTTPServer class
  stop(); // Ensure that the server is stopped when the HTTPServer object is destroyed
}

void HTTPServer::start(unsigned short port, bool runBlocking) { // Start the HTTP server on the specified port, either in blocking or non-blocking mode, and sets running flag to true
  if (running_.exchange(true)) return; // if the server is already running, return to avoid starting it again
  impl_->run(port, runBlocking); // call the run method of impl_ to set up routes and start the crow server in the specified port.
}

void HTTPServer::stop() { // Stop the HTTP server and set the running flag to false
  if (!running_.exchange(false)) return; // if the server is not running, return to avoid trying to stop it again
  impl_->stop(); // call the stop method of impl_ to stop the crow server and join any server threads if necessary
}

bool HTTPServer::isRunning() const noexcept { // Return whether the server is currently running by checking the running flag
  return running_.load(); // Return the current value of the running flag, which indicates whether the server is currently running or not
}

}
