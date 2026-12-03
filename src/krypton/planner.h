#pragma once

// ===========================================================================
// Krypton subsystem 5 - hierarchical waypoint planner with potential-based
// reward shaping (Ng, Harada & Russell 1999).
//
// At the root a goal generator picks up to four long-term structural goals
// for the side to move (the "planner side"):
//   OUTPOST   - squares in the enemy half defended by our pawns that no enemy
//               pawn can ever attack, occupied by our knights / bishops;
//   RESTRICT  - mobility differential (strangle the enemy pieces);
//   SPACE     - permanent, pawn-backed control of the enemy half;
//   SIEGE     - pressure on the enemy king ring.
// Goal weights depend on the structure (closed chains favour outposts and
// space, open files favour restriction and siege).
//
// Φ(s) is the weighted progress on those goals. The shaping reward
//   F(s, s') = γ Φ(s') - Φ(s)
// telescopes along a search path of length d to γ^d Φ(s_d) - Φ(s_0), so the
// search adds exactly that term to the leaf evaluation. γ is chosen so that
// a goal's influence halves at the plan horizon (10..20 plies), which keeps
// the optimal policy invariant to the shaping while still pulling the search
// towards the milestones.
// ===========================================================================

#include "../strategy.h"

namespace Krypton {

enum GoalKind : int { GOAL_OUTPOST = 0, GOAL_RESTRICT, GOAL_SPACE, GOAL_SIEGE, GOAL_NB };

const char* goal_name(GoalKind kind);

struct PlanGoal {
    GoalKind kind = GOAL_SPACE;
    int weight = 0;          // per-unit weight inside Φ
    Bitboard squares = 0;    // target squares (diagnostics / move ordering)
};

constexpr int PLAN_MAX_PLY = 128;

struct Plan {
    PlanGoal goals[GOAL_NB];
    int count = 0;
    Color side = WHITE;
    int horizon = 0;
    int strength = 0;        // 0..100
    int rootPotential = 0;   // Φ(s_0), planner side
    int gamma[PLAN_MAX_PLY]; // γ^ply * 1024
    bool active = false;
};

// Builds the plan at the root. `horizonOverride` 0 = derive from phase.
void build_plan(const Position& pos, Plan& plan, int strength, int horizonOverride);

// Φ(s) for the planner side, in centipawn-like units.
int potential(const Plan& plan, const Position& pos, const EvalFeatures& features);

// Telescoped shaping γ^ply Φ(s) - Φ(s_0), White-relative, capped.
int shaping(const Plan& plan, const Position& pos, const EvalFeatures& features, int ply);

// Move-ordering bonus for moves that advance a goal (planner side only).
int plan_move_bonus(const Plan& plan, const Position& pos, Move move);

// Outpost squares for `us` in the current pawn structure.
Bitboard outpost_squares(const Position& pos, Color us);

} // namespace Krypton
