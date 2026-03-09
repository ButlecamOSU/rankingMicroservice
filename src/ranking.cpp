#include "ranking.h"
#include <crow.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <unordered_map>
#include <mutex>
#include <algorithm>
#include <fstream>
#include <chrono>
#include <iostream>
#include <vector>
#include <map>
#include <stdexcept>

using json = nlohmann::json;
using namespace std; 

namespace ranking { // ranking engine implementation detaila

json ScoreEvent::toJson() const { // Convert ScoreEvent to JSON for storage or transmission
  json j; // Create a JSON object and populate it with the ScoreEvent fields
  j["playerId"] = playerId; // Required field: playerId
  j["delta"] = delta; // Required field: delta (score change)
  if (idempotencyKey) j["idempotencyKey"] = *idempotencyKey; // Optional field: idempotencyKey (only include if it has a value)
  j["createdAt"] = createdAt; // Optional field: createdAt (timestamp, include even if 0 for consistency)
  return j; // Return the JSON representation of the ScoreEvent
}

ScoreEvent ScoreEvent::fromJson(const json& j) { // Create a ScoreEvent from a JSON object, validating required fields and types
  ScoreEvent ev; // Create an empty ScoreEvent object to populate
  if (!j.contains("playerId") || !j.contains("delta")) { // Validate that required fields are present in the JSON object
    throw invalid_argument("ScoreEvent JSON missing required fields");
  } // Extract required fields from JSON, throwing if they are of the wrong type
  ev.playerId = j.at("playerId").get<string>(); // Extract playerId (string)
  ev.delta = j.at("delta").get<int64_t>(); // Extract delta (int64_t) 
  if (j.contains("idempotencyKey") && !j.at("idempotencyKey").is_null()) // Optional field: idempotencyKey (only set if it exists and is not null)
    ev.idempotencyKey = j.at("idempotencyKey").get<string>(); // Extract idempotencyKey (string)
  if (j.contains("createdAt")) ev.createdAt = j.at("createdAt").get<int64_t>(); // Optional field: createdAt (int64_t), default to 0 if not present
  return ev; // Return the populated ScoreEvent object
}

json PlayerScore::toJson() const { // Convert PlayerScore to JSON for storage or transmission
  json j; // Create a JSON object and populate it with the PlayerScore fields
  j["playerId"] = playerId; // Required field: playerId
  j["score"] = score; // Required field: score (current total score for the player)
  return j; // Return the JSON representation of the PlayerScore
}

PlayerScore PlayerScore::fromJson(const json& j) { // Create a PlayerScore from a JSON object, validating required fields and types
  PlayerScore ps; // Create an empty PlayerScore object to populate
  ps.playerId = j.at("playerId").get<string>(); // Extract playerId (string)
  ps.score = j.at("score").get<int64_t>(); // Extract score (int64_t)
  return ps; // Return the populated PlayerScore object
}

void RankingEngine::applyEvent(const ScoreEvent& ev) { // Apply a ScoreEvent to the in-memory ranking, updating the player's score
  lock_guard<mutex> lock(mutex_); // Lock the mutex to ensure thread-safe access to the scores_ map while updating
  auto it = scores_.find(ev.playerId); // Look up the player's current score in the scores_ map
  if (it == scores_.end()) { // If the player does not exist in the map, add a new entry with the delta as the initial score
    scores_.emplace(ev.playerId, ev.delta); // Insert a new player with the initial score equal to the delta
  } else {// If the player already exists, update their score by adding the delta to their existing score
    it->second += ev.delta; // Update the existing player's score by adding the change of their score
  }
}

vector<PlayerScore> RankingEngine::topN(size_t n) const { // Return the top N players sorted by score descending, with tie-breaking by playerId 
  vector<PlayerScore> out;// Create a vector to hold the PlayerScore objects for sorting and returning
  {
    lock_guard<mutex> lock(mutex_); // Lock the mutex to ensure thread-safe access to the scores_ map while reading
    out.reserve(scores_.size()); // Reserve space in the output vector to avoid unnecessary reallocations while populating it with PlayerScore objects
    for (const auto& kv : scores_) { // Iterate over the scores_ map and convert each playerId and score into a PlayerScore object, adding it to the output vector
      out.push_back(PlayerScore{kv.first, kv.second}); // Create a PlayerScore object for each entry in the scores_ map and add it to the output vector
    }// The output vector now contains all players and their scores, but it is not yet sorted
  }

  sort(out.begin(), out.end(),[](const PlayerScore& a, const PlayerScore& b) {
    if (a.score != b.score) return a.score > b.score; // Primary sort: by score descending (higher scores come first)
    return a.playerId < b.playerId; // Tie-breaker: if scores are equal, sort by playerId
    });

  if (n < out.size()) out.resize(n); // If the requested number of top players (n) is less than the total number of players, resize the output vector to contain only the top N players
  return out; // Return the vector of top N PlayerScore objects, sorted by score and playerId
}

void RankingEngine::loadFromStorage(const vector<PlayerScore>& initial) { // Load initial state from storage by populating the scores_ map with the provided PlayerScore objects, replacing any existing data
  lock_guard<mutex> lock(mutex_); // Lock the mutex to ensure thread-safe access to the scores_ map while updating it with the initial data
  scores_.clear(); // Clear the existing scores_ map to replace it with the new initial data
  for (const auto& ps : initial) scores_[ps.playerId] = ps.score; // Populate the scores_ map with the playerId and PlayerScore in the OG vector, thus loading the state from storage
}

vector<PlayerScore> RankingEngine::snapshot() const { // Export the current state of the ranking engine as a vector of PlayerScore objects, which can be used for persistence or debugging
  vector<PlayerScore> out; // Create a vector to hold the PlayerScore objects representing the current state of the ranking engine
  lock_guard<mutex> lock(mutex_); // Lock the mutex to ensure thread-safe access to the scores_ map while reading its contents to create the snapshot
  out.reserve(scores_.size()); // Reserve space in the output vector to avoid unnecessary reallocations while populating it with PlayerScore objects from the scores_ map
  for (const auto& kv : scores_) out.push_back(PlayerScore{kv.first, kv.second}); // Iterate over the scores_ map and convert each playerId and score into a PlayerScore object, adding it to the output vector to create a snapshot of the current state
  return out; // Return the vector of PlayerScore objects representing the current state of the ranking engine
}

}

