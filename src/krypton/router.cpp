#include "router.h"

#include "../eval.h"
#include "../movegen.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace Krypton {

const char* route_name(Route route) {
    static const char* names[] = {"instant", "normal", "deep"};
    return names[route];
}

RouteDecision ComputeRouter::analyse(Position& pos, const EvalContext* ctx,
                                     const Config& cfg) const {
    RouteDecision d;
    d.entropy = measure_entropy(pos);

    Move moves[MAX_MOVES];
    d.legal = MoveGen::generate_legal(pos, moves);
    if (d.legal == 0)
        return d;

    int best = -100000, second = -100000;
    for (int i = 0; i < d.legal; ++i) {
        pos.make_move(moves[i]);
        const int v = -Eval::evaluate(pos, ctx);
        pos.unmake_move(moves[i]);
        if (v > best) {
            second = best;
            best = v;
            d.priorMove = moves[i];
        } else if (v > second) {
            second = v;
        }
    }
    d.priorGap = d.legal == 1 ? 1000 : std::min(best - second, 1000);

    // Response variance of the opponent after our prior move.
    pos.make_move(d.priorMove);
    Move replies[MAX_MOVES];
    const int replyCount = std::min(MoveGen::generate_legal(pos, replies), 48);
    int values[MAX_MOVES];
    for (int i = 0; i < replyCount; ++i) {
        pos.make_move(replies[i]);
        values[i] = std::clamp(-Eval::evaluate(pos, ctx), -1500, 1500);  // opponent's view
        pos.unmake_move(replies[i]);
    }
    pos.unmake_move(d.priorMove);
    // Variance among the opponent's sensible replies only: blunders would
    // otherwise dominate the spread of every middlegame position.
    const int top = std::min(replyCount, 8);
    std::partial_sort(values, values + top, values + replyCount, std::greater<int>());
    if (top > 1) {
        double sum = 0.0, sumSq = 0.0;
        for (int i = 0; i < top; ++i) {
            sum += values[i];
            sumSq += double(values[i]) * values[i];
        }
        const double mean = sum / top;
        d.replySpread = int(std::sqrt(std::max(0.0, sumSq / top - mean * mean)));
    }

    const int ent = d.entropy.value * 100 / 255;
    const int spread = std::min(d.replySpread, 80) * 100 / 80;
    const int width = std::min(d.legal, 45) * 100 / 45;
    const int closeness = 100 - std::min(d.priorGap, 200) / 2;
    d.complexity = std::clamp((ent * 35 + spread * 25 + width * 15 + closeness * 25) / 100, 0, 100);

    if (d.legal == 1 || (d.complexity <= cfg.instantComplexity && d.priorGap >= cfg.instantGap))
        d.route = ROUTE_INSTANT;
    else if (d.complexity >= cfg.deepComplexity)
        d.route = ROUTE_DEEP;

    if (cfg.entropyMode == ENTROPY_FULL) {
        d.extensionPct = d.route == ROUTE_INSTANT ? 0
                       : d.route == ROUTE_DEEP    ? 100 + cfg.complexSpend * 2
                                                  : 100;
        d.leafBonus = d.route == ROUTE_DEEP ? 1 : 0;
    }
    return d;
}

int ComputeRouter::allocate(const RouteDecision& d, const Config& cfg, int nominalMs, int maxMs,
                            int entropyStrength) {
    withdrawnMs = 0;
    if (nominalMs <= 0)
        return nominalMs;

    int soft = nominalMs;
    int deepBase = nominalMs;
    switch (d.route) {
    case ROUTE_INSTANT:
        soft = std::max(1, nominalMs * cfg.instantPct / 100);
        break;
    case ROUTE_NORMAL:
        soft = nominalMs * (100 + (d.complexity - 50) * entropyStrength / 250) / 100;
        break;
    case ROUTE_DEEP:
        withdrawnMs = bankMs * cfg.complexSpend / 100;
        deepBase = nominalMs * (100 + entropyStrength / 4) / 100;
        soft = deepBase + withdrawnMs;
        break;
    }

    soft = std::clamp(soft, 1, std::max(1, maxMs));
    if (d.route == ROUTE_DEEP) {
        withdrawnMs = std::clamp(soft - deepBase, 0, withdrawnMs);
        bankMs -= withdrawnMs;
    }
    return soft;
}

void ComputeRouter::settle(int nominalMs, int spentMs) {
    if (nominalMs <= 0)
        return;
    bankMs += std::max(0, nominalMs - spentMs);
    bankMs = std::min(bankMs, nominalMs * 8);
}

} // namespace Krypton
