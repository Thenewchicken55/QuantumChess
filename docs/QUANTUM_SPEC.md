# QuantumChess — Quantum Mechanic Architecture & Spec

Status: **implemented** (Phases Q1–Q5 in §11 all landed in one pass — see
"Implementation notes" at the end of this document for the handful of places
the shipped code deviates from the proposal below, and why). Supersedes the
"superposition" sections of `docs/plan.md` and `docs/REVIEW.md` §1/§4 where
they conflict with this document.

Written after reading the current implementation (`board.h/.cpp`, `window.h/.cpp`,
`types.h`, `network.h`) end to end. Section 2 states the rule as the player
experiences it. Section 3 explains precisely why the current code can't support
that rule. Sections 4–9 are the target architecture. Section 10 is the bug list.
Section 11 is the phased migration.

---

## 1. Design goals

1. **One piece, one truth.** A piece in superposition genuinely doesn't have a
   determined position — not even the owner knows which ghost is "real" — until
   an *observation* forces collapse. No UI path may let the owner pick which
   ghost becomes real; that isn't quantum, it's a decoy with a manual reveal
   button, and it defeats the bluffing goal in `docs/plan.md`.
2. **Splits compound.** A superposed piece can be split again on a later turn.
   Splitting one branch of an existing tree produces two children that share
   the parent's probability — it must not silently re-normalize every other
   branch to equal odds.
3. **Multiple pieces can be quantum at once.** The current code has room for
   exactly one superposed piece on the whole board (`Board::superposition` is a
   single struct, not a collection). That's a severe and confusing limitation:
   the player who put a knight in superposition can't do the same with a
   bishop next turn. The target model supports N independent quantum pieces.
4. **Observation is total for that piece, not partial.** Any deterministic
   event touching a quantum piece (it captures, it's captured, it castles, it's
   the piece giving check, it promotes, the game ends) collapses its *entire*
   branch tree to one real square before the event resolves. Partial collapse
   (leaving some branches ambiguous while resolving one) is not physically
   coherent and must not exist as a code path.
5. **Legible at a glance.** A new player should understand, without reading a
   manual, that a faded piece on two squares is "maybe here, maybe there," what
   percentage chance is on which square, and what just happened when it snaps
   to one square. Sound + a short animation carry information a static frame
   can't.
6. **No hidden desync.** Network play must never let the two clients disagree
   about which branches exist, what their probabilities are, or which one is
   real after a collapse. This is the single most important correctness bar —
   a quantum chess game where the two players' boards disagree is unplayable
   and unfixable after the fact (see §10 for the current desync bugs).

---

## 2. The mechanic, precisely

### 2.1 Entering superposition
On your turn, select one of your pieces and choose **two legal destinations**
for it (instead of one). The piece leaves its origin square and now exists as
two **branches**, each a 50% chance, on the two destinations. The origin square
becomes empty. This is a "split."

### 2.2 Living with superposition
A quantum piece does not auto-collapse at the end of a turn. On a later turn,
if it's your quantum piece and neither branch has collapsed, you may:
- **Split a branch further.** Click one of its ghost squares, then choose two
  new legal destinations *from that square*. That branch is replaced by two
  child branches, each carrying **half of the parent's probability**. E.g. a
  50% branch splits into two 25% branches; the other original branch is
  untouched at 50%. The tree can grow arbitrarily deep (bounded only by legal
  moves existing from a given square) — a piece could end up as three or four
  live branches at 25%/25%/50%, etc.
- **Move a branch normally (without splitting).** Click one ghost square, pick
  one destination. That branch moves there, still a branch (still hidden),
  still carrying its prior probability. The other branch(es) are unaffected.
- Both actions above are legal moves from the perspective of check/pin rules
  evaluated **as if that branch were the real piece** — see §4.3 for how
  legality is checked without knowing the truth yet.

Enemy pieces may target either branch's square exactly as if a real piece sat
there (a ghost square is "occupied" for movement/capture purposes).

