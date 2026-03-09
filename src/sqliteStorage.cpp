#include "sqliteStorage.h"
#include <sqlite3.h>
#include <crow.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;
using namespace std;

namespace storage {

SQLiteStorage::SQLiteStorage(const string& dbPath) // Constructor for the SQLiteStorage class, initializes the database path and opens the database connection
  : dbPath_(dbPath), db_(nullptr) // Initialize db_ to nullptr, will be set in open()
{
  open(); // Open the SQLite database connection, creating the file if it does not exist
  ensureSchema(); // Ensure that the required database schema (tables, indexes) exists, creating it if necessary
}

SQLiteStorage::~SQLiteStorage() // Destructor for the SQLiteStorage class, closes the database connection if it is open
{
  lock_guard<mutex> lk(mutex_); // Lock the mutex to ensure thread-safe access to the database connection while closing
  if (db_) { // If the database connection is open, close it to release resources
    sqlite3_close(db_); // Close the SQLite database connection to release resources
    db_ = nullptr; // Set db_ to nullptr to indicate that the connection is closed
  }
}

void SQLiteStorage::open() // Open the SQLite database connection, creating the file if it does not exist, and set db_ to the opened connection
{
  lock_guard<mutex> lk(mutex_); // Lock the mutex to ensure thread-safe access to the database connection while opening
  if (db_) return; // If the database connection is already open, return to avoid opening it again

  int rc = sqlite3_open(dbPath_.c_str(), &db_); // Open the SQLite database connection, creating the file if it does not exist, and set db_ to the opened connection
  if (rc != SQLITE_OK) { // If there was an error opening the database, throw an exception with the error message
    string msg = "Failed to open SQLite DB: "; // Start constructing the error message
    msg += sqlite3_errmsg(db_); // Append the error message from SQLite to provide details about why the connection failed
    sqlite3_close(db_); // Close the database connection if it was partially opened to clean up resources
    db_ = nullptr; // Set db_ to nullptr to indicate that the connection is not open
    throw runtime_error(msg); // Throw a runtime error with the constructed error message to indicate that the database connection failed
  }

  // Use WAL for better concurrency
  sqlite3_exec(db_, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr); // Set the journal mode to Write-Ahead Logging (WAL) for better concurrency and performance when multiple threads are accessing the database
  sqlite3_exec(db_, "PRAGMA foreign_keys=ON;", nullptr, nullptr, nullptr); // Enable foreign key constraints in SQLite to ensure referential integrity if any foreign keys are used in the schema
}

void SQLiteStorage::ensureSchema() // Ensure that the required database schema (tables, indexes) exists, creating it if necessary, to prepare the database for storing events
{
  // Create table if missing. This is idempotent.
  const char* create_sql = // SQL statement to create the events table if it does not already exist, with columns for id, idempotency_key, payload, and created_at, and an index on created_at for efficient querying of events in chronological order
    "CREATE TABLE IF NOT EXISTS events ("
    "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  idempotency_key TEXT UNIQUE,"
    "  payload TEXT NOT NULL,"
    "  created_at INTEGER NOT NULL"
    ");"
    "CREATE INDEX IF NOT EXISTS idx_events_created_at ON events(created_at DESC);";

  lock_guard<mutex> lk(mutex_); // Lock the mutex to ensure thread-safe access to the database connection while ensuring the schema exists
  char* err = nullptr; // Execute the SQL statement to create the events table and index if they do not already exist, and check for errors
  int rc = sqlite3_exec(db_, create_sql, nullptr, nullptr, &err); // Execute the SQL statement to create the events table and index if they do not already exist, and check for errors
  if (rc != SQLITE_OK) { // If there was an error executing the SQL statement to create the schema, throw an exception with the error message
    string msg = "Failed to create schema: "; // Start constructing the error message
    if (err) { msg += err; sqlite3_free(err); } // Append the error message from SQLite to provide details about why the schema creation failed, and free the error message string allocated by SQLite
    throw runtime_error(msg); // Throw a runtime error with the constructed error message to indicate that ensuring the database schema failed
  }
}

bool SQLiteStorage::hasIdempotencyKey(const string& key) // Check if the given idempotency key already exists in the database, returning true if it does and false if it does not, to support idempotent event handling
{
  if (key.empty()) return false; // If the key is empty, treat it as not existing to avoid potential issues with empty keys, which are not valid idempotency keys

  const char* sql = "SELECT 1 FROM events WHERE idempotency_key = ? LIMIT 1;";
  lock_guard<mutex> lk(mutex_);

  sqlite3_stmt* stmt = nullptr; // Prepare the SQL statement to check for the existence of the idempotency key, and check for errors
  int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr); // Prepare the SQL statement to check for the existence of the idempotency key, and check for errors
  if (rc != SQLITE_OK) {
    if (stmt) sqlite3_finalize(stmt); // If the statement was prepared but there was an error, finalize it to clean up resources
    throw runtime_error("Failed to prepare idempotency check statement");
  }

  sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT); // Bind the idempotency key to the SQL statement parameter

  rc = sqlite3_step(stmt); // Execute the SQL statement and check if a row was returned, which indicates that the idempotency key exists in the database
  bool exists = (rc == SQLITE_ROW); // If a matching row was found, the idempotency key exists

  sqlite3_finalize(stmt); // Finalize the SQL statement to clean up resources
  return exists; // Return if idempotency key exists in the database
}

