#ifndef TYPES_H
#define TYPES_H

#include <vector>

enum SquareColor{
    White,
    Black,
    InvalidColor
};

enum PieceID{
    WKing,
    WQueen,
    WBishop,
    WKnight,
    WRook,
    WPawn,
    BKing,
    BQueen,
    BBishop,
    BKnight,
    BRook,
    BPawn,
    InvalidPiece
};

SquareColor getPieceColor(PieceID ID);

struct Pos{
    int row = -1;
    int column = -1;

    bool operator==(const Pos& rightSide) const {
        return row == rightSide.row && column == rightSide.column;
    }

    bool operator!=(const Pos& rightSide) const {
        return !(*this == rightSide);
    }

    // A position is valid if it falls inside the 8x8 board.
    bool isValid() const {
        return row >= 0 && row < 8 && column >= 0 && column < 8;
    }
};

struct Move{
    Pos start;
    Pos end;

    bool operator==(const Move& rightSide) const {
        return start == rightSide.start && end == rightSide.end;
    }
};

struct MovePair{
    Move m1;
    Move m2;
};

// Identifies one quantum piece for the lifetime of its superposition. Assigned
// when a classical piece first splits; never reused. See docs/QUANTUM_SPEC.md.
using QuantumPieceId = int;
constexpr QuantumPieceId kInvalidQuantumId = -1;

// One possible location of a quantum piece. `probability` is this branch's
// share of the piece's total (all live siblings under one QuantumPiece sum to
// 1.0). `cameFrom` records where this branch's ghost was before its last
// move/split, purely for animation — it has no rules meaning.
struct Branch {
    Pos pos;
    double probability = 0.0;
    Pos cameFrom;
};

// A piece currently in superposition. Pure data — no ownership of the actual
// Piece object (Board owns that separately, see board.h) — so this struct can
// be freely copied for rendering/UI/network code without dragging in piece.h.
struct QuantumPiece {
    QuantumPieceId id = kInvalidQuantumId;
    PieceID pieceType = InvalidPiece;
    SquareColor color = InvalidColor;
    // Square vacated on the very first split. Never itself a legal destination
    // again while this QuantumPiece is alive; kept only so the very first
    // split's ghost-fade-in animation has a source square.
    Pos homeSquare;
    std::vector<Branch> branches; // size >= 2 while active
};

enum States {
    selectPiece,
    selectDest1,
    selectDest2,
    quantumConfirm,
    gameEnded
};

#endif
