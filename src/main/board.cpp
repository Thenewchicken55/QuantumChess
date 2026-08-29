/*
    Board.cpp

    Board class for QuantumChess Project

    ZipCode
*/

#include "types.h"
#include "board.h"
#include "pawn.h"
#include "bishop.h"
#include "rook.h"
#include "knight.h"
#include "queen.h"
#include "king.h"
#include <algorithm>
#include <optional>
#include <functional>
#include <stdexcept>
#include <cstdlib>
#include <random>
#include <chrono>

Board::Board(){
    std::random_device rd;
    rng.seed(rd());
    resetBoard();
}

// Returns a list of classical pieces on the Board. Quantum pieces are never
// stored in pieces[][] (see board.h), so this list never needs to skip
// anything superposition-related — see getQuantumPieces() for those.
std::vector<std::pair<Pos, PieceID>> Board::getPieces() {
    std::vector<std::pair<Pos, PieceID>> pieceList;
    for (int i = 0; i < 8; ++i){
        for (int j = 0; j < 8; ++j){
            if (pieces[i][j] != nullptr){
                pieceList.push_back(std::make_pair<Pos, PieceID>(pieces[i][j].get()->getPosition(), pieces[i][j].get()->getType()));
            }
        }
    }
    return pieceList;
}

std::unique_ptr<Piece>& Board::getPiece(Pos pos) {
    if (pos.row < 0 || pos.row >= 8 || pos.column < 0 || pos.column >= 8) {
        throw std::out_of_range("Position out of bounds");
    }
    return pieces[pos.row][pos.column];
}

void Board::resetBoard(){
    enPassantTarget = {-1, -1};
    quantumPieces.clear();
    quantumPhysical.clear();
    nextQuantumId = 1;
    suppressQuantumId = kInvalidQuantumId;
    for (int i = 0; i < 8; ++i){
        for (int j = 0; j < 8; ++j){
            SquareColor color = (i == 7 || i == 6) ? Black : White;
            if (i == 1 || i==6){
                pieces[i][j] = std::make_unique<Pawn>(color, Pos{i, j}, this);
            }
            else if (i == 0 || i == 7){
                if (j == 0 || j == 7)
                    pieces[i][j] = std::make_unique<Rook>(color, Pos{i, j}, this);
                else if (j == 1 || j == 6)
                    pieces[i][j] = std::make_unique<Knight>(color, Pos{i, j}, this);
                else if (j == 2 || j == 5)
                    pieces[i][j] = std::make_unique<Bishop>(color, Pos{i, j}, this);
                else if (j == 4)
                    pieces[i][j] = std::make_unique<King>(color, Pos{i, j}, this);
                else if (j == 3)
                    pieces[i][j] = std::make_unique<Queen>(color, Pos{i, j}, this);
            }
            else {
                pieces[i][j] = nullptr;
            }
        }
    }
}

