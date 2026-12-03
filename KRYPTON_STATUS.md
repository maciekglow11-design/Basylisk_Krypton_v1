# Krypton integration status and strength workflow

Basylisk already has an alpha-beta/PVS search with quiescence, NNUE, a transposition table, and UCI. It also contains root move verification (OCDS), adaptive style terms, entropy-based extensions/time allocation, and waypoint heuristics. It does **not** currently have MCTS, a policy network, or a proof-number search. A shallow verification score is a useful stability estimate, but it is not a mathematically certified game-theoretic lower bound: selective pruning and the finite horizon prevent that guarantee.

This branch adds UCI aliases for the Krypton names while preserving legacy option names:

| Option | Meaning |
|---|---|
| `KryptonSafetyDelta` | Alias for `OCDSDelta`, 0..200 cp; 0 disables root verification. |
| `KryptonEntropyMode` | 0 off, 1 balanced (50%), 2 strong (100%). It controls the existing entropy mechanism, not MCTS routing. |
| `KryptonStyle` | Alias for `Style`, 0..100. |
| `KryptonWaypoints` | Alias for `Waypoints`, 0..100. |

## Strength claims and next work

No heuristic option can guarantee a win against Stockfish. The repository's own recorded 20-game result against Stockfish 19 was 0/20. The fastest credible route is to preserve a known-good baseline, fix correctness issues first, then test each isolated search/evaluation change using perft, tactical suites, fixed-time self-play, and SPRT. In particular, do not enable expensive root verification by default without evidence; the recorded notes report it reduced playing strength in prior tests. A PN-MCTS subsystem would require a real policy/value prior and measured integration with the existing search; relabeling alpha-beta heuristics as MCTS would be misleading.
