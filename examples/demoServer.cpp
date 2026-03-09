
#include <nlohmann/json.hpp>
#include <crow.h>
#include <curl/curl.h>
#include "ranking.h" 
#include "sqliteStorage.h"
#include "HTTPserver.h"

#include <iostream>
#include <csignal>
#include <atomic>
#include <condition_variable>
#include <mutex>

using namespace std;

using json = nlohmann::json; // For convenience, we can use json directly in this file

using namespace literals; // For using "s" suffix for std::string literals
using ranking::RankingEngine; // For convenience, we can refer to RankingEngine directly without the ranking:: prefix
using ranking::ScoreEvent; // For convenience, we can refer to ScoreEvent directly without the ranking:: prefix

static atomic<bool> g_stop{false}; // Global atomic flag to signal shutdown across threads
static condition_variable g_cv; // Condition variable to allow the main thread to wait until a shutdown signal is received
static mutex g_cv_m; // Mutex to protect access to the condition variable and ensure thread-safe notification of shutdown

void handle_signal(int /*signum*/) { // Signal handler for SIGINT and SIGTERM to initiate graceful shutdown
  g_stop.store(true); // Set the global stop flag to true to signal the main thread that a shutdown has been requested
  g_cv.notify_one(); // Notify the main thread that is waiting on the condition variable to wake up and proceed with shutdown
}

int main(int argc, char** argv) { 
  const string dbPath = (argc > 1) ? argv[1] : "ranking.db"; // path for SQlite database, set to default if not provided in command line
  const unsigned short port = 8080; // port for HTTP server to listen on

  try {
    // Initialize storage and ranking engine
    storage::SQLiteStorage storage(dbPath); //class for interacting with SQLite storage, initialized with the path to the database file
    RankingEngine ranking; // In-memory ranking engine that will be updated with events loaded from storage and new events from the HTTP server

    try { // Load persisted events from storage and apply them to the ranking engine to restore the state from previous runs
      auto persisted = storage.loadAllEvents(); // Load all persisted events from storage as JSON objects
      for (const auto& j : persisted) { // Iterate over each persisted event, convert it from JSON to a ScoreEvent object, and apply it to the ranking engine to restore the state
        // Use the same ScoreEvent type defined in ranking.h
        ScoreEvent ev = ScoreEvent::fromJson(j); // Convert the JSON object to a ScoreEvent object using the fromJson method defined in the ScoreEvent struct
        ranking.applyEvent(ev); // Apply the ScoreEvent to the ranking engine to update the in-memory state with the persisted events
      }
      cout << "Loaded " << persisted.size() << " events from storage.\n"; // Log the number of events loaded from storage
    } catch (const exception& e) {
      cerr << "Warning: failed to load persisted events: " << e.what() << '\n'; // Log a warning if there was an error loading persisted events, but continue running with an empty state
    }

    // Create and start HTTP server (runs background threads inside)
    http::HTTPServer server(ranking, storage); // activate the HTTP server, so that it can handle incoming requests and update the state accordingly
    server.start(port, /*runBlocking=*/false); // Start the HTTP server on the specified port, running in the background so that the main thread can wait for shutdown signals
    cout << "Server listening on port " << port << '\n'; // informs user that the server has started and where it is listening  

    // Install signal handlers for graceful shutdown
    signal(SIGINT, handle_signal); // Register the handle_signal function to be called when a SIGINT signal (e.g., Ctrl+C) is received, allowing for graceful shutdown
#if defined(SIGTERM) // SIGTERM is not available on all platforms (e.g., Windows), so we conditionally compile this part
    signal(SIGTERM, handle_signal); // Register the handle_signal function to be called when a SIGTERM signal is received, allowing for graceful shutdown when the process is asked to terminate
#endif // Wait for shutdown signal (SIGINT or SIGTERM) to be received, at which point the handle_signal function will set the g_stop flag and notify this waiting thread to proceed with shutdown

    // Wait until a signal sets g_stop
    {
      unique_lock<mutex> lk(g_cv_m); // Lock the mutex to safely wait for a shutdown signal
      g_cv.wait(lk, [] { return g_stop.load(); }); // wait on signal handler to set g_stop to true, and wake up this thread to proceed with shutdown
    }

    cout << "Shutdown requested, stopping server...\n";
    server.stop(); // Stop the HTTP server, which will block until all server threads have finished processing and the server has fully shut down
    cout << "Server stopped. Exiting.\n";
    return 0;

  } catch (const exception& e) {
    cerr << "Fatal error: " << e.what() << '\n'; // Log any fatal errors that occur during initialization or runtime, and exit with a non-zero status code to indicate failure
    return 2;
  }
}
