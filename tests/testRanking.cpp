
#include "ranking.h"
#include <iostream>
#include <vector>
#include <string>
#include <cstdlib>

using namespace std;
using ranking::RankingEngine;
using ranking::ScoreEvent;
using ranking::PlayerScore;

static void fail(const string& msg) { // Print a failure message and exit the program with a non-zero status to indicate that a test has failed
  cerr << "FAIL: " << msg << "\n";
  exit(1);
}

static void pass(const string& msg) { // Print a success message to indicate that a test has passed
  cout << "ok: " << msg << "\n";
}

static void assert_eq_int64(int64_t a, int64_t b, const string& msg) { // Assert that two int64_t values are equal, and if not, print a failure message with the expected and actual values
  if (a != b) fail(msg + " (expected " + to_string(b) + ", got " + to_string(a) + ")");// If the values are not equal, call the fail function with a message that includes the expected and actual values for easier debugging
}

static void assert_eq_str(const string& a, const string& b, const string& msg) { // Assert that two strings are equal, and if not, print a failure message with the expected and actual values
  if (a != b) fail(msg + " (expected \"" + b + "\", got \"" + a + "\")"); // If the strings are not equal, call the fail function with a message that includes the expected and actual string values for easier debugging
}

void test_apply_and_topn() {
  RankingEngine engine; // Create a new instance of the RankingEngine to test the applyEvent and topN methods

  // Apply events
  ScoreEvent e1; e1.playerId = "alex"; e1.delta = 10; // Create a ScoreEvent for player "alex" with a score change of +10
  ScoreEvent e2; e2.playerId = "bebop";   e2.delta = 20; // Create a ScoreEvent for player "bebop" with a score change of +20
  ScoreEvent e3; e3.playerId = "Naruto"; e3.delta = 15; // Create a ScoreEvent for player "Naruto" with a score change of +15
  ScoreEvent e4; e4.playerId = "Kakashi"; e4.delta = 5;   // Create a ScoreEvent for player "Kakashi" with a score change of +5
  ScoreEvent e5; e5.playerId = "Gojo";  e5.delta = -3;  // Create a ScoreEvent for player "Gojo" with a score change of -3 (negative delta to test score reduction)

  engine.applyEvent(e1); // Apply the ScoreEvent for "alex" to the ranking engine, which should update alex's score to 10
  engine.applyEvent(e2); // Apply the ScoreEvent for "bebop" to the ranking engine, which should update bebop's score to 20
  engine.applyEvent(e3); // Apply the ScoreEvent for "Naruto" to the ranking engine, which should update Naruto's score to 15 
  engine.applyEvent(e4); // Apply the ScoreEvent for "Kakashi" to the ranking engine, which should update Kakashi's score to 5
  engine.applyEvent(e5); // Apply the ScoreEvent for "Gojo" to the ranking engine, which should update Gojo's score to -3, testing that negative deltas are handled correctly 

  // Top 3 should be: bebop(20), alex(15), Naruto(15) but tie-breaker is playerId ascending
  auto top3 = engine.topN(3); 
  if (top3.size() != 3) fail("topN(3) returned wrong size");

  // Expect order: bebop (20), alex (15), Naruto (15) -> since alex < Naruto, alex before Naruto
  assert_eq_str(top3[0].playerId, "bebop", "top3[0] playerId"); // Assert that the playerId of the top player is "bebop", and if not, print a failure message indicating the expected and actual playerId
  assert_eq_int64(top3[0].score, 20, "top3[0] score");

  assert_eq_str(top3[1].playerId, "alex", "top3[1] playerId"); // Assert that the playerId of the second player is "alex", and if not, print a failure message indicating the expected and actual playerId
  assert_eq_int64(top3[1].score, 15, "top3[1] score");

  assert_eq_str(top3[2].playerId, "Naruto", "top3[2] playerId"); // Assert that the playerId of the third player is "Naruto", and if not, print a failure message indicating the expected and actual playerId
  assert_eq_int64(top3[2].score, 15, "top3[2] score"); 

  pass("applyEvent and topN basic ordering"); // If all assertions pass, print a success message indicating that the applyEvent and topN methods are working correctly for basic ordering and tie-breaking
}