### 2.3 Observation (collapse)
The entire tree for a quantum piece collapses to a single real square,
weighted by the branches' probabilities, the instant any of these happens:
- An opponent's move captures on one of its branch squares.
- The quantum piece itself captures an enemy piece from one of its branches.
- The quantum piece delivers check, is the piece that castles, is a pawn
  reaching the last rank (promotion), or the game reaches checkmate/stalemate
  and this piece's true position matters to that determination.
- The owning player chooses to observe it voluntarily (a "reveal" action, kept
  deliberately rare/costly — see §4.5) — this still resolves **randomly** by
  the branch weights; the player does not get to pick the outcome.

Collapse mechanics:
1. Roll a weighted random choice over the live branches (weights = current
   probabilities, which always sum to 1.0).
2. The piece becomes real at the chosen square; every other branch square
   becomes empty (its ghost vanishes) — nothing else was ever there.
3. If the collapse was triggered by an opponent's capture attempt aimed at a
   *different* branch than the one that won the roll, the capture **misses**:
   the attacking piece does not move, its turn is spent, and a "miss" cue
   plays. If the roll matches the targeted branch, the capture **succeeds**
   normally.
4. If the collapse was triggered by the quantum piece's own move (it was
   trying to capture, castle, promote, or its move would deliver check), the
   *resolved* square is used to actually decide whether that move is legal
   and what it does. If the branch that was being acted through doesn't win
   the roll, that specific action (capture/castle/promotion/check) simply
   didn't happen — the piece is now known to be at the winning square instead
   with no action taken this turn (this is a deliberate risk of playing
   quantum near a critical moment: you may declare an action for a branch that
   turns out not to have been the real piece).

### 2.4 Sound & feedback loop the player should feel
- Split → an "ethereal" two-tone chime, ghosts fade in with a purple
  entanglement line between every pair of live branches belonging to the same
  piece.
- Further split of one branch → same chime, softer/higher-pitched (signals
  "this is a re-split, not a fresh piece").
- Collapse (any cause) → a distinct "snap" sound + brief screen-shake/particle
  burst at the winning square; losing squares' ghosts fade out with a soft
  "dissipate" whoosh, not silence — silence reads as a bug, not as nothing.
- Capture attempt that misses due to collapse → a "whiff" sound, visually the
  attacker's piece pulls back slightly instead of landing on the target
  square.
- Every event above should be distinguishable by ear alone; see §8 for the
  full table.

---

## 3. Why the current code can't do this (gap analysis)

| Target requirement | Current reality | File |
|---|---|---|
| Multiple simultaneous quantum pieces | `Board` has one `SuperpositionState superposition` member — a single struct, not a keyed collection. A second piece can't enter superposition while one is active. | `board.h:24`, `types.h:62-68` |
| Weighted branch tree, re-split preserves sibling odds | `positions` is a flat `vector<Pos>`; probability is always `100 / positions.size()` (`getSuperpositionProbability`, `board.cpp:460-468`). Every branch is always equal-weight — splitting one branch further would incorrectly flatten every branch to equal odds instead of halving just the split one. | `board.cpp:442-451, 460-468` |
| Owner never chooses the real branch | `Board::collapseToPosition(Pos pos)` moves the piece to a **caller-chosen** square with no randomness (`board.cpp:453-458`), and `window.cpp:535-538` / `560-563` route a click on your own ghost straight back to re-selecting the origin — but the plan.md text ("click a ghost square → collapse to that position") documents *player-chosen* collapse as intended behavior. This is the opposite of "hidden until observed." | `board.cpp:453-458`, `docs/plan.md:112-114` |
| Weighted random collapse | `collapseSuperposition()` does do a correct uniform random pick (`board.cpp:470-481`) — but only for the *opponent-triggers-it* path, and "uniform" is only correct because today every branch happens to be equal-weight anyway (see row above). Once branches carry different weights this must become a weighted draw. | `board.cpp:470-481` |
| Split-then-move-without-splitting for one branch | Not modeled at all — `addSuperpositionPositions` only **adds**, it has no notion of "replace this one branch with two children," and there's no operation for "move this one branch to a new single square while leaving the tree otherwise intact." | `board.cpp:442-451` |
| Own-move legality evaluated per-branch (pins/check) | `isLegalMove` simulates against the single `pieces[][]` array; a quantum piece's origin square is already "empty" per `isEmpty()`, so a branch move is evaluated as if the piece already isn't on the board anywhere else — this happens to work for the 2-branch case but was never designed for N branches or for "does moving this branch leave MY king in check via a different branch's real position," which is genuinely ambiguous by design (nobody knows the true position) and needs an explicit ruling (see §4.3). | `board.cpp:238-304` |
| Network state agreement | `NetMessage::data` is a fixed `int[6]` — enough for one origin + two destinations, not a variable-depth tree. `NetMsgType::Quantum` handling on receipt (`window.cpp:460-476`) assumes the single global `superposition` slot exists or doesn't; there is no piece identifier, so two different quantum pieces can't be addressed independently over the wire. | `network.h:25-29`, `window.cpp:460-476` |