void Board::movePiece(Move move, PieceID promoteTo) {
    if(move.start.row < 0 || move.start.row >= 8 || move.start.column < 0 || move.start.column >= 8 ||
        move.end.row < 0 || move.end.row >= 8 || move.end.column < 0 || move.end.column >= 8) {
        return;
    }
    if (pieces[move.start.row][move.start.column] == nullptr) {
        return;
    }

    PieceID movingType = pieces[move.start.row][move.start.column]->getType();
    SquareColor movingColor = getPieceColor(movingType);
    int directionMultiplier = (movingColor == White) ? 1 : -1;

    bool isEnPassantCapture = false;
    bool isDoublePawnPush = false;

    // Check for en passant capture
    if ((movingType == WPawn || movingType == BPawn) &&
        move.end.row == enPassantTarget.row && move.end.column == enPassantTarget.column &&
        move.end.column != move.start.column) {
        isEnPassantCapture = true;
    }

    // Check for double pawn push
    if ((movingType == WPawn || movingType == BPawn) &&
        abs(move.end.row - move.start.row) == 2) {
        isDoublePawnPush = true;
    }

    // Clear en passant target before the move
    enPassantTarget = {-1, -1};

    // Handle en passant: remove the captured pawn
    if (isEnPassantCapture) {
        Pos capturedPawnPos = {move.start.row, move.end.column};
        pieces[capturedPawnPos.row][capturedPawnPos.column].reset();
    }

    // Perform the move
    pieces[move.end.row][move.end.column] = std::move(pieces[move.start.row][move.start.column]);
    pieces[move.end.row][move.end.column]->setPosition(move.end);
    pieces[move.start.row][move.start.column] = nullptr;

    // Handle castling: move the rook
    if (movingType == WKing || movingType == BKing) {
        if (abs(move.end.column - move.start.column) == 2) {
            int row = move.start.row;
            if (move.end.column == 6) {
                // King-side: rook from col 7 to col 5
                pieces[row][5] = std::move(pieces[row][7]);
                pieces[row][5]->setPosition({row, 5});
            } else if (move.end.column == 2) {
                // Queen-side: rook from col 0 to col 3
                pieces[row][3] = std::move(pieces[row][0]);
                pieces[row][3]->setPosition({row, 3});
            }
        }
    }

    // Handle pawn promotion
    if ((movingType == WPawn || movingType == BPawn) &&
        (move.end.row == 0 || move.end.row == 7)) {
        PieceID pt = promoteTo;
        if (pt == InvalidPiece) pt = (movingColor == White) ? WQueen : BQueen;
        SquareColor pc = getPieceColor(pt);
        switch (pt) {
            case WQueen:  case BQueen:  pieces[move.end.row][move.end.column] = std::make_unique<Queen>(pc,  move.end, this); break;
            case WRook:   case BRook:   pieces[move.end.row][move.end.column] = std::make_unique<Rook>(pc,   move.end, this); break;
            case WBishop: case BBishop: pieces[move.end.row][move.end.column] = std::make_unique<Bishop>(pc, move.end, this); break;
            case WKnight: case BKnight: pieces[move.end.row][move.end.column] = std::make_unique<Knight>(pc, move.end, this); break;
            default: pieces[move.end.row][move.end.column] = std::make_unique<Queen>(movingColor, move.end, this); break;
        }
    }

    // Set en passant target for double pawn push
    if (isDoublePawnPush) {
        enPassantTarget = {move.start.row + directionMultiplier, move.start.column};
    }
}

PieceID Board::getPieceID(Pos square) const {
    if (!square.isValid()) return InvalidPiece;
    if (pieces[square.row][square.column] != nullptr)
        return pieces[square.row][square.column]->getType();
    for (const auto& qp : quantumPieces) {
        if (qp.id == suppressQuantumId) continue;
        for (const auto& b : qp.branches)
            if (b.pos == square) return qp.pieceType;
    }
    return InvalidPiece;
}

bool Board::isEmpty(Pos pos) const {
    if (!pos.isValid()) return false;
    if (pieces[pos.row][pos.column] != nullptr) return false;
    for (const auto& qp : quantumPieces) {
        if (qp.id == suppressQuantumId) continue;
        for (const auto& b : qp.branches)
            if (b.pos == pos) return false;
    }
    return true;
}

std::vector<Pos> Board::getRawPieceMoves(Pos piecePos) {
    if (!piecePos.isValid()) return {};
    if (pieces[piecePos.row][piecePos.column] == nullptr) return {};
    return pieces[piecePos.row][piecePos.column]->getValidMoves();
}

