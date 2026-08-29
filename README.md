# QuantumChess

Chess with a quantum twist — pieces exist in **superposition** and their true
position is hidden until a **critical event** forces the quantum state to collapse.

## The Quantum Mechanic

Unlike standard chess where every move is deterministic, QuantumChess lets you put
pieces into **superposition** — and keep splitting them further:

1. **Select a piece** — click one of your pieces
2. **Pick destinations** — choose **one or two** target squares for that piece
3. **Superposition** — if you pick two squares, your piece exists on **both squares
   simultaneously**, shown as a ghosted overlay with its odds on each square
4. **Split again** — on a later turn, click one of its ghost squares and give
   it two new destinations: that branch splits into two, each carrying half
   its previous odds, while its sibling branch is untouched. Any number of
   your pieces can be in superposition, each with its own branch tree, at once.
5. **Collapse** — nobody, including you, knows which branch is real until a
   deterministic event forces the whole tree to resolve to one square (a
   weighted random draw, never a player's choice):
   - An opponent tries to **capture** one of its branches
   - The piece **captures** something, **promotes**, or **delivers check**
     from one of its branches

This creates uncertainty, bluffing opportunities, and entirely new tactical depth.
See `docs/QUANTUM_SPEC.md` for the full rules and architecture.

### Example
Your knight at e4 can move to either f6 or g5. You select both — each is now 50%.
Next turn, you split the f6 branch further into f6→h5 or f6→g8: the tree is now
h5 (25%), g8 (25%), g5 (50%). If your opponent moves a pawn to attack g5, the
whole tree collapses: 50% of the time the knight was really there and is
captured; the other 50% it reveals itself safely on h5 or g8 instead, and the
opponent wasted their move.

## Current Status

All core features are implemented:

- Full chess rules (all piece movements, castling, en passant, **pawn promotion
  with piece choice**, check/checkmate/stalemate detection)
- Quantum superposition: any number of pieces at once, recursive branch
  splitting, always-random (never player-chosen) collapse — see
  `docs/QUANTUM_SPEC.md`
- Local, hot-seat, and TCP network multiplayer
- Sound effects (move, capture, quantum enter/collapse, check, checkmate, miss)
- Move history panel (algebraic notation), captured-pieces tray, coordinate labels
- Board flip (Black's perspective), debug overlay, audio mute toggle
- raylib 5.5 rendering

See `docs/REVIEW.md` for a full code review and `docs/plan.md` for the design plan.

## Downloading a release

Grab the latest build for your platform from
[Releases](https://github.com/Thenewchicken55/QuantumChess/releases) —
`QuantumChess-macos.dmg`, `QuantumChess-Setup.exe` (Windows), or
`QuantumChess-linux.tar.gz`.

**macOS will refuse to open it the first time.** Depending on your macOS
version you'll see either "cannot be opened because the developer cannot
be verified" or (on Sequoia and later) "Apple cannot check it for
malicious software" with only "Show in Finder"/"OK" and no bypass button
at all. Neither is a build problem — it's Gatekeeper's standard treatment
of any app that isn't signed with a paid Apple Developer ID and notarized
(a $99/year Apple program this project isn't enrolled in). The reliable
fix, regardless of which dialog you get:

1. Move `QuantumChess.app` to `/Applications` (or wherever you want it).
2. Open Terminal and run:
   ```
   xattr -dr com.apple.quarantine /Applications/QuantumChess.app
   ```
   (adjust the path if you put it somewhere else)
3. Open it normally from now on — no more warning.

If you'd rather not use Terminal, try **System Settings → Privacy &
Security**, scroll to the Security section, and look for an "Open Anyway"
button next to a note about QuantumChess — this only appears after a
blocked launch attempt, and not on every macOS version.

## Building

### Prerequisites
- CMake 3.30+
- C++17 compiler
- Raylib 5.5 (fetched automatically via FetchContent)

### Build & Run
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target QuantumChess -j 4
./build/QuantumChess
```

Or via the convenience target (runs from the project root so `assets/` resolve):
```bash
cmake --build build --target run
```

### Assets
Sprites (`assets/*.png`) and sounds (`assets/*.wav`) are loaded via relative paths,
so run the binary from the project root (the `run` target does this for you).

### Build types
`CMAKE_BUILD_TYPE` defaults to `Release`. Pass `-DCMAKE_BUILD_TYPE=Debug` for a
debug build with assertions. Compiler warnings are always on via the `qc_warnings`
interface target.

### Tests
`Board`'s quantum mechanics have a small unit test suite (no raylib/network
dependency):
```bash
cmake --build build --target QuantumChessTests -j 4
./build/QuantumChessTests
```

## Controls

| Input | Action |
|-------|--------|
| Left click | Select piece / destination / dialog button |
| `Q` | Toggle quantum (superposition) vs normal move mode |
| `F` | Flip board perspective |
| `R` | Restart game (local / hot-seat only) |
| `M` | Toggle audio mute |
| `F1` | Toggle debug overlay (FPS, state, coords) |
| `L` / `H` / `O` / `J` | Title-screen shortcuts: Local / Hot-seat / hOst / Join |
| Escape | Back / quit (context-sensitive) |

## Game Modes

- **Local**: one player, both sides visible (good for analysis).
- **Hot-Seat**: pass-and-play with a "pass to [player]" blind between turns.
- **Host / Join**: TCP multiplayer. Host listens on port 5555; the client enters
  the host's IP. Both sides run the board independently and sync moves over the
  text protocol (see `docs/REVIEW.md`).

## License

See `LICENSE`.
