#include "websession.hpp"

#include <algorithm>
#include <chrono>

#include "explain.hpp"
#include "json.hpp"
#include "movegen.hpp"
#include "notation.hpp"
#include "prng.hpp"

namespace nega {

namespace {

std::string uci_list(const std::vector<Move>& moves) {
  std::vector<std::string> out;
  for (Move m : moves) out.push_back(m.to_uci());
  return json::str_array(out);
}

}  // namespace

std::string_view to_string(GameStatus s) {
  switch (s) {
    case GameStatus::ONGOING:
      return "ongoing";
    case GameStatus::CHECKMATE:
      return "checkmate";
    case GameStatus::STALEMATE:
      return "stalemate";
    case GameStatus::THREEFOLD:
      return "threefold";
    case GameStatus::FIFTY_MOVES:
      return "fifty_moves";
    case GameStatus::INSUFFICIENT_MATERIAL:
      return "insufficient_material";
  }
  return "ongoing";
}

GameStatus game_status(Position& pos) {
  MoveList legal;
  generate_legal(pos, legal);
  // Checkmate takes precedence over the fifty-move rule (FIDE 9.3).
  if (legal.empty()) return pos.in_check() ? GameStatus::CHECKMATE : GameStatus::STALEMATE;
  if (pos.is_fifty_move_draw()) return GameStatus::FIFTY_MOVES;
  if (pos.is_repetition(0)) return GameStatus::THREEFOLD;
  if (pos.has_insufficient_material()) return GameStatus::INSUFFICIENT_MATERIAL;
  return GameStatus::ONGOING;
}

WebSession::WebSession() = default;

bool WebSession::new_game(std::string_view fen) {
  Position next;
  if (!fen.empty() && fen != "startpos" && !next.set_fen(fen)) return false;
  pos_ = next;
  moves_.clear();
  sans_.clear();
  search_.clear();
  return true;
}

bool WebSession::play(std::string_view uci) {
  const Move m = parse_uci_move(pos_, uci);
  if (m == Move::none()) return false;
  sans_.push_back(move_to_san(pos_, m));
  moves_.push_back(m);
  pos_.make_move(m);
  return true;
}

bool WebSession::undo() {
  if (moves_.empty()) return false;
  pos_.unmake_move(moves_.back());
  moves_.pop_back();
  sans_.pop_back();
  return true;
}

std::string WebSession::state_json() {
  MoveList legal;
  generate_legal(pos_, legal);
  std::vector<std::string> legal_uci;
  for (Move m : legal) legal_uci.push_back(m.to_uci());

  std::string out = "{\"fen\":" + json::str(pos_.fen());
  out += std::string(",\"turn\":\"") + (pos_.side_to_move() == WHITE ? "white" : "black") + "\"";
  out += ",\"status\":" + json::str(to_string(game_status(pos_)));
  out += std::string(",\"in_check\":") + (pos_.in_check() ? "true" : "false");
  out += ",\"legal\":" + json::str_array(legal_uci);
  out += ",\"history\":[";
  for (std::size_t i = 0; i < moves_.size(); ++i) {
    if (i) out += ',';
    out += "{\"uci\":" + json::str(moves_[i].to_uci()) + ",\"san\":" + json::str(sans_[i]) + "}";
  }
  return out + "]}";
}

std::string WebSession::explain_json() const {
  return nega::explain_json(pos_);
}

std::string WebSession::result_json(int depth, Score score, std::uint64_t nodes,
                                    std::int64_t time_ms, const std::vector<Move>& pv) const {
  // Convert to White's point of view. Mate distances must be computed from
  // the side to move's score first: mate_in_moves relies on the ply parity
  // of "I mate" (odd) versus "I get mated" (even).
  const int sign = pos_.side_to_move() == WHITE ? 1 : -1;
  std::string out = "{\"depth\":" + std::to_string(depth);
  out += ",\"nodes\":" + std::to_string(nodes);
  out += ",\"time_ms\":" + std::to_string(time_ms);
  out += is_mate_score(score)
             ? ",\"score\":{\"mate\":" + std::to_string(sign * mate_in_moves(score)) + "}"
             : ",\"score\":{\"cp\":" + std::to_string(sign * score) + "}";
  out += ",\"pv\":" + uci_list(pv);
  out += ",\"pv_san\":" + json::str_array(line_to_san(pos_, pv));
  return out + "}";
}

SearchResult WebSession::noisy_search(const WebSearchParams& params) {
  PRNG rng(params.seed ? params.seed : 1);  // xorshift never leaves state 0
  const int noise = std::max(params.noise_cp, 0);

  SearchLimits limits;
  limits.depth = std::clamp(params.depth - 1, 1, kMaxPly - 2);

  MoveList legal;
  generate_legal(pos_, legal);

  SearchResult best;
  int best_noisy = -kInfinite - 1;
  for (Move m : legal) {
    Position child = pos_;
    child.make_move(m);

    Score score = kDrawScore;
    std::vector<Move> pv = {m};
    const GameStatus status = game_status(child);
    if (status == GameStatus::CHECKMATE) {
      score = kMateScore - 1;
    } else if (status == GameStatus::ONGOING) {
      const SearchResult r = search_.run(child, limits);
      best.nodes += r.nodes;
      // The child's score is from the opponent's side, one ply further from
      // our root: negate it and move mate distances one ply further away.
      score = Score(-r.score);
      if (score >= kMateBound) --score;
      if (score <= -kMateBound) ++score;
      pv.insert(pv.end(), r.pv.begin(), r.pv.end());
    }

    int noisy = score;
    if (!is_mate_score(score)) noisy += int(rng.next() % std::uint64_t(2 * noise + 1)) - noise;
    if (noisy > best_noisy) {
      best_noisy = noisy;
      best.best = m;
      best.score = score;
      best.pv = pv;
    }
  }
  best.depth = limits.depth + 1;
  return best;
}

std::string WebSession::search_json(const WebSearchParams& params, const InfoSink& info) {
  const auto start = std::chrono::steady_clock::now();

  SearchResult result;
  if (params.noise_cp > 0) {
    result = noisy_search(params);
  } else {
    SearchLimits limits;
    limits.depth = std::clamp(params.depth, 1, kMaxPly - 1);
    limits.clock.movetime_ms = std::max<std::int64_t>(params.movetime_ms, 0);
    // Without a single limit the search would never end (there is no
    // "stop" inside a synchronous call).
    if (limits.clock.movetime_ms == 0 && limits.depth >= kMaxPly - 1) {
      limits.clock.movetime_ms = 1000;
    }
    limits.move_overhead_ms = 10;  // no GUI or network in between
    Search::Reporter reporter;
    if (info) {
      reporter = [&](const SearchReport& r) {
        info(result_json(r.depth, r.score, r.nodes, r.time_ms, r.pv));
      };
    }
    result = search_.run(pos_, limits, reporter);
  }

  const std::int64_t time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - start)
                                   .count();
  std::string body = result_json(result.depth, result.score, result.nodes, time_ms, result.pv);
  if (result.best == Move::none())
    return "{\"bestmove\":null,\"bestmove_san\":null," + body.substr(1);
  Position pos = pos_;
  return "{\"bestmove\":" + json::str(result.best.to_uci()) +
         ",\"bestmove_san\":" + json::str(move_to_san(pos, result.best)) + "," + body.substr(1);
}

}  // namespace nega
