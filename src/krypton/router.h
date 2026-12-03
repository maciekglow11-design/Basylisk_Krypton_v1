#pragma once

// ===========================================================================
// Krypton subsystem 4 - entropy-driven compute router.
//
// Before every search the router measures the decision entropy of the root:
//   * entropy.value - attack-space branching and tension (strategy.cpp),
//   * width         - number of legal moves,
//   * closeness     - 1 - (policy gap between the best two prior moves),
//   * spread        - std-dev of the opponent's replies to our prior move
//                     (response variance: how many ways the game can go).
//
//   complexity = 0.35 ent + 0.25 spread + 0.15 width + 0.25 closeness  (0..100)
//
// and picks a route:
//   INSTANT - complexity <= KryptonInstantComplexity and the prior gap is at
//             least KryptonInstantGap (or a single legal move): the search
//             runs for only KryptonInstantPct % of the nominal allocation and
//             the saved time is deposited in a time bank;
//   DEEP    - complexity >= KryptonDeepComplexity: KryptonComplexSpend % of
//             the bank (default 90 %) is withdrawn into this move, and with
//             KryptonEntropyMode=Full the entropy extension budget and the
//             hybrid leaf depth are raised as well;
//   NORMAL  - nominal allocation, nudged by complexity.
// ===========================================================================

#include "config.h"
#include "../strategy.h"

namespace Krypton {

enum Route : int { ROUTE_INSTANT = 0, ROUTE_NORMAL, ROUTE_DEEP };

const char* route_name(Route route);

struct RouteDecision {
    Route route = ROUTE_NORMAL;
    int complexity = 50;     // 0..100
    int priorGap = 0;        // centipawns between the best two prior moves
    int replySpread = 0;     // centipawns, std-dev of opponent replies
    int legal = 0;
    EntropyInfo entropy;
    Move priorMove = MOVE_NONE;
    int extensionPct = 100;  // entropy extension budget scale (Full mode)
    int leafBonus = 0;       // extra hybrid leaf depth (Full mode)
};

class ComputeRouter {
public:
    void reset() { bankMs = 0; }

    RouteDecision analyse(Position& pos, const EvalContext* ctx, const Config& cfg) const;

    // Soft time budget for this move derived from the nominal allocation.
    // `maxMs` is the largest soft budget the clock can afford.
    int allocate(const RouteDecision& d, const Config& cfg, int nominalMs, int maxMs,
                 int entropyStrength);

    // Deposits unused time after a search.
    void settle(int nominalMs, int spentMs);

    int bank() const { return bankMs; }
    int last_withdrawal() const { return withdrawnMs; }

private:
    int bankMs = 0;
    int withdrawnMs = 0;
};

} // namespace Krypton
