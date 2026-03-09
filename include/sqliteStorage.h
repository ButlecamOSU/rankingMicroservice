
#ifndef RANKING_SQLITE_STORAGE_H
#define RANKING_SQLITE_STORAGE_H
#include <nlohmann/json.hpp>
#include <crow.h>
#include <curl/curl.h>
#include <string>
#include <vector>
#include <mutex>
#include <memory>
#include <optional>

using namespace std;
using json = nlohmann::json;
struct sqlite3; // forward-declare

namespace storage {

using json = nlohmann::json;

/**
 * @brief SQLiteStorage class that provides methods for saving and loading events to and from a SQLite database.
 * The SQLiteStorage class manages a connection to a SQLite database, ensuring that the required schema exists,
 * and provides thread-safe methods for saving events (as JSON) 
 * and loading all events from the database. It also supports checking for existing idempotency keys to prevent duplicate event processing.
 */
struct ScoreEvent {
  string playerId;
  int64_t delta = 0;
  optional<string> idempotencyKey;
  int64_t createdAt = 0;
  json toJson() const;
  static ScoreEvent fromJson(const json& j);
};
/**
 * @brief SQLiteStorage class that provides methods for saving and loading events to and from a SQLite database.
 * The SQLiteStorage class manages a connection to a SQLite database, ensuring that the required schema exists,
 * 
 */
class SQLiteStorage {
public:

/**
 * @brief Construct a new SQLiteStorage object
 * 
 * The constructor initializes the SQLiteStorage by opening a connection to the specified SQLite database file and ensuring that the required schema (tables, indexes) exists. 
 * If the database file does not exist, it will be created. 
 * The constructor throws exceptions if there are any errors during the initialization process, such as failing to open the database or create the schema.
 * 
 * @param dbPath The file path to the SQLite database file. If the file does not exist, it will be created.
 * The SQLiteStorage will manage the connection to this database and ensure that the required schema exists for storing events. 
 * 
 */
  explicit SQLiteStorage(const string& dbPath);

/**
 * @brief Destroy the SQLiteStorage object
 * 
 * The destructor for the SQLiteStorage class ensures that the database connection is properly closed when the object is destroyed.
 */
  ~SQLiteStorage();

/**
 * @brief Construct a new SQLiteStorage object
 * 
 * The SQLiteStorage class is non-copy
 * copyable to prevent issues with multiple instances trying to manage the same database connection.
 * 
 * @param other The SQLiteStorage instance to copy (deleted)
 * @return SQLiteStorage& A reference to the copied SQLiteStorage instance (deleted)
 * 
 */
  SQLiteStorage(const SQLiteStorage&) = delete;

/**
 * @brief Copy assignment operator for SQLiteStorage (deleted)
 * 
 * The SQLiteStorage class is non-copy
 * copyable to prevent issues with multiple instances trying to manage the same database connection.
 * 
 * @param other The SQLiteStorage instance to assign from (deleted)
 * @return SQLiteStorage& 
 */
  SQLiteStorage& operator=(const SQLiteStorage&) = delete;
/**
 * @brief Save an event to the database, with optional idempotency key to prevent duplicates.
 * 
 * This method saves the given event payload (as JSON) to the database. If an idempotency key is provided, 
 * it first checks if an event with that key already exists in the database. 
 * If it does, the method returns early without saving a duplicate event. 
 * If the idempotency key does not exist or is not provided, the method proceeds to save the event to the database, 
 * including the payload and a timestamp for when the event was created. 
 * 
 * @param payload The event data to be saved, represented as a JSON object. This payload will be serialized and stored in the database. 
 * @param idempotencyKey An optional string that serves as an idempotency key for the event. 
 * If provided, the method will check if an event with this key already exists in the database and skip saving if it does to prevent duplicates.
 * 
 */
  void saveEvent(const json& payload, const optional<string>& idempotencyKey = nullopt);

/**
 * @brief Load all events from the database, returning them as a vector of JSON objects.
 * This method retrieves all events stored in the database, ordered by their creation time in ascending order.
 * 
 * @return vector<json> 
 */
  vector<json> loadAllEvents();

/**
 * @brief Check if an event with the given idempotency key already exists in the database.
 * 
 * @param key The idempotency key to check for in the database. This key is used to identify unique events and prevent duplicates.
 * 
 * @return true If an event with the given key exists in the database.
 * @return false If no event with the given key exists in the database.
 */
  bool hasIdempotencyKey(const string& key);

private:
  // members expected by your .cpp
  string dbPath_;
  sqlite3* db_;
  mutex mutex_;

/**
 * @brief Open the database connection
 * This method opens a connection to the SQLite database specified by dbPath_. It is called during the initialization of the SQLiteStorage object.
 * 
 * 
 */
  void open();

/**
 * @brief Ensure that the required database schema exists
 * This method checks if the necessary tables and indexes for storing events exist in the database, and creates them if they do not.
 */
  void ensureSchema();
};

} 

#endif // RANKING_SQLITE_STORAGE_H

