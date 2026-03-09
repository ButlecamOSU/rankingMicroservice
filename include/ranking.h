
#ifndef RANKING_H
#define RANKING_H
#include <nlohmann/json.hpp>
#include <crow.h>
#include <curl/curl.h>
#include <string>
#include <optional>
#include <cstdint>
#include <vector>

using json = nlohmann::json;

using namespace std;

namespace ranking {

struct ScoreEvent {
  string playerId;
  int64_t delta = 0;
  optional<string> idempotencyKey;
  int64_t createdAt = 0;

  json toJson() const;
  static ScoreEvent fromJson(const json& j);
};

struct PlayerScore {
  string playerId;
  int64_t score = 0;

  json toJson() const;
  static PlayerScore fromJson(const json& j);
};

class RankingEngine {
public:

/**
 * @brief Construct a new Ranking Engine object
 * The RankingEngine maintains an in-memory mapping of player IDs to their current scores, allowing for efficient updates and retrieval of top players.
 * 
 */
  RankingEngine() = default;

/**
 * @brief Destroy the RankingEngine object
 * 
 * destructor function for the RankingEngine class. for explicit cleanup.
 * 
 */
  ~RankingEngine() = default;

/**
 * @brief Construct a new Ranking Engine object
 * 
 * creates a new instance of the RankingEngine class. The copy constructor is deleted to prevent copying of the engine
 * 
 * @param other The RankingEngine instance to copy (deleted)
 * @return RankingEngine& A reference to the copied RankingEngine instance (deleted)
 * 
 */
  RankingEngine(const RankingEngine&) = delete;
/**
 * @brief Copy assignment operator for RankingEngine (deleted)  
 * The copy assignment operator is deleted to prevent copying of the engine.
 * 
 * @param other The RankingEngine instance to assign from (deleted)
 * @return RankingEngine& A reference to the assigned RankingEngine instance (deleted)
 * 
 */
  RankingEngine& operator=(const RankingEngine&) = delete;

/**
 * @brief Apply a scoring event to the ranking engine, updating the player's score accordingly.
 * 
 * This method takes a ScoreEvent object, which contains the playerId, the change in score (delta), 
 * and optional fields for idempotency and creation time. It updates the in-memory mapping of player scores based on the event data.
 * @param ev The ScoreEvent to apply, which includes the playerId, score change (delta), and optional idempotencyKey and createdAt timestamp.
 *
 */
  void applyEvent(const ScoreEvent& ev);

/**
 * @brief Return the top N players sorted by score descending.
 * 
 * This method retrieves the top N players based on their scores, sorted in descending order. 
 * In the case of ties in scores, players are further sorted by their playerId in ascending order to ensure a consistent ordering.
 * 
 * @param n The number of top players to return.
 * @return vector<PlayerScore> A vector containing the top N players.
 */
  vector<PlayerScore> topN(size_t n) const;

  /**
   * @brief Load the ranking state from a vector of PlayerScore objects, typically retrieved from storage.
   * 
   * @param initial A vector of PlayerScore objects representing the initial ranking state.
   */
  void loadFromStorage(const vector<PlayerScore>& initial);

  /**
   * @brief Take a snapshot of the current ranking state.
   * 
   * @return vector<PlayerScore> A vector containing the current player scores.
   */
  vector<PlayerScore> snapshot() const;

private:
  // Implementation detail: map playerId -> score
  mutable mutex mutex_;
  unordered_map<string, int64_t> scores_;
};

}

#endif // RANKING_H

