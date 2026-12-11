#pragma once

// Static evaluation: a hand-crafted, *explainable* score for a position.
//
// Every evaluation term is accumulated separately, per colour, as a pair of
// middlegame/endgame values. The final score is assembled from those parts,
// so the breakdown that `explain` shows is not a reconstruction: it is the
// exact arithmetic the search itself uses.
//
// Tapering: a term often matters differently in the middlegame and the
// endgame (a centralised king is bad early and good late). Each term has an
// (mg, eg) pair, and the game phase (from the remaining pieces) blends them:
//
//   tapered = (mg * phase + eg * (24 - phase)) / 24
//
// Each term is tapered on its own and the final score is the sum of the
// tapered terms. Summing first and tapering once would round differently,
// and the parts would no longer add up exactly to the total.

#include <cstdint>

#include "position.hpp"
#include "types.hpp"

namespace nega {

// Scores are in centipawns.
using Score = int;

struct ScorePair {
  int mg = 0;
  int eg = 0;

  constexpr ScorePair() = default;
  constexpr ScorePair(int m, int e) : mg(m), eg(e) {}

  constexpr ScorePair operator+(ScorePair o) const { return {mg + o.mg, eg + o.eg}; }
  constexpr ScorePair operator-(ScorePair o) const { return {mg - o.mg, eg - o.eg}; }
  constexpr ScorePair operator*(int k) const { return {mg * k, eg * k}; }
  constexpr ScorePair& operator+=(ScorePair o) { return *this = *this + o; }
  constexpr ScorePair& operator-=(ScorePair o) { return *this = *this - o; }
  constexpr bool operator==(const ScorePair&) const = default;
};

// The named components of the evaluation.
enum Term : int {
  TERM_MATERIAL,
  TERM_PST,  // piece placement
  TERM_DOUBLED_PAWNS,
  TERM_ISOLATED_PAWNS,
  TERM_PASSED_PAWNS,
  TERM_MOBILITY,
  TERM_KING_SAFETY,
  TERM_BISHOP_PAIR,
  TERM_ROOK_FILES,
  TERM_NB
};

struct TermInfo {
  const char* id;     // stable machine name, used in JSON
  const char* label;  // human-readable name
};
extern const TermInfo kTermInfo[TERM_NB];

// Game phase: 24 with all pieces on the board, 0 with only kings and pawns.
inline constexpr int kMaxPhase = 24;
inline constexpr int kPhaseWeight[PIECE_TYPE_NB] = {0, 1, 1, 2, 4, 0};

// Material values (PeSTO), indexed by PieceType.
inline constexpr ScorePair kMaterial[PIECE_TYPE_NB] = {
    {82, 94}, {337, 281}, {365, 297}, {477, 512}, {1025, 936}, {0, 0},
};

// Pawn structure. Doubled: per extra pawn on a file. Isolated: per pawn with
// no friendly pawn on an adjacent file. Passed: by rank from the pawn's own
// side (index 0 = its first rank); much more valuable in the endgame, when
// fewer pieces can stop it.
inline constexpr ScorePair kDoubledPawn{-10, -25};
inline constexpr ScorePair kIsolatedPawn{-12, -15};
inline constexpr ScorePair kPassedPawn[8] = {
    {0, 0}, {0, 5}, {5, 10}, {10, 20}, {20, 35}, {35, 60}, {60, 100}, {0, 0},
};

// Mobility: per safe square a knight, bishop, rook or queen can move to
// (not occupied by a friendly piece, not attacked by an enemy pawn),
// counted relative to a typical number so an average piece scores ~0 and
// mobility does not simply inflate material.
inline constexpr ScorePair kMobilityPerSquare[PIECE_TYPE_NB] = {
    {0, 0}, {4, 4}, {5, 5}, {2, 4}, {1, 2}, {0, 0},
};
inline constexpr int kMobilityBaseline[PIECE_TYPE_NB] = {0, 4, 7, 7, 14, 0};

// King safety, judged for each side's own king (middlegame-weighted: in the
// endgame the king should be active, not hidden).
//  - Pawn shield: for a king on its first two ranks, each of the three files
//    around it is checked for a friendly pawn one or two squares ahead.
//  - King-zone attacks: the king's square and its neighbours form the zone;
//    every enemy knight, bishop, rook or queen attack on a zone square adds
//    "attack units" by piece weight. The penalty grows with the square of
//    the units (capped), because several attackers together are far more
//    dangerous than any one of them alone.
inline constexpr ScorePair kShieldPawnNear{12, 0};  // one square ahead of the king
inline constexpr ScorePair kShieldPawnFar{6, 0};    // two squares ahead
inline constexpr ScorePair kShieldPawnMissing{-14, 0};
inline constexpr int kKingAttackWeight[PIECE_TYPE_NB] = {0, 2, 2, 3, 5, 0};
inline constexpr int kKingDangerCap = 500;
// Converts attack units into a (negative) middlegame/endgame penalty.
constexpr ScorePair king_danger(int units, int cap = kKingDangerCap) {
  const int mg = units * units / 2 < cap ? units * units / 2 : cap;
  return {-mg, -units};
}

// Two bishops cover both square colours; the pair is worth more than the
// sum of its parts, especially in open endgames.
inline constexpr ScorePair kBishopPair{30, 50};
// A rook on a file with no pawns at all (open) or none of its own pawns
// (semi-open) can use the whole file.
inline constexpr ScorePair kRookOpenFile{25, 10};
inline constexpr ScorePair kRookSemiOpenFile{12, 6};

// Every weight of the evaluation in one object. The engine always plays
// with default_eval_params(), which is built from the constants above; the
// tuner (see tuning.hpp) evaluates positions with modified copies to find
// better values, which are then written back into those constants.
struct EvalParams {
  ScorePair material[PIECE_TYPE_NB];
  ScorePair pst[PIECE_TYPE_NB][SQUARE_NB];  // indexed like pst::kMg / pst::kEg
  ScorePair doubled_pawn;
  ScorePair isolated_pawn;
  ScorePair passed_pawn[8];
  ScorePair mobility[PIECE_TYPE_NB];
  int mobility_baseline[PIECE_TYPE_NB];
  ScorePair shield_near;
  ScorePair shield_far;
  ScorePair shield_missing;
  int king_attack_weight[PIECE_TYPE_NB];
  int king_danger_cap;
  ScorePair bishop_pair;
  ScorePair rook_open_file;
  ScorePair rook_semi_open_file;
};
const EvalParams& default_eval_params();

// Full breakdown of one evaluation.
struct EvalTrace {
  // Contribution of each term for each colour, from that colour's point of
  // view (positive = good for that colour).
  ScorePair raw[TERM_NB][COLOR_NB] = {};
  int tapered[TERM_NB][COLOR_NB] = {};
  int phase = 0;
  Score white_pov = 0;  // sum over terms of (white - black)
  Score score = 0;      // from the side to move's point of view

  int net(Term t) const { return tapered[t][WHITE] - tapered[t][BLACK]; }
};

int game_phase(const Position& pos);
int taper(ScorePair s, int phase);

// Static evaluation from the point of view of the side to move: positive
// means the side to move is better. Negamax relies on this convention.
Score evaluate(const Position& pos);
// Same evaluation, also filling in the full breakdown.
Score evaluate(const Position& pos, EvalTrace& trace);
// The evaluation with other weights than the built-in ones (for tuning).
Score evaluate(const Position& pos, EvalTrace& trace, const EvalParams& params);

}  // namespace nega