Everything in this table is a **redesign**, not a bug — the current code is a
reasonable v1 for "exactly one piece splits exactly once," but the mechanic the
user wants (recursive splitting, multiple concurrent quantum pieces) requires
the data model in §4.

---

## 4. Target data model

### 4.1 Types (`types.h`)

```cpp
using QuantumPieceId = int;   // stable id, assigned on first split, unique per game

struct Branch {
    Pos pos;
    double probability;        // 0 < p <= 1; siblings under one QuantumPiece sum to 1.0
    Pos cameFrom;               // for animating "this ghost moved from X to Y"
};

struct QuantumPiece {
    QuantumPieceId id = -1;
    PieceID pieceType = InvalidPiece;
    SquareColor color = InvalidColor;
    Pos originSquare;           // square vacated on the very first split; kept only
                                 // for the "re-collapse to here if all branches turn
                                 // out illegal" edge case (see §4.4)
    std::vector<Branch> branches;   // size >= 2 while active
};
```

`SuperpositionState` (singular) is deleted. `Board` owns
`std::vector<QuantumPiece> quantumPieces;` instead — one entry per currently-
superposed piece, removed from the vector the instant it fully collapses.

### 4.2 Board API (replaces the `Board::*Superposition*` methods)

```cpp
QuantumPieceId splitPiece(Pos originSquare, const std::vector<Pos>& dests,
                           PieceID type, SquareColor color);
                           // first-ever split of a classical piece: creates a
                           // new QuantumPiece with N equal-probability branches.

bool splitBranch(QuantumPieceId id, Pos branchSquare,
                  const std::vector<Pos>& newDests);
                  // replaces the branch at branchSquare with len(newDests)
                  // children, each carrying probability(branchSquare)/len(newDests).

bool moveBranch(QuantumPieceId id, Pos branchSquare, Pos dest);
                  // moves one branch's square without changing branch count
                  // or probabilities.

Pos collapse(QuantumPieceId id, std::optional<Pos> forcedTarget = std::nullopt);
                  // weighted random draw over branches (ignores forcedTarget
                  // unless a test seed is forcing it); moves the real piece
                  // there, erases the QuantumPiece from quantumPieces, returns
                  // the resolved square. `forcedTarget` exists ONLY for unit
                  // tests seeding the RNG deterministically — it must never be
                  // reachable from any player-facing code path.

const QuantumPiece* quantumPieceAt(Pos square) const;   // origin or any branch
const std::vector<QuantumPiece>& getQuantumPieces() const;
```

`isEmpty(Pos)` / `getPieceID(Pos)` walk `quantumPieces` the same way they
currently walk the single `superposition` struct, just across all entries.

