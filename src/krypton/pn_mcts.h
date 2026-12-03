#pragma once

// ===========================================================================
// Krypton subsystem 2 - PN-MCTS + alpha-beta hybrid search.
//
// Upper layers (root .. KryptonTreePly): a PUCT Monte-Carlo tree whose
// selection rule is augmented with proof/disproof numbers (PN-MCTS):
//
//   select(c) = Q(c) + cpuct * P(c) * sqrt(N) / (1 + n(c)) + w_pn * dn_min / dn(c)
//
// Every node carries (pn, dn) from the point of view of its side to move,
// combined negamax-style: pn(n) = min dn(child), dn(n) = sum pn(child).
// Leaves are initialised from their alpha-beta value, so small numbers mark
// forced, tactically sharp lines; mates found by the leaf searches propagate
// as exact proofs (pn = 0 or dn = 0) and draws as (inf, inf).
//
// Leaves: the tree never evaluates statically. Each new leaf is scored by the
// engine's alpha-beta + quiescence search at `leafDepth` plies, deepened by
// `tacticalDepth` when the node is in check, reached by a capture/promotion,
// or sits on a forced line (pn or dn <= pnThreshold). Leaves at the tree
// horizon are re-searched progressively deeper on each revisit.
//
// The tree is independent of Search: it talks to the engine only through the
// LeafOracle interface below.
// ===========================================================================

#include "../position.h"

#include <cstdint>
#include <vector>

namespace Krypton {

constexpr uint32_t PN_INF = 0x3FFFFFFFu;

class LeafOracle {
public:
    virtual ~LeafOracle() = default;
    // Alpha-beta/quiescence value of `pos` (side to move, centipawns,
    // mate scores relative to the tree root via `ply`).
    virtual int leaf_search(Position& pos, int depth, int ply) = 0;
    // Cheap static value used for policy priors (side to move).
    virtual int leaf_static(Position& pos) = 0;
    // Engine move-ordering knowledge in centipawns (captures, waypoints, ...).
    virtual int policy_bonus(const Position& pos, Move move) = 0;
    virtual bool leaf_stopped() = 0;
    // Mate threshold of the engine score scale.
    virtual int mate_bound() const = 0;
};

struct PNMCTSParams {
    int treePly = 10;
    int leafDepth = 4;
    int tacticalDepth = 3;
    int pnWeight = 35;        // 0..100
    int cpuct = 150;          // x100
    int pnThreshold = 4;
    std::size_t maxNodes = 256 * 1024;
};

struct RootChildStats {
    Move move = MOVE_NONE;
    uint32_t visits = 0;
    int scoreCp = 0;          // root side-to-move point of view
    uint32_t pn = 0;          // child's numbers (child side to move)
    uint32_t dn = 0;
    int prior = 0;            // per-mille
    int shallowCp = 0;        // first leaf search of the child, root point of view
};

class PNMCTS {
public:
    void reset(const PNMCTSParams& params);

    // One selection / leaf search / backup cycle. Returns false when the tree
    // is solved or the oracle requested a stop.
    bool playout(Position& root, LeafOracle& oracle);

    Move best_move() const;
    int best_score_cp() const;
    bool root_proven_win() const;
    bool root_proven_loss() const;
    uint32_t root_pn() const { return nodes.empty() ? 1 : nodes[0].pn; }
    uint32_t root_dn() const { return nodes.empty() ? 1 : nodes[0].dn; }
    uint64_t playouts() const { return playoutCount; }
    std::size_t size() const { return nodes.size(); }
    int max_depth() const { return maxDepthReached; }

    std::vector<RootChildStats> root_children() const;
    std::vector<Move> principal_variation(int maxLength) const;

    // Score conversion between centipawns and the [-1, 1] value domain.
    static float cp_to_value(int cp, int mateBound);
    static int value_to_cp(float v);

private:
    struct Node {
        Move move = MOVE_NONE;
        uint32_t firstChild = 0;
        uint16_t childCount = 0;
        uint8_t expanded = 0;
        uint8_t terminal = 0;   // 1 = mate/stalemate/draw, value is exact
        float prior = 0.0f;
        float valueSum = 0.0f;  // side to move at this node
        uint32_t visits = 0;
        uint32_t pn = 1;
        uint32_t dn = 1;
        int16_t leafCp = 0;
        int8_t leafDepth = -1;
        uint8_t tactical = 0;
    };

    PNMCTSParams p;
    std::vector<Node> nodes;
    std::vector<uint32_t> path;
    uint64_t playoutCount = 0;
    int maxDepthReached = 0;

    float evaluate_leaf(Position& pos, uint32_t index, int ply, LeafOracle& oracle);
    void expand(Position& pos, uint32_t index, LeafOracle& oracle);
    uint32_t select_child(uint32_t index) const;
    void set_numbers_from_value(Node& n, int cp, int mateBound) const;
    void update_numbers(Node& n) const;
};

} // namespace Krypton
