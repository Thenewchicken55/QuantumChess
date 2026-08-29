// Minimal, dependency-free test harness for Board's quantum mechanics (see
// docs/QUANTUM_SPEC.md §11 Phase Q5). No network access was available while
// writing this, so this isn't Catch2 — it's a tiny assert-and-report runner.
// Swap it for Catch2 (vendored or FetchContent'd) whenever that's available;
// the test bodies below would port over almost unchanged.

#include "board.h"
#include "types.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

void expect(bool cond, const char* file, int line, const char* expr) {
    ++g_checks;
    if (!cond) {
        ++g_failures;
        std::printf("  FAIL %s:%d: %s\n", file, line, expr);
    }
}

#define EXPECT(cond) expect((cond), __FILE__, __LINE__, #cond)

struct Test { const char* name; std::function<void()> fn; };
std::vector<Test>& registry() {
    static std::vector<Test> r;
    return r;
}
struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, fn}); }
};
#define TEST(name) \
    void name(); \
    Registrar registrar_##name(#name, name); \
    void name()

bool approxEq(double a, double b, double eps = 1e-9) { return std::fabs(a - b) < eps; }

} // namespace

// --- Split / re-split probability math --------------------------------------

TEST(split_creates_equal_probability_branches) {
    Board b;
    QuantumPieceId id = b.splitPiece({1, 4}, {{3, 4}, {2, 4}}); // white pawn e2 -> e4 or e3
    EXPECT(id != kInvalidQuantumId);
    const QuantumPiece* qp = b.getQuantumPiece(id);
    EXPECT(qp != nullptr);
    EXPECT(qp->branches.size() == 2);
    for (auto& br : qp->branches) EXPECT(approxEq(br.probability, 0.5));
}

TEST(splitting_three_ways_gives_equal_thirds) {
    Board b;
    // Knight b1 has three legal destinations from its start square.
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}, {1, 3}});
    EXPECT(id != kInvalidQuantumId);
    const QuantumPiece* qp = b.getQuantumPiece(id);
    EXPECT(qp->branches.size() == 3);
    for (auto& br : qp->branches) EXPECT(approxEq(br.probability, 1.0 / 3.0));
}

TEST(resplit_halves_only_the_split_branch) {
    Board b2;
    QuantumPieceId kid = b2.splitPiece({0, 1}, {{2, 0}, {2, 2}}); // knight, 50/50
    bool split2 = b2.splitBranch(kid, {2, 2}, {{4, 1}, {4, 3}}); // re-split the 50% branch into two 25% children
    EXPECT(split2);
    const QuantumPiece* qp = b2.getQuantumPiece(kid);
    EXPECT(qp->branches.size() == 3);
    double total = 0;
    int quarterCount = 0, halfCount = 0;
    for (auto& br : qp->branches) {
        total += br.probability;
        if (approxEq(br.probability, 0.25)) ++quarterCount;
        if (approxEq(br.probability, 0.5)) ++halfCount;
    }
    EXPECT(approxEq(total, 1.0));
    EXPECT(quarterCount == 2); // the two new children
    EXPECT(halfCount == 1);    // the untouched sibling, still 50%
}

TEST(move_branch_relocates_without_changing_probability_or_count) {
    Board b;
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}});
    bool ok = b.moveBranch(id, {2, 2}, {4, 3});
    EXPECT(ok);
    const QuantumPiece* qp = b.getQuantumPiece(id);
    EXPECT(qp->branches.size() == 2);
    bool foundMoved = false, foundOther = false;
    for (auto& br : qp->branches) {
        if (br.pos == Pos{4, 3}) { foundMoved = true; EXPECT(approxEq(br.probability, 0.5)); }
        if (br.pos == Pos{2, 0}) { foundOther = true; EXPECT(approxEq(br.probability, 0.5)); }
    }
    EXPECT(foundMoved && foundOther);
}

// --- Collapse: weighted distribution + board realization --------------------

TEST(collapse_always_lands_on_a_live_branch_and_is_roughly_balanced) {
    int landedAt5_0 = 0, landedAt5_2 = 0, landedElsewhere = 0;
    const int trials = 4000;
    for (int i = 0; i < trials; ++i) {
        Board b;
        QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}}); // 50/50
        Pos resolved = b.collapse(id);
        if (resolved == Pos{2, 0}) ++landedAt5_0;
        else if (resolved == Pos{2, 2}) ++landedAt5_2;
        else ++landedElsewhere;
    }
    EXPECT(landedElsewhere == 0);
    // 50/50 over 4000 trials: expect roughly even, allow generous slack to
    // keep this non-flaky (a real bias would be off by far more than this).
    EXPECT(landedAt5_0 > trials * 0.4 && landedAt5_0 < trials * 0.6);
    EXPECT(landedAt5_2 > trials * 0.4 && landedAt5_2 < trials * 0.6);
}