### 4.3 Legality ruling for branch moves (the ambiguous case)

Moving/splitting a branch must be legal chess-wise **assuming that branch is
the real piece and every other branch does not exist** — i.e. run the normal
`isLegalMove` simulation with only that one branch materialized at its square
and all sibling branches (and the classical board) unchanged otherwise. This
means:
- A branch move that would expose *that hypothetical* king to check is
  illegal, exactly like today.
- A branch is **not** checked against "what if a different sibling branch is
  the real piece and that changes who's pinned" — that would require
  reasoning about the opponent's own uncertainty, which is out of scope and
  not fun; the existing single-branch-at-a-time simulation already does the
  right thing here by construction, it just needs to loop per-branch instead
  of assuming exactly one.

### 4.4 Edge case: what if collapse lands on a now-illegal square?

Can't happen by construction — branch squares are only ever created via
`getPiecesMoves`-validated destinations, and nothing else on the board can
move onto an empty branch square (branch squares read as occupied via
`isEmpty`). No special handling needed; call this out in code as an assertion,
not a runtime `if`.

### 4.5 Voluntary reveal

Kept out of MVP (§11 Phase 2+). If added later: a player may voluntarily
collapse their own quantum piece, but the outcome is still the weighted random
draw — the *only* thing "voluntary" buys is triggering it early, not choosing
where it lands. Suggested cost: it uses your whole turn (no other move that
turn), so it's a real decision, not a free peek.

---

## 5. State machine (`Window`)

Replace `States{selectPiece, selectDest1, selectDest2, quantumConfirm,
gameEnded}` with:

```
IdleSelect
  → (click own piece)              → PieceSelected
PieceSelected
  → (click own quantum-branch sq.) → BranchSelected      [instead of redirecting
                                                            to the origin square —
                                                            see bug fix in §10]
  → (click same piece again)       → IdleSelect
  → (click destination, quantumMode=false) → execute move → IdleSelect
  → (click destination, quantumMode=true)  → PickingDest1
PickingDest1
  → (click 2nd destination)        → confirm dialog → splitPiece/splitBranch → IdleSelect
  → (Esc)                          → PieceSelected
BranchSelected      (a quantum piece's branch was clicked; equivalent to
                     PieceSelected but the "piece" is a branch, not a classical
                     piece — same downstream flow: quantumMode picks split-again
                     vs. move-without-splitting)
GameEnded
```

Key UX fix: today, clicking your own ghost square silently re-routes selection
to the *origin* square (`window.cpp:535-538, 560-563`), which is how "click a
ghost → collapse it" ended up implemented as instant, player-chosen collapse
(§3 table, row 3). The target flow instead treats the clicked branch itself as
the selected unit — its own square is where the next move/split starts from —
which is what makes `splitBranch`/`moveBranch` (operating on *that* branch)
well-defined.

---

## 6. Rendering

- Every live branch of a `QuantumPiece` renders as a ghost (alpha ∝ its
  probability — a 50% branch a bit more solid than a 12.5% one) with its
  percentage label.
- Entanglement lines connect **all sibling branches of the same
  `QuantumPieceId`**, not just a fixed pair — for a 3+ branch tree this is a
  small fan of lines from a shared centroid, or pairwise lines with reduced
  alpha; either is fine, but it must visually group siblings distinctly from
  a second unrelated `QuantumPiece`'s ghosts elsewhere on the board (use a
  per-piece hue offset on the same purple family, or the piece's own
  identity — don't render two unrelated quantum pieces with visually
  identical, indistinguishable ghost styling).