void Board::getPiecesMoves(Pos piecePos, std::vector<Pos>& movesAvailable){
    movesAvailable.clear();
    if (!piecePos.isValid()) return;
    if (pieces[piecePos.row][piecePos.column] == nullptr) return;
    std::vector<Pos> rawMoves = getRawPieceMoves(piecePos);
    SquareColor pieceColor = pieces[piecePos.row][piecePos.column]->getColor();
    PieceID pieceType = pieces[piecePos.row][piecePos.column]->getType();

    // Add castling moves for the king (not part of raw attack moves)
    if (pieceType == WKing || pieceType == BKing) {
        if (canCastleKingSide(piecePos, pieceColor))
            rawMoves.push_back({piecePos.row, piecePos.column + 2});
        if (canCastleQueenSide(piecePos, pieceColor))
            rawMoves.push_back({piecePos.row, piecePos.column - 2});
    }

    for (auto& endPos : rawMoves) {
        Move trialMove = {piecePos, endPos};
        if (isLegalMove(trialMove)) {
            movesAvailable.push_back(endPos);
        }
    }
}

void Board::getQuantumBranchMoves(QuantumPieceId id, Pos branchPos, std::vector<Pos>& movesAvailable) {
    movesAvailable.clear();
    if (!branchPos.isValid()) return;
    if (quantumPhysical.find(id) == quantumPhysical.end()) return;

    materializeBranch(id, branchPos);
    std::vector<Pos> rawMoves = getRawPieceMoves(branchPos);
    for (auto& endPos : rawMoves) {
        // A branch may not target another quantum piece's branch square —
        // resolving "my ghost captures your ghost" needs both pieces to
        // collapse in a mutually consistent order, which isn't implemented
        // (see docs/QUANTUM_SPEC.md). Classical captures/promotions/checks
        // from a branch are unaffected.
        if (quantumPieceIdAt(endPos) != kInvalidQuantumId) continue;
        Move trial{branchPos, endPos};
        if (isLegalMove(trial)) movesAvailable.push_back(endPos);
    }
    dematerializeBranch(id, branchPos);
}

bool Board::isLegalMove(Move move) {
    SquareColor movingColor = pieces[move.start.row][move.start.column]->getColor();
    PieceID movingType = pieces[move.start.row][move.start.column]->getType();
    int row = move.start.row;

    // Detect castling
    bool isCastling = false;
    int rookStartCol = -1, rookEndCol = -1;
    if ((movingType == WKing || movingType == BKing) && abs(move.end.column - move.start.column) == 2) {
        isCastling = true;
        if (move.end.column == 6) {
            rookStartCol = 7; rookEndCol = 5;
        } else if (move.end.column == 2) {
            rookStartCol = 0; rookEndCol = 3;
        }
    }

    // Detect en passant
    bool isEnPassant = false;
    Pos epCapturedPos = {-1, -1};
    if ((movingType == WPawn || movingType == BPawn) &&
        move.end.row == enPassantTarget.row && move.end.column == enPassantTarget.column) {
        isEnPassant = true;
        epCapturedPos = {move.start.row, move.end.column};
    }

    // Move piece. This is a hypothetical simulation only — use seekTo (not
    // setPosition) so hasMoved isn't mutated by merely checking legality.
    // (setPosition here was a real bug: it permanently disabled castling the
    // first time a piece's candidate moves were ever enumerated, since every
    // candidate goes through this simulate-and-undo path.)
    auto captured = std::move(pieces[move.end.row][move.end.column]);
    pieces[move.end.row][move.end.column] = std::move(pieces[move.start.row][move.start.column]);
    pieces[move.end.row][move.end.column]->seekTo(move.end);
    pieces[move.start.row][move.start.column] = nullptr;

    // Remove en passant captured pawn in simulation
    std::unique_ptr<Piece> savedEnPassantCapture;
    if (isEnPassant) {
        savedEnPassantCapture = std::move(pieces[epCapturedPos.row][epCapturedPos.column]);
    }

    // Move rook during castling simulation
    std::unique_ptr<Piece> capturedRookSquare;
    if (isCastling) {
        capturedRookSquare = std::move(pieces[row][rookEndCol]);
        pieces[row][rookEndCol] = std::move(pieces[row][rookStartCol]);
        pieces[row][rookEndCol]->seekTo({row, rookEndCol});
    }

    bool inCheck = isInCheck(movingColor);

    // Undo rook
    if (isCastling) {
        pieces[row][rookStartCol] = std::move(pieces[row][rookEndCol]);
        pieces[row][rookStartCol]->seekTo({row, rookStartCol});
        pieces[row][rookEndCol] = std::move(capturedRookSquare);
    }

    // Restore en passant captured pawn
    if (isEnPassant) {
        pieces[epCapturedPos.row][epCapturedPos.column] = std::move(savedEnPassantCapture);
    }

    // Undo piece move
    pieces[move.start.row][move.start.column] = std::move(pieces[move.end.row][move.end.column]);
    pieces[move.start.row][move.start.column]->seekTo(move.start);
    pieces[move.end.row][move.end.column] = std::move(captured);

    return !inCheck;
}