void test_snapshot_and_load() { // Test that the snapshot and loadFromStorage methods correctly preserve the state of the ranking engine, allowing for saving and restoring the state as needed
  RankingEngine engine; // Create a new instance of the RankingEngine to test the snapshot and loadFromStorage methods
  ScoreEvent e1; e1.playerId = "x"; e1.delta = 7; // Create a ScoreEvent for player "x" with a score change of +7, which will be applied to the engine before taking a snapshot to test that the state is preserved
  ScoreEvent e2; e2.playerId = "y"; e2.delta = 3; // Create a ScoreEvent for player "y" with a score change of +3, which will be applied to the engine before taking a snapshot to test that the state is preserved
  engine.applyEvent(e1); // Apply the ScoreEvent for "x" to the ranking engine, which should update x's score to 7
  engine.applyEvent(e2); // Apply the ScoreEvent for "y" to the ranking engine, which should update y's score to 3

  auto snap = engine.snapshot(); // Take a snapshot of the current state of the ranking engine, which should capture the scores for players "x" and "y"
  if (snap.size() != 2) fail("snapshot size mismatch");

  // Create a new engine and load from snapshot
  RankingEngine engine2; // Create a new instance of the RankingEngine to load the snapshot into, which should restore the state of the original engine including the scores for players "x" and "y"
  engine2.loadFromStorage(snap); // Load the snapshot into the new engine, which should populate the new engine's state with the scores from the snapshot

  auto top = engine2.topN(10); // Get the top players from the new engine after loading the snapshot
  if (top.size() != 2) fail("loaded engine top size mismatch");

  // Verify values preserved
  for (const auto& ps : top) {
    if (ps.playerId == "x") assert_eq_int64(ps.score, 7, "loaded score for x"); // Assert that the score for player "x" in the loaded engine is 7, if not print actual scores
    else if (ps.playerId == "y") assert_eq_int64(ps.score, 3, "loaded score for y"); // Assert that the score for player "y" in the loaded engine is 3, if not print actual scores
    else fail("unexpected player in loaded snapshot: " + ps.playerId); // If there is an unexpected player in the loaded snapshot, print a failure message 
  }

  pass("snapshot and loadFromStorage preserve scores");
}

void test_topn_limits() { // Test edge cases for the topN method, such as requesting more players than exist, requesting zero players, and ensuring that the method handles these cases gracefully without errors
  RankingEngine engine;
  // no players yet
  auto empty = engine.topN(5); // Request the top 5 players from an empty ranking engine 
  if (!empty.empty()) fail("topN on empty engine should return empty vector");

  // Add one player
  ScoreEvent e; e.playerId = "solo"; e.delta = 1; // Create a ScoreEvent for player "solo" with a score change of +1,
  engine.applyEvent(e); // Apply the ScoreEvent for "solo" to the ranking engine, which should update solo's score to 1

  auto t1 = engine.topN(0); // request 0 -> should return empty
  if (!t1.empty()) fail("topN(0) should return empty"); // Request the top 0 players from the ranking engine 

  auto t2 = engine.topN(10); // request more than available -> return available
  if (t2.size() != 1) fail("topN larger than size should return available entries"); // Request the top 10 players from the ranking engine 

  pass("topN edge cases"); // If all assertions pass, print a success message
}

int main() {
  try {
    test_apply_and_topn(); // Test the applyEvent and topN methods of the RankingEngine to ensure that they correctly update scores and return the top players in the correct order
    test_snapshot_and_load(); // Test the snapshot and loadFromStorage methods of the RankingEngine to ensure that they correctly preserve and restore the state of the engine, allowing for saving and loading of player scores
    test_topn_limits(); // Test edge cases for the topN method to ensure that it handles requests for more players than exist, zero players, and other edge cases gracefully without errors
  } catch (const exception& ex) {
    cerr << "Unhandled exception in tests: " << ex.what() << "\n"; // If any unhandled exceptions occur during the tests, print an error message with the exception details and exit with a non-zero status code to indicate failure
    return 2;
  }

  cout << "All tests passed.\n";
  return 0;
}