- Origin square (`QuantumPiece::originSquare`) is not drawn once the piece has
  had at least one branch move away from it (today the ORIGINAL is drawn
  faded forever — only useful for the very first split's animation).

---

## 7. Bug list to fix regardless of the redesign

Carried forward from `docs/REVIEW.md` because they're still present and are
"bug-free" blockers independent of the quantum redesign:

- **Network desync**: confirm `endTurn()` still sets `waitingForOpponent` for
  network games and `Miss` still toggles `currentPlayer` after this refactor —
  these were fixed once (REVIEW §1.1/§1.2) but the quantum network message
  format is being replaced (§9), so re-verify both paths aren't silently
  reintroduced by the new message types.
- **`getMouse()` / macOS offset**: confirmed removed; re-check after any
  window-handling changes made alongside this work.
- Extend `docs/REVIEW.md` §2.1 (`enum class` conversion) to also cover the new
  `QuantumPieceId`/`Branch`/`QuantumPiece` types when they're introduced — write
  them as `enum class`/strongly-typed from day one rather than adding to the
  backlog.

New, found while writing this spec:

- **[HIGH] Player-chosen collapse is not quantum.** `Board::collapseToPosition`
  + the click-redirect in `window.cpp:535-538/560-563` let the owner force
  their piece onto any ghost square with certainty. This directly contradicts
  `docs/plan.md`'s own stated goal ("its true position is hidden from **both
  players**"). Must be replaced per §4.2/§5 before this can be called quantum
  chess rather than "chess with a fake-out move."
- **[HIGH] Single global superposition slot.** Confirmed in §3 — blocks the
  entire "either of those can split again" ask if a second piece needs to be
  quantum simultaneously (or even before the first resolves).
- **[MEDIUM] `getSuperpositionProbability` assumes uniform branches.** Will
  produce wrong percentages the instant unequal-weight branches exist (as soon
  as `splitBranch` ships). Replace with a per-branch probability read directly
  off `Branch::probability`, no derived division.

---

## 8. Sound design (event → asset)

| Event | Sound | Notes |
|---|---|---|
| Classical move | `move.wav` | unchanged |
| Classical capture | `capture.wav` | unchanged |
| First split of a piece | `quantum_enter.wav` | unchanged |
| Re-split of an existing branch | `quantum_enter.wav`, pitched up ~15% | needs a pitch param on `AudioManager::playQuantumEnter` (raylib `SetSoundPitch`), or a distinct `quantum_resplit.wav` if pitch-shifting reused assets sounds bad in testing |
| Branch moves without splitting | `move.wav` | it's a normal move of a hidden piece — no need to signal "quantum" again, the ghost visuals already do |
| Collapse — owner's piece wins the roll on a capture attempt | `quantum_collapse.wav` then `capture.wav` | resolve-then-consequence, not simultaneous, so the player hears "reveal" before "impact" |
| Collapse — capture attempt misses | `quantum_collapse.wav` then `miss.wav` | |
| Collapse — voluntary/other cause, no capture involved | `quantum_collapse.wav` alone | |
| Check delivered | `check.wav` | unchanged |
| Checkmate | `checkmate.wav` | unchanged |
| Illegal click/move | `move_invalid.wav` | unchanged |
| UI button | `button_click.wav` | unchanged |

`AudioManager` needs one new capability: pitch-shifted or alternate-asset
playback for the re-split cue. Everything else in this table already has an
asset and a call site.

---

## 9. Network protocol v2

Current `NetMessage{type, int data[6], text}` (`network.h:15-29`) can't name
*which* quantum piece a message is about, nor carry a variable-length branch
list. Replace with a piece-id-carrying, variable-arity message:

```
SPLIT   <pieceId> <originR> <originC> <destCount> <r1> <c1> <r2> <c2> ...
RESPLIT <pieceId> <branchR> <branchC> <destCount> <r1> <c1> ...
BRANCH_MOVE <pieceId> <branchR> <branchC> <destR> <destC>
MOVE    <startR> <startC> <endR> <endC> [<promoteTo>]   (classical, unchanged)
COLLAPSE <pieceId> <resolvedR> <resolvedC>
         (sender is authoritative for the RNG draw — see below)
MISS    <attackerR> <attackerC> <targetR> <targetC>
DISCONNECT
```

Authority rule to prevent desync: **the player whose branch is being resolved
does not roll the dice for their own opponent's capture attempt.** Concretely:
whichever side's local `Board::collapse()` call is triggered by *their own*
action (their move captures, castles, promotes, or is a voluntary reveal)
computes the random draw and sends `COLLAPSE` with the resolved square; the
receiving side applies it verbatim rather than re-rolling. When an opponent's
capture attempt is what triggers the collapse, the piece's *owner* is the one
who rolls (they own the RNG state for their own piece) and sends `COLLAPSE`
back to the attacker, who then also learns whether their `MOVE`/capture
succeeded or should be treated as `MISS`. This mirrors the existing
`Miss`-message design, just generalized to N branches and needs the same
turn-toggle discipline that REVIEW §1.2 already flagged as a historical bug
site — re-test it explicitly once this ships.

---

## 10. Bug-free bar (acceptance checklist before calling this done)

- [ ] Two clients never disagree on: which `QuantumPiece`s exist, their branch
      squares, their probabilities, or the resolved square after a collapse.
- [ ] No code path lets a player choose which branch becomes real.
- [ ] Re-splitting a branch leaves sibling branches' probabilities untouched.
- [ ] `getSuperpositionProbability`-equivalent always reads real per-branch
      values, never derives them from `positions.size()`.
- [ ] Two independent `QuantumPiece`s can coexist, split, and collapse without
      interfering with each other's state or rendering.
- [ ] Every event in §8's table produces its sound in a manual playtest.
- [ ] Checkmate/stalemate detection accounts for a quantum piece's branches as
      candidate blocking/capturing moves the same way classical pieces are —
      confirm `isCheckmate`/`isStalemate` (currently iterating `pieces[][]`
      only, `board.cpp:378-404`) are extended to consider quantum pieces once
      §4 lands, or deliberately document why not.

---

## 11. Phased migration

1. **Phase Q1 — data model.** Introduce `QuantumPiece`/`Branch`, port the
   existing single-piece behavior onto it losslessly (still one piece at a
   time is fine here), delete `collapseToPosition`'s player-forced-collapse
   path and the click-redirect that enables it. Ship with the *existing* 2-way
   split UX otherwise unchanged, so this phase is reviewable in isolation.
2. **Phase Q2 — recursive split + multi-piece.** Implement `splitBranch`,
   `moveBranch`, allow N concurrent `QuantumPiece`s. Update rendering for
   per-piece grouping and non-uniform ghost alpha.
3. **Phase Q3 — network v2.** New message format + authority rule (§9).
   Requires a same-machine two-instance smoke test (host + client) for every
   scenario in §10's checklist, not just single-player.
4. **Phase Q4 — audio/polish.** Pitch-shifted re-split cue, ordered
   collapse→consequence sound sequencing, particle/screen-shake on collapse.
5. **Phase Q5 — tests.** Catch2 unit tests for: split probability math,
   re-split halving, weighted collapse distribution (statistical, over N
   trials), legality-per-branch simulation, checkmate/stalemate with a
   quantum piece on the board.

Each phase should update this document's status line and `docs/plan.md`'s
phase table when it ships, the same way Phase 6 (hardening) already does.

---

## 12. Implementation notes (deviations from the proposal above)

Written after implementing Q1–Q5 in `board.h/.cpp`, `window.h/.cpp`,
`network.h/.cpp`, `audio.h/.cpp`, `piece.h/.cpp`, and `tests/test_main.cpp`.
Everything in §1–§11 above shipped as designed except:

- **Kings can never enter superposition.** Not called out explicitly above,
  but required: `findKing()`/`isInCheck()` assume exactly one square per king,
  which a quantum king would break. `Board::splitPiece` rejects it
  (returns `kInvalidQuantumId`); see `docs/REVIEW.md`/`AGENTS.md` for the
  same note.
- **A quantum piece's branch cannot target another quantum piece's branch
  square** (`Board::getQuantumBranchMoves` filters these out). §2.3's model
  of "any deterministic event collapses the whole tree" gets genuinely
  ambiguous when the event is one quantum piece's branch capturing another's
  — whose collapse happens first affects whose piece ends up on the board.
  Classical-piece-captures-quantum-branch is unaffected and works exactly as
  specified (`Board::resolveAttack`). Quantum-vs-quantum capture is deferred;
  it would need a two-piece joint resolution this pass didn't design.
- **Network authority rule is simpler than §9 proposed.** Rather than "the
  piece's owner always rolls," the shipped rule is "whichever side's client
  locally triggers a random draw (attacker capturing a ghost, or the owner's
  own branch action revealing it) is the side that rolls, and it transmits
  the definitive resolved square so the peer applies it via
  `Board::collapseForced`/`resolveAttack(..., forcedWinner=...)` without
  re-rolling." Both rules are equally desync-safe (exactly one side ever
  calls the RNG per event); the shipped one needed no new round-trip
  handshake on top of the existing turn-based message flow. See
  `attemptCaptureOnEnemyBranch`/`executeBranchMove` in `window.cpp`.
