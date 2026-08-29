/*
    Board.h

    Board class for QuantumChess Project

    ZipCode
*/

#ifndef BOARD_H
#define BOARD_H

#include "piece.h"
#include <map>
#include <memory>
#include <optional>
#include <vector>
#include <functional>
#include <random>

class Board{
private:
    std::unique_ptr<Piece> pieces[8][8];

    Pos enPassantTarget = {-1, -1};

    // Quantum pieces currently in superposition. `quantumPieces` is the
    // POD/rendering-facing state (see types.h); `quantumPhysical` owns the
    // actual Piece object backing each one (kept out of `pieces[][]` so a
    // classical move can never accidentally overwrite/destroy it — see
    // docs/QUANTUM_SPEC.md §3, "home slot" gap).
    std::vector<QuantumPiece> quantumPieces;
    std::map<QuantumPieceId, std::unique_ptr<Piece>> quantumPhysical;
    QuantumPieceId nextQuantumId = 1;

    // While set, isEmpty()/getPieceID() pretend this quantum piece's branches
    // don't exist. Used while evaluating one of its own branches' moves/
    // attacks, so a piece's own sibling ghosts don't block its own rays.
    QuantumPieceId suppressQuantumId = kInvalidQuantumId;

    // PRNG used for superposition collapse. Member (not static) so collapse
    // behaviour is deterministic given a seed — useful for tests.
    std::mt19937 rng;

    // returns a reference to the piece at the given position
    std::unique_ptr<Piece>& getPiece(Pos pos);

    // returns raw valid moves from the piece (without legality filtering)
    std::vector<Pos> getRawPieceMoves(Pos piecePos);

    QuantumPiece* findQuantumPieceMut(QuantumPieceId id);
    const QuantumPiece* findQuantumPieceConst(QuantumPieceId id) const;
    Piece* physicalFor(QuantumPieceId id);

    // Temporarily places the given quantum piece's physical object into
    // pieces[][] at `at` (borrowed out of quantumPhysical) and hides its own
    // branches from isEmpty/getPieceID (see suppressQuantumId), so its
    // moves/attacks/legality can be evaluated as if that branch were real.
    // Must be paired with a matching dematerializeBranch() call.
    void materializeBranch(QuantumPieceId id, Pos at);
    void dematerializeBranch(QuantumPieceId id, Pos at);

public:
    Board();

    void resetBoard();

    void getPiecesMoves(Pos piecePos, std::vector<Pos>& movesAvailable);

    // Legal destinations for one branch of a quantum piece, evaluated as if
    // that branch were the piece's sole, real position (see
    // docs/QUANTUM_SPEC.md §4.3).
    void getQuantumBranchMoves(QuantumPieceId id, Pos branchPos, std::vector<Pos>& movesAvailable);

    // Returns a list of classical pieces on the Board (never includes quantum
    // branches/homes — those are tracked separately, see getQuantumPieces()).
    std::vector<std::pair<Pos, PieceID>> getPieces();

    PieceID getPieceID(Pos square) const;

    // Execute a classical move. If the move is a pawn reaching the last rank,
    // it promotes to `promoteTo` (or to a Queen if InvalidPiece).
    void movePiece(Move move, PieceID promoteTo = InvalidPiece);

    // Checks if the square on board is empty (considering quantum branches as occupied)
    bool isEmpty(Pos pos) const;

    // Check if the given color's king is in check
    bool isInCheck(SquareColor color);

    // Check if the given square is attacked by any piece of byColor —
    // including every live branch of byColor's quantum pieces, since nobody
    // (including the owner) knows which branch is real; the king must treat
    // all of them as a threat.
    bool isSquareAttacked(Pos square, SquareColor byColor);

    // Check if making this move would leave the current player's king in check
    bool isLegalMove(Move move);

    // Same, but for one branch of a quantum piece: evaluated as if that
    // branch were the piece's real, sole position (see §4.3).
    bool isLegalBranchMove(QuantumPieceId id, Move move);

    // Find the king position for the given color
    Pos findKing(SquareColor color);

    // En passant target accessors
    Pos getEnPassantTarget() const;