bool Board::isLegalBranchMove(QuantumPieceId id, Move move) {
    if (quantumPhysical.find(id) == quantumPhysical.end()) return false;
    materializeBranch(id, move.start);
    bool legal = isLegalMove(move);
    dematerializeBranch(id, move.start);
    return legal;
}

Pos Board::findKing(SquareColor color) {
    PieceID kingID = (color == White) ? WKing : BKing;
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            if (pieces[i][j] != nullptr && pieces[i][j]->getType() == kingID) {
                return {i, j};
            }
        }
    }
    return {-1, -1};
}

bool Board::isSquareAttacked(Pos square, SquareColor byColor) {
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            if (pieces[i][j] == nullptr) continue;
            if (getPieceColor(pieces[i][j]->getType()) != byColor) continue;

            // Use getAttackSquares() so pawns only "attack" diagonally — this
            // matters for castling-through-check and king-into-check detection
            // when the transit square is empty.
            std::vector<Pos> attacks = pieces[i][j]->getAttackSquares();
            for (auto& atk : attacks) {
                if (atk.row == square.row && atk.column == square.column) {
                    return true;
                }
            }
        }
    }

    // Every live branch of an enemy quantum piece counts as a threat — nobody
    // (including its owner) knows which one is real, so the king must treat
    // all of them as if they could be. See docs/QUANTUM_SPEC.md §4.3.
    for (auto& qp : quantumPieces) {
        if (qp.color != byColor) continue;
        Piece* phys = physicalFor(qp.id);
        if (!phys) continue;
        QuantumPieceId saved = suppressQuantumId;
        suppressQuantumId = qp.id;
        for (auto& b : qp.branches) {
            phys->seekTo(b.pos);
            std::vector<Pos> attacks = phys->getAttackSquares();
            for (auto& atk : attacks) {
                if (atk.row == square.row && atk.column == square.column) {
                    suppressQuantumId = saved;
                    return true;
                }
            }
        }
        suppressQuantumId = saved;
    }
    return false;
}

bool Board::isInCheck(SquareColor color) {
    Pos kingPos = findKing(color);
    if (kingPos.row == -1) return false;
    SquareColor enemyColor = (color == White) ? Black : White;
    return isSquareAttacked(kingPos, enemyColor);
}

Pos Board::getEnPassantTarget() const {
    return enPassantTarget;
}

bool Board::canCastleKingSide(Pos kingPos, SquareColor color) {
    int row = kingPos.row;
    PieceID kingID  = (color == White) ? WKing  : BKing;
    PieceID rookID  = (color == White) ? WRook  : BRook;

    // King must be in starting position
    if (kingPos.column != 4) return false;

    // King must be present, unmoved, and actually be a king of the right color
    if (pieces[row][4] == nullptr || pieces[row][4]->getHasMoved()) return false;
    if (pieces[row][4]->getType() != kingID) return false;

    // Rook must be present, unmoved, and actually be a rook of the right color
    // (a rook that's currently quantum has no physical presence at [row][7],
    // so this naturally (and correctly) reports castling unavailable).
    if (pieces[row][7] == nullptr || pieces[row][7]->getHasMoved()) return false;
    if (pieces[row][7]->getType() != rookID) return false;

    // Squares between must be empty
    if (!isEmpty({row, 5}) || !isEmpty({row, 6})) return false;

    // King must not be in check
    if (isInCheck(color)) return false;

    // King must not pass through check (squares f1, g1 for white)
    if (isSquareAttacked({row, 5}, (color == White) ? Black : White)) return false;
    if (isSquareAttacked({row, 6}, (color == White) ? Black : White)) return false;

    return true;
}

