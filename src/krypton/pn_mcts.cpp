#include "pn_mcts.h"

#include "../movegen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Krypton {

namespace {

constexpr float POLICY_TEMPERATURE = 120.0f;   // centipawns per e-fold of prior
constexpr float FPU_REDUCTION = 0.25f;         // first-play urgency below parent Q
constexpr int PN_SCALE = 16;

uint32_t sat_add(uint32_t a, uint32_t b) {
    const uint64_t s = uint64_t(a) + b;
    return s >= PN_INF ? PN_INF : uint32_t(s);
}

bool is_tactical_move(const Position& pos, Move m) {
    return m.promo() || m.flags() == FLAG_EN_PASSANT || pos.piece_on(m.to()) != NO_PIECE;
}

} // namespace

float PNMCTS::cp_to_value(int cp, int mateBound) {
    if (cp >= mateBound) return 1.0f;
    if (cp <= -mateBound) return -1.0f;
    return float(std::tanh(double(cp) / 500.0));
}

int PNMCTS::value_to_cp(float v) {
    const double c = std::clamp(double(v), -0.999, 0.999);
    return int(std::lround(250.0 * std::log((1.0 + c) / (1.0 - c))));
}

void PNMCTS::reset(const PNMCTSParams& params) {
    p = params;
    p.maxNodes = std::max<std::size_t>(p.maxNodes, 4 * MAX_MOVES);
    nodes.clear();
    nodes.reserve(p.maxNodes);   // never reallocated: indices and references stay valid
    nodes.push_back(Node{});
    path.clear();
    playoutCount = 0;
    maxDepthReached = 0;
}

void PNMCTS::set_numbers_from_value(Node& n, int cp, int mateBound) const {
    if (cp >= mateBound) { n.pn = 0; n.dn = PN_INF; return; }
    if (cp <= -mateBound) { n.pn = PN_INF; n.dn = 0; return; }
    const double w = 1.0 / (1.0 + std::exp(-double(cp) / 200.0));
    n.pn = 1 + uint32_t(std::lround((1.0 - w) * PN_SCALE));
    n.dn = 1 + uint32_t(std::lround(w * PN_SCALE));
}

void PNMCTS::update_numbers(Node& n) const {
    uint32_t pn = PN_INF;
    uint32_t dn = 0;
    for (uint32_t i = 0; i < n.childCount; ++i) {
        const Node& c = nodes[n.firstChild + i];
        pn = std::min(pn, c.dn);
        dn = sat_add(dn, c.pn);
    }
    n.pn = pn;
    n.dn = dn;
}

void PNMCTS::expand(Position& pos, uint32_t index, LeafOracle& oracle) {
    Move moves[MAX_MOVES];
    const int count = MoveGen::generate_legal(pos, moves);
    if (count == 0 || nodes.size() + std::size_t(count) > p.maxNodes)
        return;

    float logits[MAX_MOVES];
    int childStatic[MAX_MOVES];
    uint8_t tactical[MAX_MOVES];
    float maxLogit = -1e30f;
    for (int i = 0; i < count; ++i) {
        const Move m = moves[i];
        const int bonus = oracle.policy_bonus(pos, m);
        tactical[i] = is_tactical_move(pos, m) ? 1 : 0;
        pos.make_move(m);
        if (pos.in_check())
            tactical[i] = 1;
        childStatic[i] = oracle.leaf_static(pos);
        pos.unmake_move(m);
        logits[i] = float(-childStatic[i] + bonus) / POLICY_TEMPERATURE;
        maxLogit = std::max(maxLogit, logits[i]);
    }

    float total = 0.0f;
    for (int i = 0; i < count; ++i) {
        logits[i] = std::exp(logits[i] - maxLogit);
        total += logits[i];
    }

    const uint32_t first = uint32_t(nodes.size());
    for (int i = 0; i < count; ++i) {
        Node child;
        child.move = moves[i];
        child.prior = logits[i] / total;
        child.tactical = tactical[i];
        set_numbers_from_value(child, childStatic[i], oracle.mate_bound());
        nodes.push_back(child);
    }

    Node& n = nodes[index];
    n.firstChild = first;
    n.childCount = uint16_t(count);
    n.expanded = 1;
    update_numbers(n);
}