TEST(collapse_realizes_the_piece_and_clears_the_quantum_state) {
    Board b;
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}});
    Pos resolved = b.collapse(id);
    EXPECT(resolved.isValid());
    EXPECT(b.getQuantumPiece(id) == nullptr);
    EXPECT(!b.isEmpty(resolved));
    EXPECT(b.getPieceID(resolved) == WKnight);
    // The other branch square must now read empty — nothing was really there.
    Pos other = (resolved == Pos{2, 0}) ? Pos{2, 2} : Pos{2, 0};
    EXPECT(b.isEmpty(other));
}

// --- resolveAttack: capture-collapse (docs/QUANTUM_SPEC.md §2.3) ------------

TEST(resolve_attack_hit_destroys_without_placing) {
    Board b;
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}});
    auto outcome = b.resolveAttack(id, {2, 2}, Pos{2, 2}); // force the roll to land on the attacked square
    EXPECT(outcome.hit);
    EXPECT((outcome.resolved == Pos{2, 2}));
    EXPECT(b.getQuantumPiece(id) == nullptr);
    // Captured — nothing placed. The caller is responsible for the
    // attacker's own movePiece() call, which isn't exercised here.
    EXPECT(b.isEmpty({2, 2}));
}

TEST(resolve_attack_miss_places_the_piece_for_real_elsewhere) {
    Board b;
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}});
    auto outcome = b.resolveAttack(id, {2, 2}, Pos{2, 0}); // force the roll to the OTHER branch
    EXPECT(!outcome.hit);
    EXPECT((outcome.resolved == Pos{2, 0}));
    EXPECT(b.getQuantumPiece(id) == nullptr);
    EXPECT(!b.isEmpty({2, 0}));
    EXPECT(b.getPieceID({2, 0}) == WKnight);
    EXPECT(b.isEmpty({2, 2})); // the attacked square really was empty
}

// --- Legality is evaluated per-branch (docs/QUANTUM_SPEC.md §4.3) ----------

TEST(branch_move_illegal_if_it_would_expose_its_own_king) {
    // No pins exist in the standard starting position, so this exercises the
    // "no false positives" direction: every candidate getQuantumBranchMoves()
    // returns must also pass isLegalBranchMove().
    Board b;
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {2, 2}}); // knight b1
    std::vector<Pos> moves;
    b.getQuantumBranchMoves(id, {2, 0}, moves);
    EXPECT(!moves.empty());
    for (auto& m : moves) {
        EXPECT(b.isLegalBranchMove(id, {{2, 0}, m}));
    }
}

// --- quantumPieceThreatensSquare: every branch counts as a threat ----------
// (docs/QUANTUM_SPEC.md addendum — used to decide whether a king's "maybe
// check" needs to be resolved via Window::maybeResolveCheckAmbiguity)

TEST(quantum_piece_threatens_square_checks_every_branch) {
    Board b;
    // {5,3} is a synthetic branch square for this test (splitPiece doesn't
    // itself validate that a destination is reachable in one real knight
    // move — legality is a separate concern, checked via
    // getQuantumBranchMoves/isLegalBranchMove elsewhere in this file).
    QuantumPieceId id = b.splitPiece({0, 1}, {{2, 0}, {5, 3}});
    EXPECT(b.quantumPieceThreatensSquare(id, {7, 4})); // a knight on {5,3} attacks {7,4}
    EXPECT(!b.quantumPieceThreatensSquare(id, {7, 7})); // neither branch attacks h8
}

// --- Kings can never enter superposition ------------------------------------

TEST(king_cannot_be_split) {
    Board b;
    QuantumPieceId id = b.splitPiece({0, 4}, {{0, 5}, {0, 3}});
    EXPECT(id == kInvalidQuantumId);
}

int main() {
    for (auto& t : registry()) {
        std::printf("RUN  %s\n", t.name);
        int before = g_failures;
        t.fn();
        if (g_failures == before) std::printf("OK   %s\n", t.name);
    }
    std::printf("\n%d checks, %d failures (across %zu tests)\n",
                g_checks, g_failures, registry().size());
    return g_failures == 0 ? 0 : 1;
}
