# AGENTS.md — QuantumChess

Project-specific instructions for AI coding agents working on QuantumChess.
Extends the parent `/Users/eliaa/Code/AGENTS.md`.

## Build & Run

```bash
# Configure (first time, or after changing CMakeLists.txt). Defaults to Release.
cmake -B build -DCMAKE_BUILD_TYPE=Release

# Build the binary only (raylib is already fetched after first configure)
cmake --build build --target QuantumChess -j 4

# Run from the project root (assets/ are resolved relative to CWD)
./build/QuantumChess

# Or via the convenience target (runs from ${CMAKE_SOURCE_DIR})
cmake --build build --target run
```

```bash
# Board/quantum-mechanics unit tests (no raylib dependency, no network access
# needed — see tests/test_main.cpp and docs/QUANTUM_SPEC.md §11 Phase Q5)
cmake --build build --target QuantumChessTests -j 4
./build/QuantumChessTests
# or: cmake --build build --target test
```

Beyond the unit tests above: build with the target above (warnings are on)
and smoke-test the binary manually — the tests don't cover rendering, input,
or networking.

## Lint / Typecheck

- Compiler warnings are enabled via the `qc_warnings` interface target
  (`-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual`).
  A clean build should produce **no warnings from our code** (raylib's own
  headers are noisy — that's expected and ignored).
- `compile_commands.json` is generated in `build/` for clangd.

## Architecture

```
src/
  main/main.cpp      — entry point (creates Window, calls run())
  main/board.cpp     — game state, chess rules, quantum superposition mechanics
  main/types.cpp     — enums (SquareColor, PieceID, States) and Pos helpers
  main/window.cpp    — raylib rendering, input handling, UI, state machine, networking glue
  main/audio.cpp     — sound loading/playback (AudioManager)
  main/network.cpp   — TCP host/client multiplayer (NetworkManager)
  pieces/*.cpp       — Piece subclasses (Pawn/Rook/Knight/Bishop/Queen/King)
include/
  main/  pieces/     — matching headers
assets/              — PNG sprites + WAV sounds (loaded via relative paths)
docs/                — REVIEW.md (code review), plan.md (design plan)
```

### Key invariants
- `Board` owns classical pieces in `std::unique_ptr<Piece> pieces[8][8]`.
  **Quantum pieces are never stored there.** Each live `QuantumPiece` (see
  `types.h`) owns its actual `Piece` object in `Board::quantumPhysical`
  (a `map<QuantumPieceId, unique_ptr<Piece>>`), keyed by id — this is
  deliberate: an earlier design kept the physical object parked at the
  vacated origin square, which meant another piece moving onto that
  (correctly-reported-as-empty) square would silently destroy it. See
  `docs/QUANTUM_SPEC.md` §3 for the full writeup of that bug.
- Any number of pieces can be in superposition at once, and any one branch can
  be split again later — see `docs/QUANTUM_SPEC.md` §4 for the branch-tree
  model (`splitPiece`/`splitBranch`/`moveBranch`/`collapse`/`resolveAttack`).
  **Kings can never enter superposition** (check/checkmate assume exactly one
  king square each).
- `isEmpty`/`getPieceID` treat every live quantum branch square as occupied by
  that piece's type/color; a branch's own square is never itself "occupied"
  from its own perspective while its moves are being computed (see
  `Board::suppressQuantumId` / `materializeBranch`/`dematerializeBranch`).
- **A quantum piece's true position is never player-chosen.** The only way one
  resolves is a weighted random draw (`Board::collapse`/`resolveAttack`),
  triggered by a deterministic event (capture, promotion, delivering check).
  If you're tempted to add a "click a ghost to pick which one it is" path,
  don't — see `docs/QUANTUM_SPEC.md` §1 goal 1 and §7's bug writeup on why the
  old design did exactly that and was wrong.
- `Piece::getAttackSquares()` (default = `getValidMoves()`, overridden in Pawn)
  is used for check/castling-through-check detection — including every branch
  of an enemy quantum piece, since nobody knows which one is real (see
  `Board::isSquareAttacked`). Don't use `getValidMoves()` for attack detection
  — pawn forward moves aren't attacks.
- `Piece::seekTo()` repositions a piece without setting `hasMoved` — used only
  by `Board`'s legality-simulation and branch-materialization code. Never call
  it from anywhere else; use `setPosition()` for any move that really happens.
- `Window` is flip-aware: `squareToView`/`viewToSquare` convert between logical
  board coords and screen coords. All rendering and click detection go through
  `getSquarePosition`/`getSquare`, which apply the flip automatically.
- The network protocol is text-based, newline-delimited, and piece-id-aware:
  `MOVE|sr|sc|er|ec|pt`, `SPLIT|id|originR|originC|count|r1|c1|...`,
  `RESPLIT|id|branchR|branchC|count|r1|c1|...`, `BMOVE|id|branchR|branchC|destR|destC`,
  `COLLAPSE|id|resultR|resultC|pt`, `MISS`, `DISCONNECT`. See `network.cpp` and
  `docs/QUANTUM_SPEC.md` §9 for the authority rule (whichever side's action
  triggers a random draw is the side that rolls; the peer always applies the
  given result rather than re-rolling).

## Coding conventions

- C++17. Prefer `static_cast<T>` over C-style casts (existing C-style casts in
  `window.cpp` are pre-existing raylib-interop cruft — don't add more, but don't
  churn through converting them either without a dedicated PR).
- Initialize members with default values in the class body (e.g. `int x = -1;`).
- Mark read-only `Board`/`Window` methods `const`.
- Use `std::make_unique` for pieces; never `new`/`delete`.
- No `using namespace std;` in headers.

## Before committing

1. `cmake --build build --target QuantumChess -j 4` — must succeed with no
   warnings from our code.
2. `cmake --build build --target QuantumChessTests -j 4 && ./build/QuantumChessTests`
   — must report 0 failures.
3. Smoke-test the binary: launch, start a local game, make a few moves, try a
   quantum split, re-split one of its branches, and trigger a collapse (both
   by capturing a ghost and by capturing/promoting/checking from a branch).
4. If you change the network protocol, update both `sendMessage` and
   `receiveMessage` in `network.cpp`, and document the change in
   `docs/QUANTUM_SPEC.md` §9.
5. If you touch `Board` rules, double-check check/castling/promotion detection
   — and, since the quantum redesign, also check/checkmate/stalemate against a
   position with at least one live quantum piece (see the tests in
   `tests/test_main.cpp` for the pattern).

## Known issues / future work

See `docs/REVIEW.md` §7 "Remaining / future work" for the non-quantum backlog.
The biggest open item there is the `enum class` conversion (§2.1) — coordinate
with the maintainers before starting.

For the quantum mechanic specifically, see `docs/QUANTUM_SPEC.md` (now
implemented per its Q1–Q5 phases) for the full design and these known,
deliberate scope limits:
- A quantum piece's branch can't target another quantum piece's branch square
  (no "my ghost captures your ghost") — see §11 note in `Board::getQuantumBranchMoves`.
- No voluntary reveal action yet (§4.5) — collapse only happens via a
  deterministic event.
- Checkmate/stalemate don't force a collapse of their own; they rely on
  `isSquareAttacked` treating every branch as a threat, which is documented as
  a deliberate simplification in `docs/QUANTUM_SPEC.md` §2.3.
- `tests/test_main.cpp` is a small hand-rolled harness, not Catch2 — this
  sandbox had no network access to fetch it. Swap it in later if that changes.