uint32_t PNMCTS::select_child(uint32_t index) const {
    const Node& n = nodes[index];
    const float sqrtN = std::sqrt(float(std::max<uint32_t>(1, n.visits)));
    const float parentQ = n.visits ? n.valueSum / float(n.visits) : 0.0f;
    const float cpuct = float(p.cpuct) / 100.0f;
    const float pnWeight = float(p.pnWeight) / 200.0f;

    uint32_t minDn = PN_INF;
    for (uint32_t i = 0; i < n.childCount; ++i)
        minDn = std::min(minDn, nodes[n.firstChild + i].dn);

    uint32_t best = n.firstChild;
    float bestScore = -1e30f;
    for (uint32_t i = 0; i < n.childCount; ++i) {
        const uint32_t ci = n.firstChild + i;
        const Node& c = nodes[ci];
        if (c.dn == 0)
            return ci;   // proven win for us: always follow the proof
        const float q = c.visits ? -c.valueSum / float(c.visits)
                                 : std::max(-1.0f, parentQ - FPU_REDUCTION);
        const float u = cpuct * c.prior * sqrtN / float(1 + c.visits);
        const float pnTerm = (c.dn >= PN_INF || minDn >= PN_INF) ? 0.0f
                                                                 : float(minDn) / float(c.dn);
        float score = q + u + pnWeight * pnTerm;
        if (c.pn == 0)
            score -= 4.0f;   // proven loss: only chosen if every move loses
        if (score > bestScore) {
            bestScore = score;
            best = ci;
        }
    }
    return best;
}

float PNMCTS::evaluate_leaf(Position& pos, uint32_t index, int ply, LeafOracle& oracle) {
    const int mateBound = oracle.mate_bound();
    Node& n = nodes[index];
    if (n.terminal)
        return cp_to_value(n.leafCp, mateBound);

    if (ply > 0 && pos.is_draw()) {
        n.terminal = 1;
        n.leafCp = 0;
        n.pn = n.dn = PN_INF;
        return 0.0f;
    }

    Move moves[MAX_MOVES];
    if (MoveGen::generate_legal(pos, moves) == 0) {
        n.terminal = 1;
        if (pos.in_check()) {
            n.leafCp = int16_t(-mateBound);
            n.pn = PN_INF;
            n.dn = 0;
            return -1.0f;
        }
        n.leafCp = 0;
        n.pn = n.dn = PN_INF;
        return 0.0f;
    }

    // Forced line: the parent's proof or disproof number is already small.
    bool forced = false;
    if (path.size() >= 2) {
        const Node& parent = nodes[path[path.size() - 2]];
        forced = parent.pn <= uint32_t(p.pnThreshold) || parent.dn <= uint32_t(p.pnThreshold);
    }
    const bool tactical = n.tactical || pos.in_check() || forced;

    int depth = p.leafDepth + (tactical ? p.tacticalDepth : 0);
    if (n.leafDepth >= 0)
        depth = std::max(depth, n.leafDepth + 1);   // progressive deepening at the horizon
    depth = std::min(depth, 48);

    const int cp = oracle.leaf_search(pos, depth, ply);
    if (oracle.leaf_stopped())
        return 0.0f;

    n.leafCp = int16_t(std::clamp(cp, -32000, 32000));
    n.leafDepth = int8_t(depth);
    if (std::abs(cp) >= mateBound)
        n.terminal = 1;   // mate found by alpha-beta: exact proof / disproof
    if (!n.expanded)
        set_numbers_from_value(n, cp, mateBound);
    return cp_to_value(cp, mateBound);
}

bool PNMCTS::playout(Position& root, LeafOracle& oracle) {
    if (nodes.empty())
        nodes.push_back(Node{});
    if (nodes[0].pn == 0 || nodes[0].dn == 0 || nodes[0].terminal)
        return false;

    if (!nodes[0].expanded) {
        expand(root, 0, oracle);
        if (!nodes[0].expanded) {
            nodes[0].terminal = 1;
            return false;
        }
    }

    path.clear();
    path.push_back(0);
    uint32_t current = 0;
    int ply = 0;

    while (true) {
        const Node& n = nodes[current];
        if (n.terminal || !n.expanded || n.childCount == 0)
            break;
        const uint32_t child = select_child(current);
        root.make_move(nodes[child].move);
        ++ply;
        path.push_back(child);
        current = child;

        Node& c = nodes[current];
        if (c.visits == 0 || c.terminal)
            break;
        if (!c.expanded && ply < p.treePly) {
            expand(root, current, oracle);
            if (!nodes[current].expanded)
                break;   // tree full: treat as a horizon leaf
            continue;
        }
        if (!c.expanded)
            break;
    }

    float value = evaluate_leaf(root, current, ply, oracle);
    const bool stopped = oracle.leaf_stopped();

    if (!stopped) {
        for (std::size_t i = path.size(); i-- > 0;) {
            Node& n = nodes[path[i]];
            ++n.visits;
            n.valueSum += value;
            value = -value;
            if (n.expanded && n.childCount)
                update_numbers(n);
        }
        ++playoutCount;
        maxDepthReached = std::max(maxDepthReached, ply);
    }

    for (std::size_t i = path.size(); i-- > 1;)
        root.unmake_move(nodes[path[i]].move);
    return !stopped;
}

