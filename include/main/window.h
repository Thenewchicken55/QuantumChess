#ifndef WINDOW_H
#define WINDOW_H

#include "board.h"
#include "audio.h"
#include "network.h"
#include "raylib.h"
#include <vector>
#include <random>
#include <string>
#include <queue>

enum Screen {
    SCREEN_TITLE,
    SCREEN_SETUP,
    SCREEN_PLAYING
};

enum GameMode {
    MODE_LOCAL,
    MODE_HOTSEAT,
    MODE_NETWORK_HOST,
    MODE_NETWORK_CLIENT
};

struct MoveRecord {
    std::string san;        // algebraic notation, e.g. "Nf3" or "exd5"
    SquareColor color;      // who played it
};

class Window{
private:
    int screenWidth = 900;
    int screenHeight = 700;

    std::vector<Texture2D> sprites;
    const float spriteWidth = 300;
    const float spriteHeight = 300;

    Vector2 boardStart;
    Vector2 boardEnd;
    float boardWidth;

    Screen currentScreen = SCREEN_TITLE;
    GameMode gameMode = MODE_LOCAL;

    Board game;
    States gameState = States::selectPiece;
    MovePair moves;
    SquareColor currentPlayer = White;
    bool quantumMode = true;

    // If the current selection (moves.m1.start) is a branch of a quantum
    // piece rather than a classical piece, this names which one.
    // kInvalidQuantumId means "classical piece selected."
    QuantumPieceId selectedQuantumId = kInvalidQuantumId;

    std::vector<Pos> validMovePositions;

    bool gameOver = false;
    std::string gameOverMessage;

    Move lastMove = {{-1,-1}, {-1,-1}};

    std::string playerNameWhite = "White";
    std::string playerNameBlack = "Black";
    int nameInputActive = -1;
    int ipInputActive = -1;
    bool passClickRequired = false;

    NetworkManager net;
    bool waitingForOpponent = false;
    std::string networkStatus;
    std::string ipInput;
    // This machine's LAN-facing address, shown to the host so they have
    // something to actually tell a friend to connect to. Populated right
    // after NetworkManager::startHost() succeeds.
    std::string hostLocalIP;

    AudioManager audio;
    std::mt19937 rng;

    // --- new tunable / debug state ---
    bool shouldClose = false;
    bool boardFlipped = false;     // render board from Black's perspective
    bool showDebug = false;        // F1 overlay
    bool audioEnabled = true;      // M toggles

    // Pending pawn-promotion dialog. `promotionIsQuantumBranch` distinguishes
    // "a classical move reached the last rank" from "a quantum branch move
    // that reached the last rank is about to collapse" — the latter resolves
    // the piece's true position via performPromotion() instead of executing
    // a plain movePiece().
    bool promotionPending = false;
    SquareColor promotionColor = White;
    Pos promotionSquare = {-1, -1};
    Move promotionMove = {{-1,-1}, {-1,-1}};
    bool promotionIsQuantumBranch = false;
    QuantumPieceId promotionQuantumId = kInvalidQuantumId;
    // Square the branch already relocated to (via moveBranch()) before the
    // dialog opened; performPromotion() re-checks capture/collapse against
    // this once the player picks a piece.
    Pos promotionBranchDest = {-1, -1};

    // drag-and-drop state
    bool dragging = false;
    Pos dragStart = {-1, -1};
    Vector2 dragMousePos = {0, 0};

    // move history & captured pieces
    std::vector<MoveRecord> moveHistory;
    std::vector<PieceID> capturedByWhite;
    std::vector<PieceID> capturedByBlack;

    // --- check-ambiguity resolution ("is the king really in check?") ---
    // See Window::maybeResolveCheckAmbiguity. `checkAmbiguityResolvedThisTurn`
    // is reset false whenever the turn changes and is only true once it's
    // safe to trust/display game.isInCheck()/isCheckmate() for currentPlayer
    // — i.e. no live enemy quantum branch is an unresolved threat to their
    // king. While `resolvingCheck` is true, input is frozen and a dice-roll
    // overlay plays instead.
    bool checkAmbiguityResolvedThisTurn = false;
    bool resolvingCheck = false;
    float checkResolveTimer = 0.0f;
    std::vector<QuantumPieceId> pendingCheckResolutions;

