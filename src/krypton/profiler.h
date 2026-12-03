#pragma once

// ===========================================================================
// Krypton subsystem 3 - game-state / opponent profiler.
//
// Sits on top of the adaptive StyleManager (strategy.h). Once per `go` it
//   * profiles the board: closed pawn chains, open / half-open files, king
//     shelter and enemy pressure on both kings;
//   * profiles the match flow: evaluation trend, and how predictable the
//     opponent is - every search records the reply it expects (PV[1]) and the
//     next search checks whether the opponent played it. A high hit rate is
//     the signature of a deterministic, static-evaluation engine;
//   * modulates the StyleWeights used by Eval::evaluate().
//
// Against a (detected or declared, via UCI_Opponent) engine the profiler
// raises pawn-structure viscosity, tension and mobility restriction in closed
// structures - long-horizon assets that a static evaluator underrates - and
// damps raw initiative. Against humans it leans into initiative and king
// pressure. Modulation is bounded so it can only bend the evaluation.
// ===========================================================================

#include "../strategy.h"

#include <cstdint>

namespace Krypton {

struct BoardProfile {
    int closedChains = 0;     // blocked pawn pairs (rams)
    int openFiles = 0;        // files with no pawns
    int halfOpen[COLOR_NB] = {0, 0};
    int shelter[COLOR_NB] = {0, 0};      // own pawns in front of the king
    int kingDanger[COLOR_NB] = {0, 0};   // enemy attacks on the king ring
    int phase = 100;
};

BoardProfile profile_board(const Position& pos);

class Profiler {
public:
    void reset();

    // Called at the start of every search with the root position.
    void observe_root(const Position& pos, int lastScore, bool haveScore);
    // Called after a search: key of the position expected after our move and
    // the predicted opponent reply (0 when no prediction is available).
    void expect(uint64_t expectedKey) { expectedReplyKey = expectedKey; }

    // Applies the opponent/board modulation to `w` (in place).
    void modulate(StyleWeights& w, int strength, int opponentHint) const;

    int determinism() const { return predictability; }   // 0..255
    bool engine_like(int opponentHint) const;
    int trend() const { return evalTrend; }
    const BoardProfile& board() const { return profile; }

private:
    BoardProfile profile;
    uint64_t expectedReplyKey = 0;
    int predictability = 128;   // EMA of reply prediction hits
    int predictions = 0;
    int evalTrend = 0;          // EMA of score change between moves
    int previousScore = 0;
    bool havePrevious = false;
};

} // namespace Krypton