bool Board::isCheckmate(SquareColor color) {
    if (!isInCheck(color)) return false;
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            if (pieces[i][j] == nullptr) continue;
            if (getPieceColor(pieces[i][j]->getType()) != color) continue;
            std::vector<Pos> moves;
            getPiecesMoves({i, j}, moves);
            if (!moves.empty()) return false;
        }
    }
    for (auto& qp : quantumPieces) {
        if (qp.color != color) continue;
        for (auto& b : qp.branches) {
            std::vector<Pos> moves;
            getQuantumBranchMoves(qp.id, b.pos, moves);
            if (!moves.empty()) return false;
        }
    }
    return true;
}

bool Board::isStalemate(SquareColor color) {
    if (isInCheck(color)) return false;
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            if (pieces[i][j] == nullptr) continue;
            if (getPieceColor(pieces[i][j]->getType()) != color) continue;
            std::vector<Pos> moves;
            getPiecesMoves({i, j}, moves);
            if (!moves.empty()) return false;
        }
    }
    for (auto& qp : quantumPieces) {
        if (qp.color != color) continue;
        for (auto& b : qp.branches) {
            std::vector<Pos> moves;
            getQuantumBranchMoves(qp.id, b.pos, moves);
            if (!moves.empty()) return false;
        }
    }
    return true;
}

bool Board::canCastleQueenSide(Pos kingPos, SquareColor color) {
    int row = kingPos.row;
    PieceID kingID  = (color == White) ? WKing  : BKing;
    PieceID rookID  = (color == White) ? WRook  : BRook;

    // King must be in starting position
    if (kingPos.column != 4) return false;

    // King must be present, unmoved, and actually be a king of the right color
    if (pieces[row][4] == nullptr || pieces[row][4]->getHasMoved()) return false;
    if (pieces[row][4]->getType() != kingID) return false;

    // Rook must be present, unmoved, and actually be a rook of the right color
    if (pieces[row][0] == nullptr || pieces[row][0]->getHasMoved()) return false;
    if (pieces[row][0]->getType() != rookID) return false;

    // Squares between must be empty (b1, c1, d1 for white)
    if (!isEmpty({row, 1}) || !isEmpty({row, 2}) || !isEmpty({row, 3})) return false;

    // King must not be in check
    if (isInCheck(color)) return false;

    // King must not pass through check (squares d1, c1 for white)
    if (isSquareAttacked({row, 3}, (color == White) ? Black : White)) return false;

    return true;
}

// --- Quantum piece lifecycle ------------------------------------------------

QuantumPiece* Board::findQuantumPieceMut(QuantumPieceId id) {
    for (auto& qp : quantumPieces) if (qp.id == id) return &qp;
    return nullptr;
}

const QuantumPiece* Board::findQuantumPieceConst(QuantumPieceId id) const {
    for (auto& qp : quantumPieces) if (qp.id == id) return &qp;
    return nullptr;
}

Piece* Board::physicalFor(QuantumPieceId id) {
    auto it = quantumPhysical.find(id);
    return it == quantumPhysical.end() ? nullptr : it->second.get();
}

void Board::materializeBranch(QuantumPieceId id, Pos at) {
    auto it = quantumPhysical.find(id);
    if (it == quantumPhysical.end()) return;
    it->second->seekTo(at);
    pieces[at.row][at.column] = std::move(it->second);
    quantumPhysical.erase(it);
    suppressQuantumId = id;
}