    void loadSprites();
    void drawBoard();
    void render();
    void renderTitleScreen();
    void renderSetupScreen();
    void renderGame();
    void pollEvents();
    void handleTitleClick();
    void handleSetupClick();
    void handleSetupKeyInput();
    // Attempts to connect using whatever the player typed into the IP field,
    // accepting either "host" (default port 5555) or "host:port" — people
    // commonly copy/paste both together. Updates networkStatus on failure.
    bool tryConnectFromInput();
    void handleLeftMouseDown();
    void processNetworkMessages();
    void resizedWindow();
    void endTurn();
    Vector2 getSquarePosition(Pos square);
    Pos getSquarePositionFlipped(Pos square);
    void drawPiece(int pieceKey, Vector2 pos, float alpha = 1.0f);
    void highlightSquare(Pos pos, Color color = {0, 121, 241, 255});
    void highlightMovesSelected();
    void highlightCheckedKing();
    void drawSuperpositionGhosts();
    void drawCoordinateLabels();
    void drawMoveHistoryPanel();
    void drawCapturedPiecesPanel();
    void drawDebugOverlay();
    void drawPromotionDialog();
    void drawCommitDialog();
    void startGame();
    void restartGame();
    void checkGameEnd();
    bool isNetworkGame() const;
    void sendNetworkMove(Move m, NetMsgType t, int promoteTo = -1);
    bool isPromotionMove(const Move& m) const;
    void executeNormalMove(Move m);

    // --- quantum-specific move handling ---

    // Selects `sp` if it's a piece (classical or quantum branch) belonging to
    // `currentPlayer`; populates validMovePositions/moves/selectedQuantumId
    // and advances to selectDest1. Returns false (and plays the invalid-move
    // sound) if `sp` isn't a selectable piece of the current player's.
    bool trySelect(Pos sp);

    // A classical move whose destination is a live branch of an opponent's
    // quantum piece: this is one of the two "deterministic event" triggers
    // from docs/QUANTUM_SPEC.md §2.3 — captures always force a full collapse
    // before the capture can be said to have happened or not.
    void attemptCaptureOnEnemyBranch(Move attackerMove, QuantumPieceId enemyQid);

    // Moves one branch of `qid` from `branchPos` to `dest` without splitting
    // it further. If this lands on an enemy piece, the last rank, or would
    // give check, that's a deterministic event and the whole quantum piece
    // collapses immediately (§2.3) before the action is known to have
    // happened. `promoteTo` is only used if the branch's own collapse lands
    // it on a promotion square (set by the promotion dialog).
    void executeBranchMove(QuantumPieceId qid, Pos branchPos, Pos dest, PieceID promoteTo = InvalidPiece);

    // Splits `moves.m1.start` (classical piece or existing branch, per
    // selectedQuantumId) into branches at moves.m1.end/moves.m2.end.
    void commitSplit();

    void sendNetworkSplit(QuantumPieceId qid, Pos origin, const std::vector<Pos>& dests);
    void sendNetworkResplit(QuantumPieceId qid, Pos branchPos, const std::vector<Pos>& dests);
    void sendNetworkBranchMove(QuantumPieceId qid, Pos branchPos, Pos dest);
    void sendNetworkCollapse(QuantumPieceId qid, Pos resolved, PieceID promoteTo, bool wasMissAttempt = false);
    void sendNetworkCheckResolve(QuantumPieceId qid, Pos resolved, PieceID promoteTo);

    // --- check-ambiguity resolution ---

    // Every live enemy quantum piece with a branch that attacks `kingColor`'s
    // king — an unresolved "maybe check" that must collapse before anyone
    // can trust isInCheck()/isCheckmate() for that color.
    std::vector<QuantumPieceId> findAmbiguousThreats(SquareColor kingColor);

    // Called once per frame while it's genuinely this client's turn to act
    // (never while waiting on a network peer) and the ambiguity for this
    // turn hasn't been checked yet. If no enemy quantum piece threatens
    // currentPlayer's king, resolves instantly. Otherwise freezes input and
    // starts the dice-roll overlay; finishCheckResolution() concludes it.
    void maybeResolveCheckAmbiguity();
    void finishCheckResolution();
    void drawCheckResolutionOverlay();

    // Network-receiving-side counterpart: safe to trust/display game-end
    // only once no ambiguous threat remains against currentPlayer's king —
    // any that do exist resolve via an incoming CheckResolve message from
    // whichever peer is authoritative for that roll (see network.h).
    void finalizeIfNoAmbiguity();

    Vector2 getMouse();
    Pos squareToView(Pos s) const;     // applies flip
    Pos viewToSquare(Pos s) const;     // inverse of squareToView
    std::string moveToSAN(const Move& m, PieceID movedType, bool capture, bool check, bool mate);
    void recordMove(const Move& m, PieceID movedType, bool capture);
    void performPromotion(PieceID chosen);

public:
    Window();
    ~Window();
    void run();
    Pos getSquare(Vector2 cursorPosition);
    void updateBoard();
};

#endif
