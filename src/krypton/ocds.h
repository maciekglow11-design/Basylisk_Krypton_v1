#pragma once

// ===========================================================================
// Krypton subsystem 1 - OCDS safety filter (winner's curse protection).
//
// The deep search returns, for every root move, a score that is the maximum
// of many noisy estimates; the move with the highest score is systematically
// over-rated ("winner's curse"). OCDS keeps a second, pessimistic number for
// each candidate - a certified lower bound LB - and refuses to play a move
// whose LB falls more than `delta` below the best LB:
//
//   LB(m)   = min(deep(m), verify(m)) - swing(m) * volatility / 100
//   choose  = argmax deep(m)  subject to  LB(m) >= max_k LB(k) - delta
//
// `verify` is a shallow full-window alpha-beta search of the move and `swing`
// the change of its deep score between the last two iterations. The pure
// selection logic lives here; the verification searches are run by the
// caller (Search::certify_and_select for alpha-beta, the hybrid driver for
// PN-MCTS).
// ===========================================================================

#include "../types.h"

#include <cstddef>

namespace Krypton::OCDS {

struct Candidate {
    Move move = MOVE_NONE;
    int score = 0;        // deep (search) score, side to move at the root
    int verify = 0;       // shallow verification score
    int swing = 0;        // |score(d) - score(d-1)|
    int bound = 0;        // filled by select()
    bool certified = false;
};

struct Decision {
    int index = -1;       // chosen candidate, -1 when the input was empty
    int bestBound = 0;
    int certified = 0;    // candidates within delta of the best bound
};

// Certified pessimistic lower bound of one candidate.
constexpr int lower_bound(int score, int verify, int swing, int volatilityPct) {
    const int pessimistic = score < verify ? score : verify;
    return pessimistic - swing * volatilityPct / 100;
}

// `c` must be sorted by descending deep score. Fills bound/certified for every
// candidate and returns the highest-scoring certified one.
Decision select(Candidate* c, std::size_t count, int delta, int volatilityPct);

} // namespace Krypton::OCDS