- **No voluntary reveal action** (§4.5) — out of scope for this pass, as the
  original proposal already allowed.
- **Checkmate/stalemate don't force a collapse of their own** — `isCheckmate`/
  `isStalemate` (see `board.cpp`) now do consider every quantum piece's
  branches as candidate escaping/blocking moves (per §10's acceptance
  checklist), and `isSquareAttacked` treats every branch of an enemy quantum
  piece as a threat unconditionally. Between those two, game-end detection
  stays conservative and consistent without ever needing to force a piece to
  reveal itself just to answer "is this checkmate."
- **Promotion choice on a *survival* collapse defaults to Queen.**
  `Board::resolveAttack`'s "the piece survived at a different branch, which
  happens to be on the back rank" edge case doesn't show the promotion-piece
  picker (that dialog exists for the *attacking* piece's own promotion and
  for a branch's own deterministic-move promotion, both via `Board::collapse`
  — see `performPromotion` in `window.cpp`). This edge case (a pawn's
  surviving branch happening to sit on the last rank) is rare enough that a
  default-to-Queen was judged not worth a second dialog path; revisit if
  playtesting says otherwise.
- **Tests use a small hand-rolled harness, not Catch2** (`tests/test_main.cpp`)
  — this sandbox had no network access to `FetchContent` Catch2 when this was
  written. The test bodies are ordinary functions and would port over with
  minimal changes if Catch2 (vendored or fetched) is added later.