void SQLiteStorage::saveEvent(const json& payload, const optional<string>& idempotencyKey) // Save the given event payload to the database, and throw exceptions if there are any errors during the process
{
  // If idempotency key provided and already exists, treat as no-op
  if (idempotencyKey && hasIdempotencyKey(*idempotencyKey)) { 
    return; // If an idempotency key is provided and it already exists in the database, return early to avoid inserting a duplicate event
  }

  const char* insert_sql =
    "INSERT INTO events (idempotency_key, payload, created_at) VALUES (?, ?, ?);";

  lock_guard<mutex> lk(mutex_); // Lock the mutex to ensure thread-safe access to the database connection while saving the event
  sqlite3_stmt* stmt = nullptr; // Prepare the SQL statement to insert the event into the database, and check for errors
  int rc = sqlite3_prepare_v2(db_, insert_sql, -1, &stmt, nullptr); // Prepare the SQL statement to insert the event into the database, and check for errors
  if (rc != SQLITE_OK) { 
    if (stmt) sqlite3_finalize(stmt); // If the statement was prepared but there was an error, finalize it to clean up resources
    throw runtime_error("Failed to prepare insert statement");
  }

  // Bind idempotency key (or NULL)
  if (!idempotencyKey) {
    sqlite3_bind_null(stmt, 1); // If no idempotency key is provided, bind NULL to the SQL statement parameter for the idempotency key
  } else {
    sqlite3_bind_text(stmt, 1, idempotencyKey->c_str(), -1, SQLITE_TRANSIENT); // If an idempotency key is provided, bind it to the SQL statement parameter for the idempotency key
  }

  string payloadStr = payload.dump(); // Serialize the JSON payload to a string, stored in database and bound to the SQL statement parameter for the payload
  sqlite3_bind_text(stmt, 2, payloadStr.c_str(), -1, SQLITE_TRANSIENT); // Bind the serialized JSON payload to the SQL statement parameter for the payload

  // created_at as unix epoch seconds
  auto now = chrono::system_clock::now(); //creates timestamp for the event created for the payload
  auto secs = chrono::duration_cast<chrono::seconds>(now.time_since_epoch()).count(); // convert the timestamp to unix epoch seconds
  sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(secs)); // Bind the created_at timestamp to the SQL statement parameter for the created_at column

  // Execute inside a transaction for safety
  char* err = nullptr; // Begin a transaction to ensure that the insert operation is atomic, and check for errors
  rc = sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, &err); // Begin a transaction to ensure that the insert operation is atomic, and check for errors
  if (rc != SQLITE_OK) {
    if (err) { sqlite3_free(err); } //throw exception if error occured and free error message string allocated by SQLite
    sqlite3_finalize(stmt); // Finalize the SQL statement to clean up resources
    throw runtime_error("Failed to begin transaction for insert");
  }

  rc = sqlite3_step(stmt); // Execute the SQL statement to insert the event into the database, and check for errors
  if (rc != SQLITE_DONE) {
    sqlite3_finalize(stmt); // Finalize the SQL statement to clean up resources
    sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr); // Roll back the transaction if there was an error executing the insert statement to database being left in an inconsistent state
    throw runtime_error("Failed to execute insert statement"); // Throw an exception to indicate that saving the event failed due to an error executing the insert statement
  }

  sqlite3_finalize(stmt); // Finalize the SQL statement to clean up resources after executing the insert statement

  rc = sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, &err); // Commit the transaction to save the changes to the database, and check for errors
  if (rc != SQLITE_OK) {
    if (err) { sqlite3_free(err); }
    sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
    throw runtime_error("Failed to commit transaction for insert");
  }
}

vector<json> SQLiteStorage::loadAllEvents() // Load all events from the database, returning them as a vector of JSON objects, and throw exceptions if there are any errors during the process
{
  const char* sql = "SELECT payload FROM events ORDER BY created_at ASC;";
  vector<json> out; // Vector to hold the loaded events as JSON objects, which will be returned to the caller

  lock_guard<mutex> lk(mutex_); // Lock the mutex to ensure thread-safe access to the database connection while loading events from the database
  sqlite3_stmt* stmt = nullptr; // Prepare the SQL statement to select all event payloads from the database, ordered by created_at ascending, and check for errors
  int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr); 
  if (rc != SQLITE_OK) {
    if (stmt) sqlite3_finalize(stmt);
    throw runtime_error("Failed to prepare select statement");
  }

  while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) { // Iterate over the payloads of all events in the database returned by the SQL query, and convert each payload from a string to a JSON object, adding it to the output vector
    const unsigned char* txt = sqlite3_column_text(stmt, 0); // Get the payload column from the current row of the result set, which is a string containing the JSON representation of the event payload
    if (txt) {
      try {
        json j = json::parse(reinterpret_cast<const char*>(txt)); // parse the payload string as json, and add it to the output vector
        out.push_back(move(j)); // add the parsed json object to output vector avoiding unnecessary copies by moving it
      } catch (const exception& e) {
        // Skip malformed payloads but continue loading others
      }
    }
  }

  sqlite3_finalize(stmt); // Finalize the SQL statement to clean up resources after iterating over the result set
  return out; // Return the vector of JSON objects representing the loaded events from the database
}

} 