Move PNMCTS::best_move() const {
    if (nodes.empty() || !nodes[0].expanded)
        return MOVE_NONE;
    const Node& r = nodes[0];
    auto rank = [](const Node& x) {
        const float q = x.visits ? -x.valueSum / float(x.visits) : -2.0f;
        return std::make_pair(x.pn == 0 ? 0 : 1, std::make_pair(x.visits, q));
    };
    uint32_t best = r.firstChild;
    for (uint32_t i = 0; i < r.childCount; ++i) {
        const uint32_t ci = r.firstChild + i;
        if (nodes[ci].dn == 0)
            return nodes[ci].move;
        if (rank(nodes[ci]) > rank(nodes[best]))
            best = ci;
    }
    return nodes[best].move;
}

int PNMCTS::best_score_cp() const {
    if (nodes.empty() || !nodes[0].expanded)
        return 0;
    const Node& r = nodes[0];
    const Move best = best_move();
    for (uint32_t i = 0; i < r.childCount; ++i) {
        const Node& c = nodes[r.firstChild + i];
        if (c.move == best) {
            if (c.dn == 0 || c.pn == 0 || c.terminal || !c.visits)
                return -c.leafCp;
            return value_to_cp(-c.valueSum / float(c.visits));
        }
    }
    return 0;
}

bool PNMCTS::root_proven_win() const { return !nodes.empty() && nodes[0].pn == 0; }
bool PNMCTS::root_proven_loss() const { return !nodes.empty() && nodes[0].dn == 0; }

std::vector<RootChildStats> PNMCTS::root_children() const {
    std::vector<RootChildStats> out;
    if (nodes.empty() || !nodes[0].expanded)
        return out;
    const Node& r = nodes[0];
    out.reserve(r.childCount);
    for (uint32_t i = 0; i < r.childCount; ++i) {
        const Node& c = nodes[r.firstChild + i];
        RootChildStats s;
        s.move = c.move;
        s.visits = c.visits;
        s.scoreCp = (c.visits && !c.terminal) ? value_to_cp(-c.valueSum / float(c.visits))
                                              : -c.leafCp;
        s.pn = c.pn;
        s.dn = c.dn;
        s.prior = int(c.prior * 1000.0f);
        s.shallowCp = -c.leafCp;
        out.push_back(s);
    }
    std::stable_sort(out.begin(), out.end(), [](const RootChildStats& a, const RootChildStats& b) {
        return a.visits != b.visits ? a.visits > b.visits : a.scoreCp > b.scoreCp;
    });
    return out;
}

std::vector<Move> PNMCTS::principal_variation(int maxLength) const {
    std::vector<Move> pv;
    const Move first = best_move();
    if (!first)
        return pv;
    pv.push_back(first);
    const Node& r = nodes[0];
    uint32_t current = r.firstChild;
    for (uint32_t i = 0; i < r.childCount; ++i)
        if (nodes[r.firstChild + i].move == first)
            current = r.firstChild + i;
    while (int(pv.size()) < maxLength) {
        const Node& n = nodes[current];
        if (!n.expanded || n.childCount == 0)
            break;
        uint32_t best = n.firstChild;
        for (uint32_t i = 1; i < n.childCount; ++i)
            if (nodes[n.firstChild + i].visits > nodes[best].visits)
                best = n.firstChild + i;
        if (!nodes[best].visits)
            break;
        pv.push_back(nodes[best].move);
        current = best;
    }
    return pv;
}

} // namespace Krypton