- **`Piece::seekTo()`** was added as a side effect of this work, not called
  for in the original plan: `Board::isLegalMove`'s simulate-and-undo path was
  calling `setPosition()` (which sets `hasMoved = true`) on every hypothetical
  move it checked — including moves that were never actually played. In
  practice this meant *merely enumerating a king or rook's legal moves*
  (which happens every time you click one, to highlight its options)
  permanently disabled castling for that piece. `seekTo()` repositions
  without touching `hasMoved`, and `isLegalMove`'s undo/redo steps now use it
  instead. This was a real, pre-existing bug independent of the quantum
  redesign, found because the branch-materialization machinery needed a
  non-mutating position setter anyway.

## 13. Check-ambiguity resolution (added post-launch)

Playtesting surfaced that §2.3's original "any branch of an enemy quantum
piece threatens the king ⇒ conservatively treat it as check" rule, while safe
for *move legality* (a king can never step into a square any branch might
attack), was wrong for *announcing* check: it let the game declare "White in
check" — and run checkmate/stalemate detection — off a guess, before anyone's
quantum piece had actually revealed itself. That's a second flavor of the same
mistake §7 already called out (revealing information the mechanic is supposed
to keep hidden).

Fix: **"is the king really in check" is now itself a deterministic event that
forces a collapse**, at the start of whichever player's turn it would affect,
before they can act:

- `Window::maybeResolveCheckAmbiguity()` runs once per turn, right before the
  player is allowed to select anything. It finds every enemy quantum piece
  with a branch attacking the current player's king
  (`Board::quantumPieceThreatensSquare`, `Window::findAmbiguousThreats`). If
  there are none, check/checkmate/stalemate are trustworthy immediately and
  the turn proceeds normally.
- If there are any, input freezes and a purely theatrical "Resolving
  superposition..." dice-roll overlay plays for ~0.9s
  (`Window::drawCheckResolutionOverlay`) — the actual outcome is still decided
  the instant the timer ends, by the same weighted `Board::collapse()` used
  everywhere else; the animation sells "this was always secretly decided,"
  it doesn't change how it's decided. `Window::finishCheckResolution()`
  collapses every such piece, *then* runs `checkGameEnd()` and plays the
  check/checkmate cue.
- Move *legality* (can't step your own king into an ambiguous threat) is
  deliberately left conservative/unchanged — resolving that would mean
  reasoning about what the opponent doesn't know either, which is a much
  bigger feature than "tell me honestly whether I'm in check right now."
- This subsumes §2.3's "delivers check" trigger for the *acting* piece: a
  branch move in `Window::executeBranchMove` no longer collapses on
  `isInCheck()` becoming true (that was also buggy — an unrelated pre-existing
  ambiguous check from a *different* quantum piece could make it fire and
  collapse the wrong piece). Only capture and promotion remain deterministic
  triggers there; check is handled uniformly, for every quantum piece at
  once, by the mechanism above.
- **Network**: only the client for whom it's genuinely their turn
  (`!waitingForOpponent`) ever rolls; it sends the result via a new
  `CheckResolve` message (distinct from `Collapse` — it must *not* toggle
  whose turn it is, since the turn already changed via the move/split message
  that preceded it). The peer applies it via `collapseForced` and, like the
  resolver, only calls `checkGameEnd()` once no ambiguous threat remains on
  its own mirrored board (`Window::finalizeIfNoAmbiguity`) — it doesn't need
  to count incoming messages, just re-check after each one.
- The peer who is *not* on turn doesn't get its own dice-roll animation for
  this — it just sees "Waiting for opponent..." for that ~0.9s, then the
  board updates. Fine for correctness; a nice follow-up would be mirroring
  the overlay on both screens.

## 14. Other fixes from the same pass

- **Toggling quantum mode off mid-pick now cancels the in-progress split**
  instead of leaving the game stuck in `selectDest2`/`quantumConfirm` with a
  mode that no longer matches what those states mean. It falls back to
  picking one normal destination for the same piece/branch.
- **A piece with exactly one legal destination no longer forces the
  two-destination quantum flow.** Previously, selecting such a piece in
  quantum mode and picking its only destination advanced to `selectDest2`
  waiting for a second choice that could never come — a dead end only
  escapable via Esc/Cancel. Both the click and the drag-release paths now
  check `validMovePositions.size() > 1` before entering `selectDest2`.
- **A dragged quantum branch no longer double-renders** — it used to stay
  drawn as a ghost at its origin square for the entire drag, in addition to
  the floating piece following the cursor (classical piece dragging already
  hid the origin correctly; the quantum ghost path didn't).
- **A capture-attempt miss now plays the miss sound on the network peer's
  screen too.** It previously played the (identical-looking) move sound there
  instead, because the generic `Collapse` handler couldn't distinguish "this
  piece moved/split deterministically" from "this piece was attacked and
  survived" — `Collapse` now carries a `wasMissAttempt` flag for exactly that.
  The vestigial `NetMsgType::Miss` message this replaced was, on inspection,
  never actually sent by anything (`sendNetworkMiss` was a no-op stub) — removed.