void Board::dematerializeBranch(QuantumPieceId id, Pos at) {
    quantumPhysical[id] = std::move(pieces[at.row][at.column]);
    pieces[at.row][at.column] = nullptr;
    suppressQuantumId = kInvalidQuantumId;
}

QuantumPieceId Board::splitPiece(Pos originSquare, const std::vector<Pos>& dests, QuantumPieceId forceId) {
    if (!originSquare.isValid() || dests.size() < 2) return kInvalidQuantumId;
    auto& slot = pieces[originSquare.row][originSquare.column];
    if (!slot) return kInvalidQuantumId;
    PieceID type = slot->getType();
    // Kings can never enter superposition: check/checkmate detection assumes
    // exactly one square per king (findKing()), which a quantum king would
    // break in a way that isn't fun to reason about. See docs/QUANTUM_SPEC.md.
    if (type == WKing || type == BKing) return kInvalidQuantumId;
    SquareColor color = slot->getColor();

    QuantumPieceId id;
    if (forceId != kInvalidQuantumId) {
        id = forceId;
        if (nextQuantumId <= id) nextQuantumId = id + 1;
    } else {
        id = nextQuantumId++;
    }
    QuantumPiece qp;
    qp.id = id;
    qp.pieceType = type;
    qp.color = color;
    qp.homeSquare = originSquare;
    double p = 1.0 / static_cast<double>(dests.size());
    for (auto& d : dests) qp.branches.push_back({d, p, originSquare});
    quantumPieces.push_back(qp);

    slot->setPosition(originSquare); // leaving the origin square is a real move
    quantumPhysical[id] = std::move(slot);
    slot = nullptr;
    return id;
}

bool Board::splitBranch(QuantumPieceId id, Pos branchSquare, const std::vector<Pos>& newDests) {
    if (newDests.size() < 2) return false;
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp) return false;
    auto it = std::find_if(qp->branches.begin(), qp->branches.end(),
                            [&](const Branch& b){ return b.pos == branchSquare; });
    if (it == qp->branches.end()) return false;

    double parentProb = it->probability;
    Pos parentPos = it->pos;
    qp->branches.erase(it);
    double childProb = parentProb / static_cast<double>(newDests.size());
    for (auto& d : newDests) qp->branches.push_back({d, childProb, parentPos});
    return true;
}

bool Board::moveBranch(QuantumPieceId id, Pos branchSquare, Pos dest) {
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp) return false;
    for (auto& b : qp->branches) {
        if (b.pos == branchSquare) {
            b.cameFrom = b.pos;
            b.pos = dest;
            return true;
        }
    }
    return false;
}

Pos Board::collapse(QuantumPieceId id, PieceID promoteTo) {
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp || qp->branches.empty()) return {-1, -1};

    std::vector<double> weights;
    weights.reserve(qp->branches.size());
    for (auto& b : qp->branches) weights.push_back(b.probability);
    std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
    size_t winnerIdx = dist(rng);
    Pos winner = qp->branches[winnerIdx].pos;
    return collapseForced(id, winner, promoteTo);
}

Pos Board::collapseForced(QuantumPieceId id, Pos winner, PieceID promoteTo) {
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp || qp->branches.empty()) return {-1, -1};
    PieceID type = qp->pieceType;

    auto physIt = quantumPhysical.find(id);
    if (physIt != quantumPhysical.end()) {
        auto& destSlot = pieces[winner.row][winner.column];
        destSlot.reset(); // whatever was captured at the winning square dies here
        auto physOwned = std::move(physIt->second);
        quantumPhysical.erase(physIt);
        physOwned->setPosition(winner);
        destSlot = std::move(physOwned);

        // Promotion, if this branch resolves onto the last rank.
        if ((type == WPawn || type == BPawn) && (winner.row == 0 || winner.row == 7)) {
            SquareColor pc = getPieceColor(type);
            PieceID pt = promoteTo;
            if (pt == InvalidPiece) pt = (pc == White) ? WQueen : BQueen;
            switch (pt) {
                case WQueen:  case BQueen:  destSlot = std::make_unique<Queen>(pc,  winner, this); break;
                case WRook:   case BRook:   destSlot = std::make_unique<Rook>(pc,   winner, this); break;
                case WBishop: case BBishop: destSlot = std::make_unique<Bishop>(pc, winner, this); break;
                case WKnight: case BKnight: destSlot = std::make_unique<Knight>(pc, winner, this); break;
                default: break;
            }
        }
    }

    QuantumPieceId removeId = id;
    quantumPieces.erase(std::remove_if(quantumPieces.begin(), quantumPieces.end(),
                         [removeId](const QuantumPiece& q){ return q.id == removeId; }),
                         quantumPieces.end());
    return winner;
}

