#include "profiler.h"

#include "config.h"

#include <algorithm>
#include <cstdlib>

namespace Krypton {

namespace {

constexpr Bitboard FILE_A = 0x0101010101010101ULL;

constexpr PieceType PIECES_ATTACKING[] = { KNIGHT, BISHOP, ROOK, QUEEN };

int clamp_weight(int w) { return std::clamp(w, 0, 200); }

} // namespace

BoardProfile profile_board(const Position& pos) {
    BoardProfile p;
    const Bitboard wp = pos.pieces(PAWN, WHITE);
    const Bitboard bp = pos.pieces(PAWN, BLACK);

    p.closedChains = popcount((wp << 8) & bp);
    for (int f = 0; f < 8; ++f) {
        const Bitboard file = FILE_A << f;
        const bool w = (wp & file) != 0;
        const bool b = (bp & file) != 0;
        p.openFiles += !w && !b;
        p.halfOpen[WHITE] += !w && b;
        p.halfOpen[BLACK] += w && !b;
    }

    const Bitboard occ = pos.occupancy();
    for (Color c : {WHITE, BLACK}) {
        const Square k = pos.king_square(c);
        const Bitboard ring = Bitboards::KingAttacks[k] | square_bb(k);
        const Bitboard front = c == WHITE ? (ring << 8) | ring : (ring >> 8) | ring;
        p.shelter[c] = popcount(front & pos.pieces(PAWN, c));
        int danger = 0;
        for (PieceType pt : PIECES_ATTACKING) {
            Bitboard b = pos.pieces(pt, ~c);
            while (b)
                danger += popcount(pos.attacks_from(pt, pop_lsb(b), occ) & ring);
        }
        p.kingDanger[c] = danger;
    }

    const int npm = popcount(occ & ~(wp | bp)) - 2;   // non-pawn pieces besides kings
    p.phase = std::clamp(npm * 100 / 14, 0, 100);
    return p;
}

void Profiler::reset() {
    *this = Profiler{};
}

void Profiler::observe_root(const Position& pos, int lastScore, bool haveScore) {
    profile = profile_board(pos);

    if (expectedReplyKey) {
        const int hit = pos.key() == expectedReplyKey ? 255 : 0;
        predictability = (predictability * 3 + hit) / 4;
        ++predictions;
        expectedReplyKey = 0;
    }

    if (haveScore && std::abs(lastScore) < 20000) {
        if (havePrevious)
            evalTrend = (evalTrend * 3 + std::clamp(lastScore - previousScore, -200, 200)) / 4;
        previousScore = lastScore;
        havePrevious = true;
    }
}

bool Profiler::engine_like(int opponentHint) const {
    if (opponentHint == HINT_COMPUTER)
        return true;
    if (opponentHint == HINT_HUMAN)
        return false;
    return predictions >= 6 && predictability >= 170;
}

void Profiler::modulate(StyleWeights& w, int strength, int opponentHint) const {
    if (strength <= 0)
        return;

    int mob = 0, pawn = 0, king = 0, init = 0, tens = 0, disr = 0;
    const int closed = std::min(profile.closedChains, 4);

    if (engine_like(opponentHint)) {
        // Anti-engine: viscosity and restriction are long-horizon assets.
        pawn += 6 * closed;
        tens += 10 * closed;
        mob  += 5 * closed + 10;
        init -= 10;
        disr += 20;
    } else if (opponentHint == HINT_HUMAN) {
        init += 20;
        king += 20;
        disr += 25;
    }

    // Open lines favour mobility; locked centres favour structure.
    mob += 4 * std::min(profile.openFiles + profile.halfOpen[WHITE] + profile.halfOpen[BLACK], 6);
    if (closed >= 3)
        pawn += 10;

    // Exposed kings: king-safety terms matter more for both sides.
    const int danger = std::max(profile.kingDanger[WHITE], profile.kingDanger[BLACK]);
    const int shelter = std::min(profile.shelter[WHITE], profile.shelter[BLACK]);
    if (profile.phase > 30)
        king += std::min(danger, 8) * 4 + (shelter < 2 ? 15 : 0);

    // Losing trend: prefer solidity; winning trend: press.
    if (evalTrend < -30) { init -= 10; pawn += 10; }
    else if (evalTrend > 30) { init += 10; tens += 5; }

    w.mobility      = clamp_weight(w.mobility      + mob  * strength / 100);
    w.pawnStructure = clamp_weight(w.pawnStructure + pawn * strength / 100);
    w.kingSafety    = clamp_weight(w.kingSafety    + king * strength / 100);
    w.initiative    = clamp_weight(w.initiative    + init * strength / 100);
    w.tension       = clamp_weight(w.tension       + tens * strength / 100);
    w.disruption    = clamp_weight(w.disruption    + disr * strength / 100);
}

} // namespace Krypton
