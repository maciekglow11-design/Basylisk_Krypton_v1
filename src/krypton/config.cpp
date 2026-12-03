#include "config.h"

#include "../strategy.h"

#include <charconv>
#include <iostream>
#include <sstream>

namespace Krypton {

Config Cfg;

namespace {

const Config DefaultCfg{};
const StrategyConfig DefaultStrategy{};

struct SpinOption {
    const char* name;
    int* target;
    int defaultValue;
    int minValue;
    int maxValue;
    bool visible;   // legacy aliases are accepted but not advertised
};

struct ComboOption {
    const char* name;
    int* target;
    int defaultValue;
    const char* const* labels;
    int count;
};

struct CheckOption {
    const char* name;
    int* target;
    bool defaultValue;
};

SpinOption spins[] = {
    // 1. OCDS safety filter
    {"KryptonSafetyDelta",       &Strategy.ocdsDelta,        DefaultStrategy.ocdsDelta,        0,  200, true},
    {"KryptonSafetyMinDepth",    &Strategy.ocdsMinDepth,     DefaultStrategy.ocdsMinDepth,     1,   64, true},
    {"KryptonSafetyVerify",      &Strategy.ocdsVerifyPct,    DefaultStrategy.ocdsVerifyPct,   10,  100, true},
    {"KryptonSafetyMaxMoves",    &Strategy.ocdsMaxMoves,     DefaultStrategy.ocdsMaxMoves,     1,   12, true},
    {"KryptonSafetyVolatility",  &Cfg.safetyVolatility,      DefaultCfg.safetyVolatility,      0,  200, true},
    // 2. PN-MCTS + alpha-beta hybrid
    {"KryptonTreePly",           &Cfg.treePly,               DefaultCfg.treePly,               2,   24, true},
    {"KryptonLeafDepth",         &Cfg.leafDepth,             DefaultCfg.leafDepth,             0,   16, true},
    {"KryptonTacticalDepth",     &Cfg.tacticalDepth,         DefaultCfg.tacticalDepth,         0,    8, true},
    {"KryptonPNWeight",          &Cfg.pnWeight,              DefaultCfg.pnWeight,              0,  100, true},
    {"KryptonCpuct",             &Cfg.cpuct,                 DefaultCfg.cpuct,                10,  500, true},
    {"KryptonPNThreshold",       &Cfg.pnThreshold,           DefaultCfg.pnThreshold,           1,   64, true},
    {"KryptonTreeNodes",         &Cfg.treeNodesK,            DefaultCfg.treeNodesK,           16, 8192, true},
    // 3. Adaptive style + opponent profiler
    {"KryptonStyle",             &Strategy.styleStrength,    DefaultStrategy.styleStrength,    0,  100, true},
    {"KryptonStyleMode",         &Strategy.styleMode,        DefaultStrategy.styleMode,        0,    4, true},
    {"KryptonProfilerStrength",  &Cfg.profilerStrength,      DefaultCfg.profilerStrength,      0,  100, true},
    // 4. Entropy router
    {"KryptonEntropy",           &Strategy.entropyStrength,  DefaultStrategy.entropyStrength,  0,  100, true},
    {"KryptonInstantPct",        &Cfg.instantPct,            DefaultCfg.instantPct,            1,  100, true},
    {"KryptonInstantComplexity", &Cfg.instantComplexity,     DefaultCfg.instantComplexity,     0,  100, true},
    {"KryptonInstantGap",        &Cfg.instantGap,            DefaultCfg.instantGap,            0, 1000, true},
    {"KryptonDeepComplexity",    &Cfg.deepComplexity,        DefaultCfg.deepComplexity,        0,  100, true},
    {"KryptonComplexSpend",      &Cfg.complexSpend,          DefaultCfg.complexSpend,          0,  100, true},
    // 5. Waypoint planner
    {"KryptonWaypoints",         &Strategy.waypointStrength, DefaultStrategy.waypointStrength, 0,  100, true},
    {"KryptonPlan",              &Cfg.planStrength,          DefaultCfg.planStrength,          0,  100, true},
    {"KryptonPlanHorizon",       &Cfg.planHorizon,           DefaultCfg.planHorizon,           0,   20, true},
    // Legacy names (Basylisk 2.0)
    {"Style",        &Strategy.styleStrength,    DefaultStrategy.styleStrength,    0, 100, false},
    {"StyleMode",    &Strategy.styleMode,        DefaultStrategy.styleMode,        0,   4, false},
    {"Waypoints",    &Strategy.waypointStrength, DefaultStrategy.waypointStrength, 0, 100, false},
    {"Entropy",      &Strategy.entropyStrength,  DefaultStrategy.entropyStrength,  0, 100, false},
    {"OCDSDelta",    &Strategy.ocdsDelta,        DefaultStrategy.ocdsDelta,        0, 200, false},
    {"OCDSMinDepth", &Strategy.ocdsMinDepth,     DefaultStrategy.ocdsMinDepth,     1,  64, false},
    {"OCDSVerify",   &Strategy.ocdsVerifyPct,    DefaultStrategy.ocdsVerifyPct,   10, 100, false},
    {"OCDSMaxMoves", &Strategy.ocdsMaxMoves,     DefaultStrategy.ocdsMaxMoves,     1,  12, false},
};

const char* const SEARCH_LABELS[] = {"AlphaBeta", "Hybrid"};
const char* const ENTROPY_LABELS[] = {"Off", "Time", "Full"};

ComboOption combos[] = {
    {"KryptonSearchMode",  &Cfg.searchMode,  DefaultCfg.searchMode,  SEARCH_LABELS, 2},
    {"KryptonEntropyMode", &Cfg.entropyMode, DefaultCfg.entropyMode, ENTROPY_LABELS, 3},
};

CheckOption checks[] = {
    {"KryptonProfiler", &Cfg.profiler, DefaultCfg.profiler != 0},
};

bool parse_int(const std::string& text, int& value) {
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool iequals(const std::string& a, const char* b) {
    std::size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return i == a.size() && !b[i];
}

// "UCI_Opponent value <title> <elo> <computer|human> <name...>"
void parse_opponent(const std::string& value) {
    std::istringstream in(value);
    std::string title, elo, kind;
    in >> title >> elo >> kind;
    std::string name;
    std::getline(in, name);
    const auto start = name.find_first_not_of(' ');
    Cfg.opponentName = start == std::string::npos ? std::string{} : name.substr(start);
    Cfg.opponentHint = kind == "computer" ? HINT_COMPUTER
                     : kind == "human"    ? HINT_HUMAN
                                          : HINT_UNKNOWN;
}

} // namespace

void print_uci_options() {
    for (const SpinOption& o : spins)
        if (o.visible)
            std::cout << "option name " << o.name << " type spin default " << o.defaultValue
                      << " min " << o.minValue << " max " << o.maxValue << '\n';
    for (const ComboOption& o : combos) {
        std::cout << "option name " << o.name << " type combo default " << o.labels[o.defaultValue];
        for (int i = 0; i < o.count; ++i)
            std::cout << " var " << o.labels[i];
        std::cout << '\n';
    }
    for (const CheckOption& o : checks)
        std::cout << "option name " << o.name << " type check default "
                  << (o.defaultValue ? "true" : "false") << '\n';
    std::cout << "option name UCI_Opponent type string default <empty>" << std::endl;
}

bool set_option(const std::string& name, const std::string& value, std::string& error) {
    error.clear();
    for (const SpinOption& o : spins) {
        if (name != o.name)
            continue;
        int v = 0;
        if (!parse_int(value, v) || v < o.minValue || v > o.maxValue)
            error = std::string(o.name) + " must be between " + std::to_string(o.minValue)
                  + " and " + std::to_string(o.maxValue);
        else
            *o.target = v;
        return true;
    }
    for (const ComboOption& o : combos) {
        if (name != o.name)
            continue;
        int v = -1;
        for (int i = 0; i < o.count; ++i)
            if (iequals(value, o.labels[i]))
                v = i;
        int n = -1;
        if (v < 0 && parse_int(value, n) && n >= 0 && n < o.count)
            v = n;
        if (v < 0) {
            error = std::string(o.name) + " must be one of";
            for (int i = 0; i < o.count; ++i)
                error += std::string(" ") + o.labels[i];
        } else {
            *o.target = v;
        }
        return true;
    }
    for (const CheckOption& o : checks) {
        if (name != o.name)
            continue;
        if (value == "true" || value == "false")
            *o.target = value == "true";
        else
            error = std::string(o.name) + " must be true or false";
        return true;
    }
    if (name == "UCI_Opponent") {
        parse_opponent(value);
        return true;
    }
    return false;
}

std::string summary() {
    std::ostringstream out;
    out << "Krypton search " << SEARCH_LABELS[Cfg.searchMode]
        << " safety " << Strategy.ocdsDelta
        << " entropy-mode " << ENTROPY_LABELS[Cfg.entropyMode]
        << " style " << Strategy.styleStrength
        << " profiler " << (Cfg.profiler ? Cfg.profilerStrength : 0)
        << " waypoints " << Strategy.waypointStrength
        << " plan " << Cfg.planStrength;
    return out.str();
}

} // namespace Krypton
