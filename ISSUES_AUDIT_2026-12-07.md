# QuantumChess — Audit & Improvement Plan (2026-12-07)

## Scope
Read-only audit of `Thenewchicken55/QuantumChess` (C++17, CMake, raylib 5.5). Local built tests run: `./build/QuantumChessTests` -> 11 tests, 45 checks, 0 failures.

## High-risk issues
- [ ] **Network trust/validation gap:** peer-supplied collapse/move data is accepted without full validation. `collapseForced()` / `resolveAttack()` can apply invalid winners; handlers trust coords. Validate winner belongs to referenced quantum piece and move is legal for side/state.
- [ ] **Network parsing/DoS robustness:** unbounded destination count parsing, fixed receive buffer can stall when no newline, malformed fields become 0 via `atoi`, disconnect vs would-block not distinguished.

## Medium issues
- [ ] Disconnect handling is ambiguous (`recv <= 0` treated as no message); no explicit disconnect message on quit.
- [ ] Promotion choice lost for rare “miss but survive onto promotion rank” quantum capture resolution (auto-queen path).
- [ ] Move history/SAN omits quantum split/resplit/collapse/miss actions.
- [ ] Release workflow builds/packages but does not run `QuantumChessTests`.
- [ ] Connect uses blocking DNS/connect; fixed port 5555 UX.

## Testing gaps
- [ ] Full chess rules regressions: castling, en passant, promotion choices, checkmate/stalemate.
- [ ] Quantum-check ambiguity end-to-end sequences.
- [ ] Network protocol round-trip/fuzz tests (malformed/oversized/stalled messages).
- [ ] CI gate running tests on PR/push.

## CI/CD / release
- [ ] Add test workflow (Linux/macOS at least) running `cmake --build build --target QuantumChessTests` and execute tests.
- [ ] Run tests before release packaging.
- [ ] Consider PR CI for formatting/static checks (`clang-format`/warnings).

## Similar repos / patterns to study
- raylib C++ chess projects for CI/release baselines and input/state-machine tests.
- Networked board-game projects with authoritative move validation and protocol versioning/fuzz tests.
- PGN/move-log implementations for representing nonstandard actions (quantum split/collapse annotations).

## Suggested agent skills/tooling
- Add “network protocol safety” checklist/skill (bounds checks, explicit disconnect, fuzz cases).
- Add “game rules regression” skill/test matrix (standard chess + quantum cases).
- Add CI skill/docs for CMake + raylib dependency cache.

## Implementation plan
1. Harden network message parsing/validation and collapse winner checks.
2. Add protocol tests + CI test workflow.
3. Record quantum actions in history/SAN-like log.
4. Improve connect/disconnect UX and promotion edge case.
