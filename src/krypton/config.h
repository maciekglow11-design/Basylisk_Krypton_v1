#pragma once

// ===========================================================================
// Basylisk Krypton 1.0 - runtime configuration of the five Krypton subsystems.
//
//   1. OCDS safety filter        (krypton/ocds.h)      KryptonSafety*
//   2. PN-MCTS + alpha-beta      (krypton/pn_mcts.h)   KryptonSearchMode, KryptonTree*, ...
//   3. Opponent profiler / style (krypton/profiler.h)  KryptonProfiler*, KryptonStyle*
//   4. Entropy compute router    (krypton/router.h)    KryptonEntropy*
//   5. Waypoint planner (PBRS)   (krypton/planner.h)   KryptonPlan*
//
// All values are plain ints written only by the UCI thread while no search is
// running, so the search reads them without synchronisation.
// ===========================================================================

#include <string>

namespace Krypton {

enum SearchMode : int {
    SEARCH_ALPHABETA = 0,   // classic iterative deepening PVS (reference engine)
    SEARCH_HYBRID = 1,      // PN-MCTS upper tree, alpha-beta / qsearch leaves
};

enum EntropyMode : int {
    ENTROPY_OFF = 0,        // legacy fixed allocation
    ENTROPY_TIME = 1,       // router decides time (instant / normal / deep + time bank)
    ENTROPY_FULL = 2,       // time + depth: deep route also widens extensions and the tree
};

enum OpponentHint : int {
    HINT_UNKNOWN = 0,
    HINT_COMPUTER = 1,
    HINT_HUMAN = 2,
};

struct Config {
    // 1. OCDS (delta, min depth, verify %, max moves live in StrategyConfig so
    //    the legacy OCDS* option names keep working).
    int safetyVolatility = 50;     // % of the iteration score swing charged to the lower bound

    // 2. Hybrid search
    int searchMode = SEARCH_ALPHABETA;
    int treePly = 10;              // PN-MCTS tree depth (plies) before leaves become alpha-beta only
    int leafDepth = 4;             // alpha-beta depth of a quiet leaf
    int tacticalDepth = 3;         // extra alpha-beta depth for tactical / forced leaves
    int pnWeight = 35;             // 0..100 weight of the proof-number term in selection
    int cpuct = 150;               // exploration constant x100
    int pnThreshold = 4;           // proof/disproof number <= this marks a forced line
    int treeNodesK = 256;          // tree capacity in thousands of nodes

    // 3. Opponent profiler / adaptive style
    int profiler = 0;              // 0/1
    int profilerStrength = 100;    // 0..100 scale of the opponent-driven style bias
    int opponentHint = HINT_UNKNOWN;
    std::string opponentName;

    // 4. Entropy router
    int entropyMode = ENTROPY_OFF;
    int instantPct = 15;           // % of the nominal allocation used in simple positions
    int instantComplexity = 25;    // complexity (0..100) below which a position is "simple"
    int instantGap = 120;          // cp gap best vs second required for the instant route
    int deepComplexity = 60;       // complexity at or above which the deep route is taken
    int complexSpend = 90;         // % of the time bank spent on one deep position

    // 5. Waypoint planner (potential-based reward shaping)
    int planStrength = 0;         // 0..100, 0 disables shaping
    int planHorizon = 0;           // 0 = auto (10..20 plies by phase), otherwise 10..20
};

extern Config Cfg;

// UCI glue. print_uci_options() writes every "option name ..." line;
// set_option() returns false when `name` is not a Krypton/hybrid option, and
// sets `error` when the name is known but the value is rejected.
void print_uci_options();
bool set_option(const std::string& name, const std::string& value, std::string& error);
std::string summary();

} // namespace Krypton