    // Castling checks
    bool canCastleKingSide(Pos kingPos, SquareColor color);
    bool canCastleQueenSide(Pos kingPos, SquareColor color);

    // Check if the given color is in checkmate
    bool isCheckmate(SquareColor color);

    // Check if the given color is in stalemate
    bool isStalemate(SquareColor color);

    // --- Quantum piece lifecycle (docs/QUANTUM_SPEC.md §4.2) ---

    // Splits a classical piece at `originSquare` into a brand-new quantum
    // piece with one equal-probability branch per destination in `dests`
    // (dests.size() >= 2). Kings may not be split — see
    // docs/QUANTUM_SPEC.md addendum on king exclusion. Returns
    // kInvalidQuantumId on failure (no piece there, or it's a King).
    // `forceId`, when not kInvalidQuantumId, is used as the new piece's id
    // instead of generating one — used to keep both sides of a network game
    // agreeing on quantum piece ids for the same real piece.
    QuantumPieceId splitPiece(Pos originSquare, const std::vector<Pos>& dests,
                               QuantumPieceId forceId = kInvalidQuantumId);

    // Replaces the branch at `branchSquare` with one child branch per
    // destination in `newDests`, each carrying
    // (parent probability / newDests.size()). Sibling branches are
    // untouched. Returns false if `id`/`branchSquare` don't match a live
    // branch.
    bool splitBranch(QuantumPieceId id, Pos branchSquare, const std::vector<Pos>& newDests);

    // Moves one branch's square without changing branch count or
    // probabilities.
    bool moveBranch(QuantumPieceId id, Pos branchSquare, Pos dest);

    // Weighted random draw over the piece's live branches. Moves the real
    // piece to the winning square (classically, via movePiece), removes the
    // QuantumPiece, and returns the resolved square. This is the ONLY way a
    // quantum piece's true position is ever decided — there is deliberately
    // no player-facing way to choose the outcome.
    Pos collapse(QuantumPieceId id, PieceID promoteTo = InvalidPiece);

    // Same effect as collapse(), but the winning square is given rather than
    // rolled — used ONLY to apply a peer's already-rolled result on the other
    // side of a network game, so both boards agree on the outcome without
    // either side re-rolling it. Never call this for a local player action.
    Pos collapseForced(QuantumPieceId id, Pos winner, PieceID promoteTo = InvalidPiece);

    // Resolves an opponent's capture attempt against `id`'s branch at
    // `attackTarget`. If the (possibly peer-supplied) roll lands on
    // attackTarget, the quantum piece is captured there — destroyed, with
    // nothing placed on the board (the caller places its own attacking piece
    // there). Otherwise the quantum piece survives for real at the winning
    // square (placed on the board normally), and the attacker's move should
    // be treated as a miss. Pass `forcedWinner` to apply an already-rolled
    // peer result instead of rolling locally (see docs/QUANTUM_SPEC.md §9).
    struct CollapseOutcome { bool hit; Pos resolved; };
    CollapseOutcome resolveAttack(QuantumPieceId id, Pos attackTarget,
                                    std::optional<Pos> forcedWinner = std::nullopt);

    // True if any live branch of quantum piece `id` attacks `square` — used
    // to find which quantum pieces are an ambiguous threat to a king (a
    // "maybe check" that must be resolved via a forced collapse before the
    // game can say whether it's really check — see docs/QUANTUM_SPEC.md
    // addendum and Window::maybeResolveCheckAmbiguity).
    bool quantumPieceThreatensSquare(QuantumPieceId id, Pos square);

    // Destroys `id`'s quantum piece without placing it anywhere on the board
    // — used only on the receiving side of a network game when a peer's
    // message reports that this piece was captured by their move (their own
    // MOVE message physically places their piece via the normal movePiece()
    // path; nothing else should be placed here). Never call this for a local
    // player action — see resolveAttack() instead.
    void destroyQuantumPiece(QuantumPieceId id);

    // -1 (kInvalidQuantumId) if `square` isn't a live branch of any quantum piece.
    QuantumPieceId quantumPieceIdAt(Pos square) const;

    const QuantumPiece* getQuantumPiece(QuantumPieceId id) const;
    const std::vector<QuantumPiece>& getQuantumPieces() const;
};

#endif
