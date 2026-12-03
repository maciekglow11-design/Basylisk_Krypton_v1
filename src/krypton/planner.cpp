#include "planner.h"

#include "profiler.h"

#include <algorithm>
#include <cmath>

namespace Krypton {

namespace {

constexpr Bitboard FILE_A_BB = 0x0101010101010101ULL;
constexpr Bitboard FILE_H_BB = 0x8080808080808080ULL;
constexpr Bitboard OUTPOST_ZONE[COLOR_NB] = {0x0000FFFFFF000000ULL, 0x000000FFFFFF0000ULL};
constexpr Bitboard ENEMY_HALF[COLOR_NB] = {0xFFFFFFFF00000000ULL, 0x00000000FFFFFFFFULL};

Bitboard pawn_attacks(Bitboard pawns, Color c) {
    return c == WHITE ? ((pawns << 9) & ~FILE_A_BB) | ((pawns << 7) & ~FILE_H_BB)
                      : ((pawns >> 7) & ~FILE_A_BB) | ((pawns >> 9) & ~FILE_H_BB);
}

// Every square a pawn of colour `c` could ever attack (attacks filled forward).
Bitboard pawn_attack_span(Bitboard pawns, Color c) {
    Bitboard x = pawn_attacks(pawns, c);
    if (c == WHITE) { x |= x << 8; x |= x << 16; x |= x << 32; }
    else            { x |= x >> 8; x |= x >> 16; x |= x >> 32; }
    return x;
}

int goal_units(GoalKind kind, const Position& pos, const EvalFeatures& f, Color us) {
    const Color them = ~us;
    switch (kind) {
    case GOAL_OUTPOST: {
        const Bitboard out = outpost_squares(pos, us);
        const Bitboard minors = pos.pieces(KNIGHT, us) | pos.pieces(BISHOP, us);
        return 3 * popcount(minors & out) + popcount(out);
    }
    case GOAL_RESTRICT:
        return f.mobility[us] - f.mobility[them];
    case GOAL_SPACE:
        return popcount(pawn_attacks(pos.pieces(PAWN, us), us) & ENEMY_HALF[us])
             - popcount(pawn_attacks(pos.pieces(PAWN, them), them) & ENEMY_HALF[them]);
    case GOAL_SIEGE:
        return f.kingPressure[us] - f.kingPressure[them];
    default:
        return 0;
    }
}

} // namespace

const char* goal_name(GoalKind kind) {
    static const char* names[] = {"outpost", "restrict", "space", "siege"};
    return names[kind];
}

Bitboard outpost_squares(const Position& pos, Color us) {
    const Color them = ~us;
    return pawn_attacks(pos.pieces(PAWN, us), us) & OUTPOST_ZONE[us]
         & ~pawn_attack_span(pos.pieces(PAWN, them), them) & ~pos.pieces(PAWN, us);
}

void build_plan(const Position& pos, Plan& plan, int strength, int horizonOverride) {
    plan = Plan{};
    plan.strength = std::clamp(strength, 0, 100);
    if (plan.strength == 0)
        return;

    const Color us = pos.side_to_move();
    const Color them = ~us;
    const BoardProfile bp = profile_board(pos);
    const int closed = std::min(bp.closedChains, 3);
    const Bitboard outposts = outpost_squares(pos, us);
    const Square ek = pos.king_square(them);

    plan.side = us;
    plan.horizon = horizonOverride > 0 ? std::clamp(horizonOverride, 1, 20)
                                       : 10 + bp.phase / 10;   // 10..20 plies

    auto add = [&](GoalKind kind, int weight, Bitboard squares) {
        if (weight > 0)
            plan.goals[plan.count++] = PlanGoal{kind, weight, squares};
    };
    add(GOAL_OUTPOST, outposts ? 6 + 2 * closed : 0, outposts);
    add(GOAL_SPACE, 3 + 2 * closed, ENEMY_HALF[us]);
    add(GOAL_RESTRICT, 2 + std::min(bp.openFiles + bp.halfOpen[us], 4), pos.pieces(them));
    add(GOAL_SIEGE, bp.phase > 30 ? 2 + std::min(bp.kingDanger[them], 6) : 0,
        Bitboards::KingAttacks[ek] | square_bb(ek));

    const double g = std::pow(0.5, 1.0 / plan.horizon);
    double gp = 1.0;
    for (int p = 0; p < PLAN_MAX_PLY; ++p, gp *= g)
        plan.gamma[p] = int(std::lround(1024.0 * gp));

    EvalFeatures f;
    collect_features(pos, f);
    plan.active = plan.count > 0;
    plan.rootPotential = potential(plan, pos, f);
}

int potential(const Plan& plan, const Position& pos, const EvalFeatures& f) {
    int phi = 0;
    for (int i = 0; i < plan.count; ++i)
        phi += plan.goals[i].weight * goal_units(plan.goals[i].kind, pos, f, plan.side);
    return phi / 4;
}

int shaping(const Plan& plan, const Position& pos, const EvalFeatures& f, int ply) {
    if (!plan.active)
        return 0;
    const int g = plan.gamma[std::clamp(ply, 0, PLAN_MAX_PLY - 1)];
    int F = g * potential(plan, pos, f) / 1024 - plan.rootPotential;
    F = std::clamp(F, -HYBRID_TERM_CAP, HYBRID_TERM_CAP) * plan.strength / 100;
    return plan.side == WHITE ? F : -F;
}

int plan_move_bonus(const Plan& plan, const Position& pos, Move move) {
    if (!plan.active || pos.side_to_move() != plan.side)
        return 0;
    const Piece moved = pos.piece_on(move.from());
    if (moved == NO_PIECE)
        return 0;
    const PieceType pt = PieceType(piece_type(moved));
    const Square to = move.to();
    int bonus = 0;
    for (int i = 0; i < plan.count; ++i) {
        const PlanGoal& g = plan.goals[i];
        switch (g.kind) {
        case GOAL_OUTPOST:
            if ((pt == KNIGHT || pt == BISHOP) && test_bit(g.squares, to))
                bonus += g.weight * 2;
            break;
        case GOAL_SPACE:
            if (pt == PAWN && test_bit(g.squares, to))
                bonus += g.weight;
            break;
        case GOAL_SIEGE:
            if (pt != PAWN && pt != KING) {
                const Bitboard occ = (pos.occupancy() ^ square_bb(move.from())) | square_bb(to);
                if (pos.attacks_from(pt, to, occ) & g.squares)
                    bonus += g.weight;
            }
            break;
        default:
            break;
        }
    }
    return std::min(bonus, 40);
}

} // namespace Krypton