Board::CollapseOutcome Board::resolveAttack(QuantumPieceId id, Pos attackTarget, std::optional<Pos> forcedWinner) {
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp || qp->branches.empty()) return {false, {-1, -1}};

    Pos winner;
    if (forcedWinner) {
        winner = *forcedWinner;
    } else {
        std::vector<double> weights;
        weights.reserve(qp->branches.size());
        for (auto& b : qp->branches) weights.push_back(b.probability);
        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        winner = qp->branches[dist(rng)].pos;
    }
    bool hit = (winner == attackTarget);
    PieceID type = qp->pieceType;

    auto physIt = quantumPhysical.find(id);
    if (hit) {
        // Captured — destroyed. The caller is responsible for placing the
        // attacking piece at attackTarget via its own movePiece() call.
        if (physIt != quantumPhysical.end()) quantumPhysical.erase(physIt);
    } else if (physIt != quantumPhysical.end()) {
        // Survived — it really was at `winner` all along; place it there for
        // real. `winner` can't already hold another piece (branch squares are
        // only ever populated via legality-checked destinations).
        auto& destSlot = pieces[winner.row][winner.column];
        auto physOwned = std::move(physIt->second);
        quantumPhysical.erase(physIt);
        physOwned->setPosition(winner);
        destSlot = std::move(physOwned);
        if ((type == WPawn || type == BPawn) && (winner.row == 0 || winner.row == 7)) {
            SquareColor pc = getPieceColor(type);
            destSlot = std::make_unique<Queen>(pc, winner, this);
        }
    }

    QuantumPieceId removeId = id;
    quantumPieces.erase(std::remove_if(quantumPieces.begin(), quantumPieces.end(),
                         [removeId](const QuantumPiece& q){ return q.id == removeId; }),
                         quantumPieces.end());
    return {hit, winner};
}

bool Board::quantumPieceThreatensSquare(QuantumPieceId id, Pos square) {
    QuantumPiece* qp = findQuantumPieceMut(id);
    if (!qp) return false;
    Piece* phys = physicalFor(id);
    if (!phys) return false;
    QuantumPieceId saved = suppressQuantumId;
    suppressQuantumId = id;
    bool threatens = false;
    for (auto& b : qp->branches) {
        phys->seekTo(b.pos);
        for (auto& atk : phys->getAttackSquares()) {
            if (atk == square) { threatens = true; break; }
        }
        if (threatens) break;
    }
    suppressQuantumId = saved;
    return threatens;
}

void Board::destroyQuantumPiece(QuantumPieceId id) {
    quantumPhysical.erase(id);
    quantumPieces.erase(std::remove_if(quantumPieces.begin(), quantumPieces.end(),
                         [id](const QuantumPiece& q){ return q.id == id; }),
                         quantumPieces.end());
}

QuantumPieceId Board::quantumPieceIdAt(Pos square) const {
    for (auto& qp : quantumPieces)
        for (auto& b : qp.branches)
            if (b.pos == square) return qp.id;
    return kInvalidQuantumId;
}

const QuantumPiece* Board::getQuantumPiece(QuantumPieceId id) const {
    return findQuantumPieceConst(id);
}

const std::vector<QuantumPiece>& Board::getQuantumPieces() const {
    return quantumPieces;
}
