
#ifndef RANKING_HTTP_SERVER_H
#define RANKING_HTTP_SERVER_H

#include "ranking.h"
#include "sqliteStorage.h"
#include <nlohmann/json.hpp>
#include <crow.h>
#include <curl/curl.h>
#include <string>
#include <memory>
#include <atomic>

using json = nlohmann::json;

using namespace std;
namespace http {

using json = nlohmann::json;

/**
* @brief HTTPServer class that handles incoming HTTP requests to update the ranking engine and persist events to storage.
*
* The HTTPServer uses the Crow framework to define routes and handle requests. It provides a route for accepting ScoreEvent updates via POST requests to "/event".
*/
class HTTPServer {
public:
 /**
   * @brief Construct an HTTPServer.
   *
   * The server does not start listening until start() is called.
   *
   * @param ranking Reference to the in-memory ranking engine that will be
   *                updated when events are received. The HTTPServer does not
   *                take ownership; the reference must remain valid for the
   *                lifetime of this HTTPServer instance.
   * @param storage Reference to the SQLiteStorage used for durable event
   *                persistence. The HTTPServer does not take ownership; the
   *                reference must remain valid for the lifetime of this
   *                HTTPServer instance.
   */
  HTTPServer(ranking::RankingEngine& ranking, storage::SQLiteStorage& storage);
  /**
   * @brief Destroy the HTTPServer object
   * The destructor should ensure that the server is stopped and all resources are cleaned up properly.
   * 
   */
  ~HTTPServer();

/**
 * @brief Construct a new HTTPServer object
 * 
 * The HTTPServer is non-copyable to prevent issues with multiple instances trying to manage the same server resources.
 * 
 * @param other The HTTPServer instance to copy (deleted)
 * 
 * @return HTTPServer& A reference to the copied HTTPServer instance (deleted)
 * 
 */
  HTTPServer(const HTTPServer&) = delete;

  /**
   * @brief Copy assignment operator for HTTPServer (deleted)
   * 
   * The HTTPServer is non-copyable to prevent issues with multiple instances trying to manage the same server resources.
   * 
   * @param other The HTTPServer instance to assign from (deleted)
   * 
   * @return HTTPServer& A reference to the assigned HTTPServer instance (deleted)
   * 
   */
  HTTPServer& operator=(const HTTPServer&) = delete;

  /**
   * @brief Start the HTTP server on the specified port.
   *
   * This function will block the calling thread until the server is stopped if runBlocking is true.
   * If runBlocking is false, the server will run in a background thread, allowing the calling thread to continue executing.
   *
   * @param port The port number on which the server should listen for incoming HTTP requests.
   * @param runBlocking If true, this function will block until the server is stopped. If false, it will return immediately after starting the server in a background thread.
   */
  void start(unsigned short port, bool runBlocking = false);

  /**
   * @brief   Stop the HTTP server if it is currently running.
   * This function will block until the server has fully stopped and all resources have been cleaned up.
   * 
   */
  void stop();

  /**
    * @brief Check if the server is currently running.
    *
    * @return true if the server is running, false otherwise.
    */
  bool isRunning() const noexcept;


private:
  struct Impl;
  unique_ptr<Impl> impl_;
  atomic<bool> running_;
};

} // namespace http

#endif // RANKING_HTTP_SERVER_H

