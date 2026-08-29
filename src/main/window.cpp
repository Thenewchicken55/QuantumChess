#include "window.h"
#include "board.h"
#include "paths.h"
#include "raymath.h"
#include "raylib.h"
#include <iostream>
#include <random>
#include <algorithm>
#include <chrono>
#include <string>

static bool isInside(Vector2 pos, Rectangle r) {
    return pos.x >= r.x && pos.x <= r.x + r.width &&
           pos.y >= r.y && pos.y <= r.y + r.height;
}

// Shared button geometry helper. Draws a button with hover/press feedback and
// returns true when the user clicked it this frame. `mouse` is the cursor pos
// and `pressed` is true on the frame the left button was released.
static bool drawButton(const char* label, Rectangle r, Vector2 mouse, bool clicked) {
    bool hover = isInside(mouse, r);
    Color bg = hover ? GRAY : DARKGRAY;
    DrawRectangleRec(r, bg);
    DrawRectangleLines(r.x, r.y, r.width, r.height, BLACK);
    // Scaled to the button's own height (clamped) rather than a fixed 22, so
    // buttons stay legible instead of overflowing when a screen is small
    // enough that callers had to shrink the box itself.
    int fs = std::max(12, std::min(22, (int)(r.height * 0.42f)));
    DrawText(label, (int)(r.x + (r.width - MeasureText(label, fs)) / 2),
             (int)(r.y + (r.height - fs) / 2), fs, WHITE);
    return hover && clicked;
}

// --- Responsive layout ---
// The title/setup screens used to position everything from two independent
// anchors (the title at a fixed h/4, everything else at h/2 + a hardcoded
// offset) that were never checked against each other — they collided at the
// *default* window size, let alone a small one. Every position below is now
// derived from where the title actually ends, scaled by window size, so nothing
// is anchored to a number that was only ever eyeballed at one resolution.
static float uiScale(int w, int h) {
    float s = std::min(w / 900.0f, h / 700.0f);
    return std::max(0.55f, std::min(1.5f, s));
}
static int titleFontSize(int w, int h) { return (int)(56 * uiScale(w, h)); }
static int titleTopY(int w, int h) { return (int)(28 * uiScale(w, h)); }
// Where content below the title may safely start.
static int contentTopY(int w, int h) {
    return titleTopY(w, h) + titleFontSize(w, h) + (int)(30 * uiScale(w, h));
}

// Title-screen button layout so render and click handlers stay in sync.
static const char* kTitleButtons[] = {"Local Game", "Hot-Seat", "Host Game", "Join Game"};
static Rectangle titleButtonRect(int index, int w, int h) {
    float s = uiScale(w, h);
    int bw = (int)(240 * s), bh = (int)(50 * s);
    int rowGap = (int)(66 * s);
    int top = contentTopY(w, h) + (int)(20 * s);
    return {(float)(w/2 - bw/2), (float)(top + index * rowGap), (float)bw, (float)bh};
}

// --- Setup-screen layout ---
// Every clickable/editable region on the setup screen is a named rect
// function here, used identically by renderSetupScreen(), handleSetupClick(),
// and handleSetupKeyInput() — so the drawn layout and the click targets can
// never drift apart (that mismatch is what caused the label/input overlap
// bug in the network setup screen). Each rect is derived from the one before
// it (never from an independent h/2-based offset), so the chain can't drift
// apart from the title either.
static Rectangle setupNameFieldRect(int w, int h) {
    float s = uiScale(w, h);
    int fw = (int)(300 * s), fh = (int)(42 * s);
    int top = contentTopY(w, h) + (int)(26 * s); // room for the label drawn above it
    return {(float)(w/2 - fw/2), (float)top, (float)fw, (float)fh};
}
// Local/hot-seat mode's second name field (Black); reused as the layout slot
// for whatever the network modes need there (see below).
static Rectangle setupSecondFieldRect(int w, int h) {
    Rectangle f = setupNameFieldRect(w, h);
    float s = uiScale(w, h);
    return {f.x, f.y + f.height + (int)(56 * s), f.width, f.height};
}
// Host mode: read-only display of this machine's address, with a Copy
// button beside it — narrower than a normal field to leave room. Shares the
// second field's row (same y), just a different width/x so the pair stays
// centered as a group.
static Rectangle setupIPDisplayRect(int w, int h) {
    Rectangle row = setupSecondFieldRect(w, h);
    float s = uiScale(w, h);
    float bw = 240 * s, copyW = 80 * s, gap = 12 * s;
    return {(float)(w/2 - (bw + gap + copyW) / 2), row.y, bw, row.height};
}
static Rectangle setupCopyButtonRect(int w, int h) {
    Rectangle f = setupIPDisplayRect(w, h);
    float s = uiScale(w, h);
    return {f.x + f.width + 12 * s, f.y, 80 * s, f.height};
}
static Rectangle setupPrimaryButtonRect(int w, int h) {
    Rectangle row2 = setupSecondFieldRect(w, h);
    float s = uiScale(w, h);
    int bw = (int)(220 * s), bh = (int)(46 * s);
    int gap = (int)(90 * s); // room for host/client status text between them
    return {(float)(w/2 - bw/2), row2.y + row2.height + gap, (float)bw, (float)bh};
}
static Rectangle setupBackButtonRect(int w, int h) {
    float s = uiScale(w, h);
    int bw = (int)(220 * s), bh = (int)(50 * s);
    return {(float)(w/2 - bw/2), (float)(h - (int)(90 * s)), (float)bw, (float)bh};
}

// One hue per simultaneous quantum piece so unrelated quantum pieces' ghosts
// are visually distinguishable (docs/QUANTUM_SPEC.md §6). Cycled by id.
static Color quantumHue(QuantumPieceId id) {
    static const Color palette[] = {PURPLE, VIOLET, Color{0,180,180,255}, Color{200,120,0,255}};
    if (id < 0) return PURPLE;
    return palette[id % 4];
}

Window::Window()
    : rng(std::chrono::steady_clock::now().time_since_epoch().count()) {
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(screenWidth, screenHeight, "Quantum Chess");
    // Below this, the responsive layout's own scale clamp can't buy back
    // enough room to keep the board and panels from fighting each other.
    SetWindowMinSize(640, 480);
    SetExitKey(0); // handle ESC ourselves so it can navigate screens
    SetTargetFPS(60);
    int mon = GetCurrentMonitor();
    SetWindowPosition(GetMonitorWidth(mon)/2 - screenWidth/2,
                      GetMonitorHeight(mon)/2 - screenHeight/2);
    InitAudioDevice();
    audio.init();
    updateBoard();
    loadSprites();
}

Window::~Window(){
    net.disconnect();
    for (auto& cur : sprites)
        if (cur.id != 0) UnloadTexture(cur);
    CloseAudioDevice();
    CloseWindow();
}

bool Window::isNetworkGame() const {
    return gameMode == MODE_NETWORK_HOST || gameMode == MODE_NETWORK_CLIENT;
}

void Window::drawBoard() {
    float sq = boardWidth / 8;
    for (int c = 0; c < 8; ++c)
        for (int r = 0; r < 8; ++r)
            DrawRectangleV({boardStart.x + c*sq, boardStart.y + r*sq}, {sq, sq},
                ((r+c)%2==0) ? Color{181,136,99,255} : Color{240,217,181,255});
}

void Window::highlightCheckedKing() {
    if (game.isInCheck(White)) { Pos k = game.findKing(White); if (k.row!=-1) highlightSquare(k,RED); }
    if (game.isInCheck(Black)) { Pos k = game.findKing(Black); if (k.row!=-1) highlightSquare(k,RED); }
}

void Window::highlightMovesSelected() {
    if (gameState == selectDest1 || gameState == selectDest2 || (gameState == selectDest1 && dragging))
        for (auto& cur : validMovePositions) highlightSquare(cur, RED);
    switch (gameState) {
    case selectDest2: highlightSquare(moves.m1.end, PURPLE);
    case selectDest1: highlightSquare(moves.m1.start, PURPLE);
    default: break;
    }
}

void Window::renderTitleScreen() {
    int w=GetScreenWidth(), h=GetScreenHeight();
    Vector2 mouse = getMouse();
    int tfs = titleFontSize(w, h);
    DrawText("Quantum Chess", w/2-MeasureText("Quantum Chess",tfs)/2, titleTopY(w,h), tfs, DARKGRAY);

    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    for (int i=0;i<4;i++) {
        Rectangle r = titleButtonRect(i, w, h);
        drawButton(kTitleButtons[i], r, mouse, clicked);
        // Click handling lives in handleTitleClick(); drawButton() here is
        // only for hover/press visual feedback.
    }

    if (net.getRole()==NetworkRole::Host) {
        Rectangle r = titleButtonRect(2, w, h);
        DrawText("Hosting port 5555...", (int)r.x, (int)(r.y+r.height+20), 18, DARKGRAY);
        if (net.isConnected()) DrawText("Opponent connected!", (int)r.x, (int)(r.y+r.height+45), 20, GREEN);
    }

    DrawText("ESC to quit", w/2-MeasureText("ESC to quit",16)/2, h-20, 16, GRAY);
}

// Draws a labeled text-entry field: the label above the box (never beside
// it — that's what caused the overlap bug), the box itself, and either the
// typed value or a greyed-out placeholder when empty and unfocused.
static void drawSetupField(Rectangle r, const char* label, const std::string& value,
                            const char* placeholder, bool focused) {
    int labelFs = std::max(12, std::min(18, (int)(r.height * 0.32f)));
    int valueFs = std::max(13, std::min(20, (int)(r.height * 0.42f)));
    DrawText(label, (int)r.x, (int)(r.y - labelFs - 4), labelFs, DARKGRAY);
    DrawRectangleRec(r, focused ? LIGHTGRAY : WHITE);
    DrawRectangleLines((int)r.x, (int)r.y, (int)r.width, (int)r.height, DARKGRAY);
    if (value.empty() && !focused && placeholder) {
        DrawText(placeholder, (int)r.x + 8, (int)(r.y + r.height/2 - valueFs/2), valueFs, GRAY);
    } else {
        DrawText(value.c_str(), (int)r.x + 8, (int)(r.y + r.height/2 - valueFs/2), valueFs, BLACK);
    }
}

void Window::renderSetupScreen() {
    int w=GetScreenWidth(), h=GetScreenHeight();
    Vector2 mouse = getMouse();
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const char* title = (gameMode==MODE_NETWORK_HOST||gameMode==MODE_NETWORK_CLIENT)?"Network Setup":"Player Setup";
    int tfs = titleFontSize(w, h);
    DrawText(title, w/2-MeasureText(title,tfs)/2, titleTopY(w,h), tfs, DARKGRAY);

    if (gameMode==MODE_NETWORK_CLIENT) {
        drawSetupField(setupNameFieldRect(w,h), "Your name:", playerNameWhite, "Player", nameInputActive==0);
        drawSetupField(setupSecondFieldRect(w,h), "Host's address (ask them for it):",
                        ipInput, "e.g. 192.168.1.42:5555", ipInputActive==0);

        Rectangle jb = setupPrimaryButtonRect(w,h);
        drawButton(net.isConnected()?"Connecting...":"Connect", jb, mouse, clicked);
        if (!networkStatus.empty())
            DrawText(networkStatus.c_str(), w/2-MeasureText(networkStatus.c_str(),18)/2, (int)(jb.y+jb.height+16), 18, RED);
    } else if (gameMode==MODE_NETWORK_HOST) {
        drawSetupField(setupNameFieldRect(w,h), "Your name (White):", playerNameWhite, "Player", nameInputActive==0);

        DrawText("Share this address with your friend:", w/2 - MeasureText("Share this address with your friend:",18)/2,
                  (int)setupIPDisplayRect(w,h).y - 22, 18, DARKGRAY);
        std::string addr = hostLocalIP.empty() ? "(unknown — try your Wi-Fi settings)" : hostLocalIP + ":5555";
        Rectangle ipR = setupIPDisplayRect(w,h);
        DrawRectangleRec(ipR, Fade(PURPLE, 0.12f));
        DrawRectangleLines((int)ipR.x, (int)ipR.y, (int)ipR.width, (int)ipR.height, PURPLE);
        int fs = (int)ipR.height/2 + 6;
        DrawText(addr.c_str(), (int)(ipR.x + ipR.width/2 - MeasureText(addr.c_str(), fs)/2),
                  (int)(ipR.y + ipR.height/2 - fs/2), fs, DARKGRAY);
        // Click handling (copying to clipboard) lives in handleSetupClick();
        // this call is only for the button's hover/press visual feedback.
        drawButton("Copy", setupCopyButtonRect(w,h), mouse, clicked);

        std::string status = net.isConnected()
            ? "Player connected! Click Start or press Enter."
            : "Waiting for a player to join" + std::string((((int)GetTime())%3)+1, '.');
        Color statusColor = net.isConnected() ? GREEN : GRAY;
        Rectangle row2 = setupSecondFieldRect(w,h);
        DrawText(status.c_str(), w/2-MeasureText(status.c_str(),18)/2, (int)(row2.y+row2.height+16), 18, statusColor);

        Rectangle sb = setupPrimaryButtonRect(w,h);
        drawButton(net.isConnected()?"Start Game":"Waiting...", sb, mouse, net.isConnected()&&clicked);
        if (!networkStatus.empty())
            DrawText(networkStatus.c_str(), w/2-MeasureText(networkStatus.c_str(),18)/2, (int)(sb.y+sb.height+16), 18, RED);
    } else {
        drawSetupField(setupNameFieldRect(w,h), "White:", playerNameWhite, "White", nameInputActive==0);
        drawSetupField(setupSecondFieldRect(w,h), "Black:", playerNameBlack, "Black", nameInputActive==1);
        Rectangle sb = setupPrimaryButtonRect(w,h);
        drawButton("Start Game", sb, mouse, clicked);
        const char* hint = "Click a name field, then type";
        DrawText(hint, w/2-MeasureText(hint,16)/2, (int)(sb.y+sb.height+16), 16, GRAY);
    }
    drawButton("Back", setupBackButtonRect(w,h), mouse, clicked);
    DrawText("ESC=Back  ENTER=Start", w/2-MeasureText("ESC=Back  ENTER=Start",18)/2, h-25,18,GRAY);
}

void Window::renderGame() {
    BeginDrawing();
    ClearBackground(RAYWHITE);
    drawBoard();
    drawCoordinateLabels();
    if (lastMove.start.row!=-1) {
        highlightSquare(lastMove.start, Fade(YELLOW,0.3f));
        highlightSquare(lastMove.end, Fade(YELLOW,0.3f));
    }
    for (const auto& cur : game.getPieces()) {
        if (dragging && cur.first == dragStart) continue;
        drawPiece(cur.second, getSquarePosition(cur.first));
    }
    drawSuperpositionGhosts();
    highlightSquare(getSquare(getMouse()));
    highlightMovesSelected();
    // Only draw check highlighting once any ambiguous quantum threat to the
    // current player's king has actually been resolved — otherwise this
    // would show the conservative "maybe in check" guess before the dice
    // roll (drawCheckResolutionOverlay, below) reveals the real answer.
    if (checkAmbiguityResolvedThisTurn) highlightCheckedKing();
    drawMoveHistoryPanel();
    drawCapturedPiecesPanel();

    if (gameOver) {
        DrawText(gameOverMessage.c_str(),20,20,40,DARKGRAY);
        DrawText(isNetworkGame()?"ESC to quit":"R to restart",20,70,30,DARKGRAY);
    } else if (waitingForOpponent) {
        DrawText("Waiting for opponent...",20,20,30,DARKGRAY);
    } else {
        auto name = (currentPlayer==White)?playerNameWhite:playerNameBlack;
        DrawText((name+"'s turn").c_str(),20,20,30,BLACK);
        std::string m = quantumMode?"[Q] Quantum: ON":"[Q] Quantum: OFF";
        DrawText(m.c_str(),GetScreenWidth()-MeasureText(m.c_str(),22)-20,20,22,quantumMode?PURPLE:GRAY);
        if (checkAmbiguityResolvedThisTurn) {
            if (game.isInCheck(White)) DrawText("White in check",20,55,25,RED);
            if (game.isInCheck(Black)) DrawText("Black in check",20,85,25,RED);
        }
    }
    if (passClickRequired && !isNetworkGame()) {
        DrawRectangle(0,0,GetScreenWidth(),GetScreenHeight(),Fade(BLACK,0.5f));
        std::string pm = "Pass to "+((currentPlayer==White)?playerNameWhite:playerNameBlack)+" - Click";
        DrawText(pm.c_str(),GetScreenWidth()/2-MeasureText(pm.c_str(),36)/2,GetScreenHeight()/2-18,36,WHITE);
    }
    if (showDebug) drawDebugOverlay();
    drawPromotionDialog();
    drawCommitDialog();
    drawCheckResolutionOverlay();
    if (dragging) {
        float sq = boardWidth / 8;
        int pieceID = game.getPieceID(dragStart);
        if (pieceID != InvalidPiece)
            drawPiece(pieceID, {dragMousePos.x - sq/2, dragMousePos.y - sq/2}, 0.8f);
    }
    EndDrawing();
}

void Window::render() {
    if (currentScreen==SCREEN_TITLE) { BeginDrawing(); ClearBackground(RAYWHITE); renderTitleScreen(); EndDrawing(); }
    else if (currentScreen==SCREEN_SETUP) { BeginDrawing(); ClearBackground(RAYWHITE); renderSetupScreen(); EndDrawing(); }
    else renderGame();
}

Vector2 Window::getMouse() {
    // raylib's GetMousePosition() already returns client-area coordinates
    // (relative to the window's drawable region, excluding the title bar).
    return GetMousePosition();
}

void Window::handleTitleClick() {
    Vector2 m = getMouse();
    int w=GetScreenWidth(), h=GetScreenHeight();
    for (int i=0;i<4;i++) {
        if (!isInside(m, titleButtonRect(i, w, h))) continue;
        audio.playButtonClick();
        switch (i) {
            case 0: gameMode = MODE_LOCAL;          currentScreen = SCREEN_SETUP; return;
            case 1: gameMode = MODE_HOTSEAT;        currentScreen = SCREEN_SETUP; return;
            case 2: gameMode = MODE_NETWORK_HOST;
                    if (net.startHost()) { networkStatus.clear(); hostLocalIP = net.getLocalIP(); }
                    else networkStatus = "Couldn't start hosting (port 5555 busy?)";
                    currentScreen = SCREEN_SETUP; return;
            case 3: gameMode = MODE_NETWORK_CLIENT; currentScreen = SCREEN_SETUP; return;
        }
    }
}

bool Window::tryConnectFromInput() {
    std::string host = ipInput;
    int port = 5555;
    size_t colon = host.find(':');
    if (colon != std::string::npos) {
        std::string portStr = host.substr(colon + 1);
        host = host.substr(0, colon);
        if (!portStr.empty()) {
            try { port = std::stoi(portStr); } catch (...) { /* keep default */ }
        }
    }
    if (host.empty()) { networkStatus = "Enter the host's address first"; return false; }
    if (net.connectToHost(host.c_str(), port)) {
        networkStatus.clear();
        playerNameBlack = playerNameWhite;
        playerNameWhite = "Host";
        startGame();
        return true;
    }
    networkStatus = "Couldn't connect — check the address and that they're hosting";
    return false;
}

void Window::handleSetupClick() {
    Vector2 m = getMouse();
    int w=GetScreenWidth(), h=GetScreenHeight();

    if (isInside(m, setupBackButtonRect(w,h))) {
        net.disconnect();
        networkStatus.clear();
        currentScreen = SCREEN_TITLE;
        audio.playButtonClick();
        return;
    }

    if (gameMode==MODE_NETWORK_CLIENT) {
        if (isInside(m, setupNameFieldRect(w,h))) { nameInputActive=0; ipInputActive=-1; return; }
        if (isInside(m, setupSecondFieldRect(w,h))) { ipInputActive=0; nameInputActive=-1; return; }
        if (isInside(m, setupPrimaryButtonRect(w,h))) { audio.playButtonClick(); tryConnectFromInput(); return; }
    } else if (gameMode==MODE_NETWORK_HOST) {
        if (isInside(m, setupNameFieldRect(w,h))) { nameInputActive=0; ipInputActive=-1; return; }
        if (isInside(m, setupCopyButtonRect(w,h))) {
            if (!hostLocalIP.empty()) { SetClipboardText((hostLocalIP + ":5555").c_str()); audio.playButtonClick(); }
            return;
        }
        if (isInside(m, setupPrimaryButtonRect(w,h)) && net.isConnected()) { audio.playButtonClick(); startGame(); return; }
    } else {
        if (isInside(m, setupNameFieldRect(w,h))) { nameInputActive=0; ipInputActive=-1; return; }
        if (isInside(m, setupSecondFieldRect(w,h))) { nameInputActive=1; ipInputActive=-1; return; }
        if (isInside(m, setupPrimaryButtonRect(w,h))) { audio.playButtonClick(); startGame(); return; }
    }
}

void Window::handleSetupKeyInput() {
    auto f = [](std::string& s, int mx){ int k; while((k=GetCharPressed())>0) if(k>=32&&k<=126&&(int)s.size()<mx) s.push_back((char)k); if(IsKeyPressed(KEY_BACKSPACE)&&!s.empty()) s.pop_back(); };
    if (gameMode==MODE_NETWORK_CLIENT) {
        if(nameInputActive==0) f(playerNameWhite,16);
        else if(ipInputActive==0) f(ipInput,32);
        if(IsKeyPressed(KEY_ENTER)) tryConnectFromInput();
    } else if (gameMode==MODE_NETWORK_HOST) {
        if(nameInputActive==0) f(playerNameWhite,16);
        if(IsKeyPressed(KEY_ENTER)&&net.isConnected()) startGame();
    } else {
        if(nameInputActive==0) f(playerNameWhite,16);
        else if(nameInputActive==1) f(playerNameBlack,16);
        if(IsKeyPressed(KEY_ENTER)) startGame();
    }
}

void Window::startGame() {
    if (playerNameWhite.empty()) playerNameWhite="White";
    if (playerNameBlack.empty()) playerNameBlack="Black";
    game.resetBoard(); gameState=selectPiece; currentPlayer=White; gameOver=false; gameOverMessage.clear();
    validMovePositions.clear(); moves={}; lastMove={{-1,-1},{-1,-1}}; passClickRequired=false;
    selectedQuantumId = kInvalidQuantumId;
    waitingForOpponent=(gameMode==MODE_NETWORK_CLIENT); quantumMode=true; currentScreen=SCREEN_PLAYING;
    moveHistory.clear(); capturedByWhite.clear(); capturedByBlack.clear();
    promotionPending=false; promotionIsQuantumBranch=false; boardFlipped=false;
    checkAmbiguityResolvedThisTurn=false; resolvingCheck=false; checkResolveTimer=0.0f;
    pendingCheckResolutions.clear();
}

void Window::sendNetworkMove(Move m, NetMsgType t, int promoteTo) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = t;
    msg.data[0] = m.start.row; msg.data[1] = m.start.column;
    msg.data[2] = m.end.row; msg.data[3] = m.end.column;
    msg.data[4] = promoteTo;
    net.sendMessage(msg);
}

void Window::sendNetworkSplit(QuantumPieceId qid, Pos origin, const std::vector<Pos>& dests) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = NetMsgType::Split;
    msg.qid = qid;
    msg.data[0] = origin.row; msg.data[1] = origin.column;
    msg.destinations = dests;
    net.sendMessage(msg);
}

void Window::sendNetworkResplit(QuantumPieceId qid, Pos branchPos, const std::vector<Pos>& dests) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = NetMsgType::Resplit;
    msg.qid = qid;
    msg.data[0] = branchPos.row; msg.data[1] = branchPos.column;
    msg.destinations = dests;
    net.sendMessage(msg);
}

void Window::sendNetworkBranchMove(QuantumPieceId qid, Pos branchPos, Pos dest) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = NetMsgType::BranchMove;
    msg.qid = qid;
    msg.data[0] = branchPos.row; msg.data[1] = branchPos.column;
    msg.data[2] = dest.row; msg.data[3] = dest.column;
    net.sendMessage(msg);
}

void Window::sendNetworkCollapse(QuantumPieceId qid, Pos resolved, PieceID promoteTo, bool wasMissAttempt) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = NetMsgType::Collapse;
    msg.qid = qid;
    msg.data[0] = resolved.row; msg.data[1] = resolved.column;
    msg.data[2] = (int)promoteTo;
    msg.data[3] = wasMissAttempt ? 1 : 0;
    net.sendMessage(msg);
}

void Window::sendNetworkCheckResolve(QuantumPieceId qid, Pos resolved, PieceID promoteTo) {
    if (!isNetworkGame()) return;
    NetMessage msg;
    msg.type = NetMsgType::CheckResolve;
    msg.qid = qid;
    msg.data[0] = resolved.row; msg.data[1] = resolved.column;
    msg.data[2] = (int)promoteTo;
    net.sendMessage(msg);
}

bool Window::isPromotionMove(const Move& m) const {
    PieceID t = game.getPieceID(m.start);
    if (t != WPawn && t != BPawn) return false;
    return (m.end.row == 0 || m.end.row == 7);
}

void Window::executeNormalMove(Move m) {
    PieceID movedType = game.getPieceID(m.start);
    bool wasCapture = !game.isEmpty(m.end);
    PieceID capturedPiece = wasCapture ? game.getPieceID(m.end) : InvalidPiece;
    // en passant: pawn moves diagonally onto an empty (en-passant) target square
    if ((movedType==WPawn||movedType==BPawn) && m.end.column!=m.start.column && game.isEmpty(m.end)) {
        Pos ep = game.getEnPassantTarget();
        if (m.end.row==ep.row && m.end.column==ep.column) {
            wasCapture = true;
            capturedPiece = (currentPlayer==White) ? BPawn : WPawn;
        }
    }
    if (isPromotionMove(m)) {
        // Defer execution until the player picks a piece in the dialog.
        promotionPending = true;
        promotionIsQuantumBranch = false;
        promotionColor = currentPlayer;
        promotionSquare = m.end;
        promotionMove = m;
        return;
    }
    game.movePiece(m);
    lastMove = m;
    if (wasCapture) {
        if (currentPlayer == White) capturedByWhite.push_back(capturedPiece);
        else capturedByBlack.push_back(capturedPiece);
        audio.playCapture();
    } else {
        audio.playMove();
    }
    recordMove(m, movedType, wasCapture);
    sendNetworkMove(m, NetMsgType::Move);
    endTurn();
}

void Window::attemptCaptureOnEnemyBranch(Move attackerMove, QuantumPieceId enemyQid) {
    const QuantumPiece* qp = game.getQuantumPiece(enemyQid);
    PieceID enemyType = qp ? qp->pieceType : InvalidPiece;
    PieceID movedType = game.getPieceID(attackerMove.start);

    auto outcome = game.resolveAttack(enemyQid, attackerMove.end);
    dragging = false;
    validMovePositions.clear();
    audio.playQuantumCollapse();

    if (outcome.hit) {
        game.movePiece(attackerMove);
        lastMove = attackerMove;
        if (currentPlayer == White) capturedByWhite.push_back(enemyType);
        else capturedByBlack.push_back(enemyType);
        audio.playCapture();
        recordMove(attackerMove, movedType, true);
        // No separate Collapse message needed: the receiver derives the hit
        // entirely from this Move message's destination matching one of
        // their own live branches (see processNetworkMessages' Move case) —
        // sending one too would double-toggle whose turn it is.
        sendNetworkMove(attackerMove, NetMsgType::Move);
    } else {
        lastMove = {attackerMove.start, outcome.resolved};
        audio.playMiss();
        // Tell the peer definitively where this quantum piece survived, so
        // both boards agree without the peer re-rolling (see
        // docs/QUANTUM_SPEC.md §9). data[3]=1 tells the peer to play the miss
        // cue instead of treating this as a normal move/capture reveal.
        sendNetworkCollapse(enemyQid, outcome.resolved, InvalidPiece, /*wasMissAttempt=*/true);
    }
    endTurn();
}

void Window::executeBranchMove(QuantumPieceId qid, Pos branchPos, Pos dest, PieceID promoteTo) {
    const QuantumPiece* qpConst = game.getQuantumPiece(qid);
    if (!qpConst) return;
    PieceID pieceType = qpConst->pieceType;
    bool wasCaptureTarget = !game.isEmpty(dest);
    PieceID capturedPreview = wasCaptureTarget ? game.getPieceID(dest) : InvalidPiece;

    game.moveBranch(qid, branchPos, dest);

    bool reachesLastRank = (pieceType==WPawn||pieceType==BPawn) && (dest.row==0||dest.row==7);
    // Whether this move *delivers check* is deliberately not a trigger here:
    // that's now handled uniformly (and more correctly) by
    // maybeResolveCheckAmbiguity() at the start of the opponent's turn,
    // which checks every enemy quantum piece against their king rather than
    // just the one branch that just moved — see docs/QUANTUM_SPEC.md addendum.
    bool deterministic = wasCaptureTarget || reachesLastRank;

    if (!deterministic) {
        audio.playMove();
        lastMove = {branchPos, dest};
        sendNetworkBranchMove(qid, branchPos, dest);
        endTurn();
        return;
    }

    if (reachesLastRank && promoteTo == InvalidPiece) {
        // Defer to the promotion dialog; performPromotion() re-enters here
        // with the chosen piece type once the player picks one.
        promotionPending = true;
        promotionIsQuantumBranch = true;
        promotionQuantumId = qid;
        promotionBranchDest = dest;
        promotionColor = currentPlayer;
        return;
    }

    Pos resolved = game.collapse(qid, promoteTo);
    lastMove = {branchPos, resolved};
    audio.playQuantumCollapse();
    if (resolved == dest) {
        if (wasCaptureTarget) {
            if (currentPlayer == White) capturedByWhite.push_back(capturedPreview);
            else capturedByBlack.push_back(capturedPreview);
            audio.playCapture();
        } else {
            audio.playMove();
        }
    } else {
        audio.playMiss();
    }
    sendNetworkCollapse(qid, resolved, promoteTo);
    endTurn();
}

void Window::commitSplit() {
    std::vector<Pos> nd = {moves.m1.end, moves.m2.end};
    lastMove = {moves.m1.start, moves.m1.end};
    validMovePositions.clear();
    if (selectedQuantumId == kInvalidQuantumId) {
        QuantumPieceId id = game.splitPiece(moves.m1.start, nd);
        audio.playQuantumEnter();
        sendNetworkSplit(id, moves.m1.start, nd);
    } else {
        game.splitBranch(selectedQuantumId, moves.m1.start, nd);
        audio.playQuantumResplit();
        sendNetworkResplit(selectedQuantumId, moves.m1.start, nd);
    }
    endTurn();
}

void Window::endTurn() {
    currentPlayer = (currentPlayer==White)?Black:White;
    selectedQuantumId = kInvalidQuantumId;
    // Whether currentPlayer is actually in check/checkmated is NOT decided
    // here — if an enemy quantum piece ambiguously threatens their king, that
    // must resolve via maybeResolveCheckAmbiguity()'s dice-roll first (see
    // docs/QUANTUM_SPEC.md addendum). Calling checkGameEnd()/playing a check
    // sound here would leak the conservative "maybe in check" guess before
    // it's actually been resolved.
    checkAmbiguityResolvedThisTurn = false;
    // Always show the "pass to X" beat in hot-seat, even if this move just
    // ended the game — it doubles as the "click to reveal the result" beat
    // for a potential dice-roll, and avoids a chicken-and-egg with gameOver
    // not being known until after that resolves.
    if (gameMode==MODE_HOTSEAT) passClickRequired=true;
    // In a network game the player who just moved must wait for the opponent.
    // Without this, the local side could move the opponent's pieces between
    // sending the move and receiving the reply.
    if (isNetworkGame()) waitingForOpponent = true;
    gameState = selectPiece;
}

void Window::pollEvents() {
    if (IsKeyPressed(KEY_ESCAPE)) {
        if (currentScreen==SCREEN_PLAYING) {
            net.disconnect(); waitingForOpponent=false;
            gameMode=MODE_LOCAL; currentScreen=SCREEN_TITLE;
        } else if (currentScreen==SCREEN_SETUP) {
            net.disconnect(); networkStatus.clear();
            currentScreen=SCREEN_TITLE;
        } else {
            // Defer the actual close to WindowShouldClose() so the destructor
            // doesn't double-close the window.
            net.disconnect();
            shouldClose = true;
        }
    }
    if (IsWindowResized()) resizedWindow();
    if (IsKeyPressed(KEY_F1)) showDebug = !showDebug;
    if (currentScreen==SCREEN_TITLE) {
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) handleTitleClick();
        if (net.getRole()==NetworkRole::Host&&net.isConnected()&&gameMode==MODE_NETWORK_HOST) currentScreen=SCREEN_SETUP;
    } else if (currentScreen==SCREEN_SETUP) {
        // A host's incoming connection is only ever accepted as a side
        // effect of receiveMessage() — without polling it here, a host
        // sitting on this screen would never notice a friend connecting
        // and "Waiting for a player..." would never change, no matter how
        // long anyone waited.
        if (gameMode==MODE_NETWORK_HOST && !net.isConnected()) net.receiveMessage();
        handleSetupKeyInput();
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) handleSetupClick();
    } else if (currentScreen==SCREEN_PLAYING) {
        if (!gameOver && resolvingCheck) {
            float prevTimer = checkResolveTimer;
            checkResolveTimer -= GetFrameTime();
            // A soft tick every ~0.15s for a "rolling dice" feel.
            if (checkResolveTimer > 0.0f && (int)(prevTimer/0.15f) != (int)(checkResolveTimer/0.15f))
                audio.playButtonClick();
            if (checkResolveTimer <= 0.0f) finishCheckResolution();
            return; // input frozen until the roll concludes
        }
        if (!gameOver && !waitingForOpponent && !passClickRequired && !checkAmbiguityResolvedThisTurn)
            maybeResolveCheckAmbiguity();

        if (IsKeyPressed(KEY_R)&&!isNetworkGame()) restartGame();
        if (IsKeyPressed(KEY_Q)&&!gameOver&&!waitingForOpponent) {
            bool wasOn = quantumMode;
            quantumMode = !quantumMode;
            audio.playButtonClick();
            // Turning quantum mode off mid-pick cancels the in-progress
            // quantum move (the second destination and/or the confirm
            // dialog), falling back to picking a single normal destination
            // for the same piece/branch instead of leaving it stranded.
            if (wasOn && (gameState==selectDest2 || gameState==quantumConfirm)) {
                moves.m1.end = {-1,-1};
                moves.m2.end = {-1,-1};
                dragging = false;
                gameState = selectDest1;
                if (selectedQuantumId != kInvalidQuantumId)
                    game.getQuantumBranchMoves(selectedQuantumId, moves.m1.start, validMovePositions);
                else
                    game.getPiecesMoves(moves.m1.start, validMovePositions);
            }
        }
        if (IsKeyPressed(KEY_F)&&!gameOver&&!waitingForOpponent&&!isNetworkGame()) { boardFlipped=!boardFlipped; audio.playButtonClick(); }
        if (IsKeyPressed(KEY_M)) { audioEnabled=!audioEnabled; audio.setVolume(audioEnabled?1.0f:0.0f); }
        if (gameState==quantumConfirm && IsKeyPressed(KEY_ESCAPE)) {
            validMovePositions.clear(); moves={}; gameState=selectPiece; dragging=false;
        }
        if (dragging) dragMousePos = getMouse();
        if (gameState==selectDest1 && dragging && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            Pos up = getSquare(getMouse());
            dragging = false;
            if (up.row != -1 && std::find(validMovePositions.begin(), validMovePositions.end(), up) != validMovePositions.end()) {
                QuantumPieceId enemyQid = game.quantumPieceIdAt(up);
                bool upIsEnemyGhost = enemyQid != kInvalidQuantumId &&
                    game.getQuantumPiece(enemyQid)->color != currentPlayer;
                if (upIsEnemyGhost) {
                    attemptCaptureOnEnemyBranch({moves.m1.start, up}, enemyQid);
                } else {
                    moves.m1.end = up;
                    // If there's only ever one legal destination, quantum
                    // mode has nothing to split against — just play it as a
                    // normal, fully deterministic move.
                    if (quantumMode && validMovePositions.size() > 1) { audio.playButtonClick(); gameState = selectDest2; }
                    else {
                        validMovePositions.clear();
                        if (selectedQuantumId != kInvalidQuantumId) {
                            executeBranchMove(selectedQuantumId, moves.m1.start, up);
                        } else {
                            executeNormalMove(moves.m1);
                        }
                    }
                }
            } else {
                validMovePositions.clear();
                moves = {};
                selectedQuantumId = kInvalidQuantumId;
                gameState = selectPiece;
            }
        }
        if (isNetworkGame()) processNetworkMessages();
        if (waitingForOpponent) return;
        if (passClickRequired) { if(IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) passClickRequired=false; return; }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) handleLeftMouseDown();
    }
}

void Window::processNetworkMessages() {
    while (true) {
        NetMessage msg = net.receiveMessage();
        if (msg.type==NetMsgType::None) break;

        bool advancesTurn = true;

        switch (msg.type) {
        case NetMsgType::Split: {
            Pos o={msg.data[0],msg.data[1]};
            game.splitPiece(o, msg.destinations, msg.qid);
            audio.playQuantumEnter();
            lastMove = {o, msg.destinations.empty()? o : msg.destinations[0]};
            break;
        }
        case NetMsgType::Resplit: {
            Pos b={msg.data[0],msg.data[1]};
            game.splitBranch(msg.qid, b, msg.destinations);
            audio.playQuantumResplit();
            lastMove = {b, msg.destinations.empty()? b : msg.destinations[0]};
            break;
        }
        case NetMsgType::BranchMove: {
            Pos b={msg.data[0],msg.data[1]};
            Pos d={msg.data[2],msg.data[3]};
            game.moveBranch(msg.qid, b, d);
            audio.playMove();
            lastMove = {b, d};
            break;
        }
        case NetMsgType::Collapse: {
            Pos resolved={msg.data[0],msg.data[1]};
            PieceID promoteTo = (msg.data[2] >= 0 && msg.data[2] <= 11) ? (PieceID)msg.data[2] : InvalidPiece;
            bool wasMissAttempt = msg.data[3] == 1;
            bool wasCapture = !wasMissAttempt && !game.isEmpty(resolved);
            PieceID capturedPiece = wasCapture ? game.getPieceID(resolved) : InvalidPiece;
            game.collapseForced(msg.qid, resolved, promoteTo);
            audio.playQuantumCollapse();
            if (wasMissAttempt) {
                audio.playMiss();
            } else if (wasCapture) {
                // currentPlayer here is still "whoever's turn this message
                // concludes," matching the Move-message convention below.
                if (currentPlayer == White) capturedByWhite.push_back(capturedPiece);
                else capturedByBlack.push_back(capturedPiece);
                audio.playCapture();
            } else {
                audio.playMove();
            }
            lastMove = {resolved, resolved};
            break;
        }
        case NetMsgType::CheckResolve: {
            // Resolves an ambiguous threat to OUR OWN king that the on-turn
            // peer just rolled for (see Window::finishCheckResolution) — this
            // never toggles the turn, since the turn already changed via an
            // earlier message.
            Pos resolved={msg.data[0],msg.data[1]};
            PieceID promoteTo = (msg.data[2] >= 0 && msg.data[2] <= 11) ? (PieceID)msg.data[2] : InvalidPiece;
            game.collapseForced(msg.qid, resolved, promoteTo);
            audio.playQuantumCollapse();
            lastMove = {resolved, resolved};
            advancesTurn = false;
            break;
        }
        case NetMsgType::Move: {
            Move mv={{msg.data[0],msg.data[1]},{msg.data[2],msg.data[3]}};
            int promoteTo = msg.data[4];

            // If the destination is one of OUR OWN quantum pieces' branches,
            // the opponent's move just captured it — tear down our
            // bookkeeping before placing their piece (see
            // attemptCaptureOnEnemyBranch / docs/QUANTUM_SPEC.md §9).
            QuantumPieceId victimQid = game.quantumPieceIdAt(mv.end);
            PieceID victimType = InvalidPiece;
            bool victimCapture = false;
            if (victimQid != kInvalidQuantumId) {
                const QuantumPiece* vqp = game.getQuantumPiece(victimQid);
                victimType = vqp ? vqp->pieceType : InvalidPiece;
                victimCapture = true;
            }

            bool wasCapture = victimCapture || !game.isEmpty(mv.end);
            PieceID capturedPiece = victimCapture ? victimType
                                   : (wasCapture ? game.getPieceID(mv.end) : InvalidPiece);
            bool isEp = false;
            PieceID movedType = game.getPieceID(mv.start);
            if (!victimCapture && (movedType==WPawn||movedType==BPawn) && mv.end.column!=mv.start.column && game.isEmpty(mv.end)) {
                Pos ep = game.getEnPassantTarget();
                if (mv.end.row==ep.row && mv.end.column==ep.column) {
                    wasCapture = true; isEp = true;
                    capturedPiece = (currentPlayer==White) ? BPawn : WPawn;
                }
            }

            if (victimQid != kInvalidQuantumId) game.destroyQuantumPiece(victimQid);

            PieceID promotePiece = (promoteTo >= 0 && promoteTo <= 11) ? (PieceID)promoteTo : InvalidPiece;
            game.movePiece(mv, promotePiece); lastMove=mv;
            if (wasCapture) {
                if (currentPlayer == White) capturedByWhite.push_back(capturedPiece);
                else capturedByBlack.push_back(capturedPiece);
                audio.playCapture();
            } else {
                audio.playMove();
            }
            (void)isEp;
            break;
        }
        case NetMsgType::Disconnect:
            gameOver=true; gameOverMessage="Opponent disconnected"; waitingForOpponent=false;
            advancesTurn = false;
            break;
        default:
            // Miss is unused (a capture-attempt miss is now folded into
            // Collapse's wasMissAttempt flag, above) but kept in the enum for
            // wire compatibility — falls through here as a harmless no-op.
            advancesTurn = false;
            break;
        }

        if (advancesTurn) {
            currentPlayer=(currentPlayer==White)?Black:White;
            waitingForOpponent=false;
            checkAmbiguityResolvedThisTurn = false;
        }
        // Only safe to trust/announce game-end once no ambiguous quantum
        // threat remains against currentPlayer's king — see
        // finalizeIfNoAmbiguity(). Skip once the game has already ended.
        if (msg.type != NetMsgType::Disconnect && !gameOver) finalizeIfNoAmbiguity();
    }
}

bool Window::trySelect(Pos sp) {
    QuantumPieceId qid = game.quantumPieceIdAt(sp);
    bool ok;
    if (qid != kInvalidQuantumId) {
        const QuantumPiece* qp = game.getQuantumPiece(qid);
        ok = qp && qp->color == currentPlayer;
    } else {
        ok = !game.isEmpty(sp) && getPieceColor(game.getPieceID(sp)) == currentPlayer;
    }
    if (!ok) { audio.playMoveInvalid(); return false; }

    validMovePositions.clear();
    if (qid != kInvalidQuantumId) game.getQuantumBranchMoves(qid, sp, validMovePositions);
    else game.getPiecesMoves(sp, validMovePositions);

    if (validMovePositions.empty()) { audio.playMoveInvalid(); return false; }

    selectedQuantumId = qid;
    moves.m1.start = sp; moves.m2.start = sp;
    audio.playButtonClick();
    dragging = true;
    dragStart = sp;
    dragMousePos = getMouse();
    gameState = selectDest1;
    return true;
}

void Window::handleLeftMouseDown() {
    if (gameOver||passClickRequired||waitingForOpponent) return;
    if (promotionPending) return;  // promotion dialog handles its own input
    auto sp = getSquare(getMouse());
    if (sp.row==-1) return;

    switch (gameState) {

    case selectPiece: {
        trySelect(sp);
        break;
    }

    case selectDest1: {
        if (dragging) break; // drag release handler in pollEvents will process this

        // Re-selecting one of the current player's own pieces/branches?
        QuantumPieceId qidAtSp = game.quantumPieceIdAt(sp);
        bool isOwnPiece = (qidAtSp != kInvalidQuantumId && game.getQuantumPiece(qidAtSp)->color == currentPlayer) ||
                          (qidAtSp == kInvalidQuantumId && !game.isEmpty(sp) && getPieceColor(game.getPieceID(sp)) == currentPlayer);
        if (isOwnPiece) {
            if (!trySelect(sp)) { dragging=false; gameState=selectPiece; }
            break;
        }

        if (std::find(validMovePositions.begin(),validMovePositions.end(),sp)==validMovePositions.end()) {
            audio.playMoveInvalid(); break;
        }

        QuantumPieceId enemyQid = game.quantumPieceIdAt(sp);
        if (enemyQid != kInvalidQuantumId) {
            // Only reachable for a classical attacker — branch moves that
            // would target an enemy branch are filtered out of
            // validMovePositions (see Board::getQuantumBranchMoves).
            attemptCaptureOnEnemyBranch({moves.m1.start, sp}, enemyQid);
            break;
        }

        moves.m1.end=sp;
        dragging = false;
        // If there's only ever one legal destination, quantum mode has
        // nothing to split against — just play it as a normal, fully
        // deterministic move.
        if (quantumMode && validMovePositions.size() > 1) { audio.playButtonClick(); gameState=selectDest2; }
        else {
            validMovePositions.clear();
            if (selectedQuantumId != kInvalidQuantumId) {
                executeBranchMove(selectedQuantumId, moves.m1.start, sp);
            } else {
                executeNormalMove(moves.m1);
            }
        }
        break;
    }

    case selectDest2: {
        if (sp.row==moves.m1.end.row&&sp.column==moves.m1.end.column) { moves.m1.end={-1,-1}; gameState=selectDest1; break; }
        if (std::find(validMovePositions.begin(),validMovePositions.end(),sp)==validMovePositions.end()) { audio.playMoveInvalid(); break; }
        // Block only opposing pieces we can't land two branches on top of;
        // friendly-occupied and enemy-quantum-branch squares are already
        // excluded from validMovePositions.
        if (!game.isEmpty(sp)) {
            PieceID targetPiece = game.getPieceID(sp);
            if (getPieceColor(targetPiece) == currentPlayer) { audio.playMoveInvalid(); break; }
        }
        moves.m2.end=sp;
        if (moves.m1.end==moves.m2.end) { audio.playMoveInvalid(); break; }
        validMovePositions.clear();
        gameState = quantumConfirm;
        break;
    }

    default: break;
    }
}

void Window::checkGameEnd() {
    if (game.isCheckmate(currentPlayer)) {
        gameOverMessage="Checkmate! "+((currentPlayer==White)?playerNameBlack:playerNameWhite)+" wins!";
        gameOver=true;
    } else if (game.isStalemate(currentPlayer)) {
        gameOverMessage="Stalemate! It's a draw!";
        gameOver=true;
    }
}

std::vector<QuantumPieceId> Window::findAmbiguousThreats(SquareColor kingColor) {
    std::vector<QuantumPieceId> threats;
    Pos kingPos = game.findKing(kingColor);
    if (!kingPos.isValid()) return threats;
    SquareColor enemy = (kingColor==White) ? Black : White;
    for (auto& qp : game.getQuantumPieces()) {
        if (qp.color != enemy) continue;
        if (game.quantumPieceThreatensSquare(qp.id, kingPos)) threats.push_back(qp.id);
    }
    return threats;
}

void Window::maybeResolveCheckAmbiguity() {
    std::vector<QuantumPieceId> threats = findAmbiguousThreats(currentPlayer);
    if (threats.empty()) {
        checkAmbiguityResolvedThisTurn = true;
        checkGameEnd();
        if (gameOver) audio.playCheckmate();
        else if (game.isInCheck(currentPlayer)) audio.playCheck();
        return;
    }
    // Nobody — including the pieces' own owner — knows yet whether the king
    // is really in check. Freeze input, show the dice-roll facade, and only
    // then collapse these pieces for real. See docs/QUANTUM_SPEC.md addendum.
    pendingCheckResolutions = threats;
    resolvingCheck = true;
    checkResolveTimer = 0.9f;
    audio.playQuantumEnter();
}

void Window::finishCheckResolution() {
    for (auto qid : pendingCheckResolutions) {
        Pos resolved = game.collapse(qid);
        sendNetworkCheckResolve(qid, resolved, InvalidPiece);
    }
    pendingCheckResolutions.clear();
    resolvingCheck = false;
    checkAmbiguityResolvedThisTurn = true;
    audio.playQuantumCollapse();
    checkGameEnd();
    if (gameOver) audio.playCheckmate();
    else if (game.isInCheck(currentPlayer)) audio.playCheck();
}

void Window::finalizeIfNoAmbiguity() {
    // Network-receiving-side counterpart to maybeResolveCheckAmbiguity(): a
    // pending threat here will resolve via an incoming CheckResolve message
    // from whichever peer is authoritative for that roll, so it's only safe
    // to trust/announce game-end once none remain.
    if (!findAmbiguousThreats(currentPlayer).empty()) return;
    checkGameEnd();
    if (gameOver) audio.playCheckmate();
    else if (game.isInCheck(currentPlayer)) audio.playCheck();
}

void Window::restartGame() {
    game.resetBoard(); gameState=selectPiece; currentPlayer=White; gameOver=false; gameOverMessage.clear();
    validMovePositions.clear(); moves={}; lastMove={{-1,-1},{-1,-1}}; passClickRequired=false; waitingForOpponent=false;
    selectedQuantumId = kInvalidQuantumId;
    quantumMode=true; currentScreen=SCREEN_SETUP;
    moveHistory.clear(); capturedByWhite.clear(); capturedByBlack.clear();
    promotionPending=false; promotionIsQuantumBranch=false; boardFlipped=false;
    checkAmbiguityResolvedThisTurn=false; resolvingCheck=false; checkResolveTimer=0.0f;
    pendingCheckResolutions.clear();
}

void Window::drawSuperpositionGhosts() {
    float sq = boardWidth/8;
    for (auto& qp : game.getQuantumPieces()) {
        Color hue = quantumHue(qp.id);
        for (auto& b : qp.branches) {
            // Being actively dragged to a new square — drawn as the floating
            // piece under the cursor instead (see the `dragging` block at the
            // end of renderGame()), so don't double-draw it here.
            bool isDraggedGhost = dragging && qp.id == selectedQuantumId && b.pos == dragStart;
            if (!isDraggedGhost) {
                float alpha = 0.25f + 0.35f * static_cast<float>(b.probability); // more solid the more likely
                drawPiece(qp.pieceType, getSquarePosition(b.pos), alpha);
            }
            highlightSquare(b.pos, Fade(hue,0.2f));
        }
        for (size_t i=0; i<qp.branches.size(); ++i)
            for (size_t j=i+1; j<qp.branches.size(); ++j) {
                Vector2 a=getSquarePosition(qp.branches[i].pos), b2=getSquarePosition(qp.branches[j].pos);
                a.x+=sq/2; a.y+=sq/2; b2.x+=sq/2; b2.y+=sq/2;
                DrawLineEx(a,b2,3,Fade(hue,0.5f));
            }
        int fs = std::max(14,(int)(sq/5));
        for (auto& b : qp.branches) {
            std::string pct = std::to_string((int)std::lround(b.probability*100.0)) + "%";
            Vector2 pos = getSquarePosition(b.pos);
            DrawText(pct.c_str(), (int)(pos.x+sq/2-MeasureText(pct.c_str(),fs)/2), (int)(pos.y+sq/2-fs/2), fs, WHITE);
        }
    }
}

void Window::drawCheckResolutionOverlay() {
    if (!resolvingCheck) return;
    int w = GetScreenWidth(), h = GetScreenHeight();
    DrawRectangle(0, 0, w, h, Fade(BLACK, 0.65f));
    const char* title = "Resolving superposition...";
    int tw = MeasureText(title, 32);
    DrawText(title, w/2 - tw/2, h/2 - 100, 32, WHITE);

    // Purely theatrical — the actual result is decided the instant the timer
    // ends (see finishCheckResolution), never before. This is just selling
    // the "it was always secretly decided, we're just finding out" framing.
    int face = 1 + ((int)(GetTime() * 12.0)) % 6;
    int boxSize = 90;
    Rectangle box{(float)(w/2 - boxSize/2), (float)(h/2 - 30), (float)boxSize, (float)boxSize};
    DrawRectangleRounded(box, 0.25f, 8, PURPLE);
    DrawRectangleRoundedLines(box, 0.25f, 8, WHITE);
    std::string faceStr = std::to_string(face);
    DrawText(faceStr.c_str(), (int)(box.x + boxSize/2 - MeasureText(faceStr.c_str(), 40)/2),
             (int)(box.y + boxSize/2 - 20), 40, WHITE);

    const char* sub = "figuring out where the pieces really are...";
    int sw = MeasureText(sub, 18);
    DrawText(sub, w/2 - sw/2, h/2 + 90, 18, LIGHTGRAY);
}

void Window::run(){
    while(!WindowShouldClose() && !shouldClose){
        pollEvents();
        render();
    }
}

Pos Window::getSquare(Vector2 cp) {
    if (cp.x<boardStart.x||cp.x>boardEnd.x||cp.y<boardStart.y||cp.y>boardEnd.y) return {-1,-1};
    float sq=boardWidth/8;
    int vr=(int)((cp.y-boardStart.y)/sq);
    int vc=(int)((cp.x-boardStart.x)/sq);
    if (vr<0||vr>=8||vc<0||vc>=8) return {-1,-1};
    return viewToSquare({vr, vc});
}

Pos Window::squareToView(Pos s) const {
    if (!boardFlipped) return s;
    return {7 - s.row, 7 - s.column};
}

Pos Window::viewToSquare(Pos v) const {
    // Flip is its own inverse.
    return squareToView(v);
}

Vector2 Window::getSquarePosition(Pos s){
    Pos v = squareToView(s);
    float sq=boardWidth/8;
    return {boardStart.x+v.column*sq,boardStart.y+v.row*sq};
}

Pos Window::getSquarePositionFlipped(Pos s){
    return squareToView(s);
}

void Window::resizedWindow(){ screenWidth=GetScreenWidth(); screenHeight=GetScreenHeight(); updateBoard(); }

void Window::updateBoard() {
    int w=GetScreenWidth(), h=GetScreenHeight();
    float labelMargin = 30;
    float availW = w - labelMargin;
    float availH = h - labelMargin;
    float minDim = (availW < availH) ? availW : availH;
    boardWidth = minDim * 0.92f;
    boardStart = {labelMargin + (availW - boardWidth) / 2, (availH - boardWidth) / 2};
    boardEnd = {boardStart.x + boardWidth, boardStart.y + boardWidth};
}

void Window::drawPiece(int p, Vector2 pos, float alpha){
    float sq=boardWidth/8; Color t=WHITE; t.a=(unsigned char)(alpha*255);
    DrawTexturePro(sprites[p],{0,0,spriteWidth,spriteHeight},{pos.x,pos.y,sq,sq},{0,0},0,t);
}

void Window::highlightSquare(Pos p, Color c){
    if(p.row==-1||p.column==-1) return; float sq=boardWidth/8;
    DrawRectangleV(getSquarePosition(p),{sq,sq},Fade(c,0.3f));
}

void Window::loadSprites(){
    sprites.resize(12);
    const std::string prefix = getAssetsDir();
    const std::string names[12] = {
        "wk.png", "wq.png", "wb.png", "wn.png", "wr.png", "wp.png",
        "bk.png", "bq.png", "bb.png", "bn.png", "br.png", "bp.png"
    };
    const PieceID order[12] = {WKing,WQueen,WBishop,WKnight,WRook,WPawn,
                               BKing,BQueen,BBishop,BKnight,BRook,BPawn};
    for (int i=0;i<12;i++) {
        std::string path = prefix + names[i];
        sprites[order[i]] = LoadTexture(path.c_str());
        if (sprites[order[i]].id == 0) {
            TraceLog(LOG_WARNING, "Failed to load texture: %s", path.c_str());
        }
    }
}

void Window::drawCoordinateLabels() {
    float sq = boardWidth / 8;
    int fs = std::max(12, (int)(sq / 6));
    const char files[8] = {'a','b','c','d','e','f','g','h'};
    const char ranks[8] = {'1','2','3','4','5','6','7','8'};

    for (int i = 0; i < 8; i++) {
        int logicalCol = boardFlipped ? (7 - i) : i;
        int logicalRow = boardFlipped ? (7 - i) : i;

        // Single-character, null-terminated strings — passing &files[i]
        // directly to DrawText (the previous approach) prints everything
        // from that offset to the end of the literal, not just one letter,
        // which is why the labels used to read "abcdefgh", "bcdefgh", ...
        char fileStr[2] = {files[logicalCol], '\0'};
        char rankStr[2] = {ranks[logicalRow], '\0'};

        Vector2 filePos = {boardStart.x + i * sq + sq / 2 - MeasureText(fileStr, fs) / 2,
                           boardEnd.y + 4};
        DrawText(fileStr, (int)filePos.x, (int)filePos.y, fs, DARKGRAY);

        Vector2 rankPos = {boardStart.x - MeasureText(rankStr, fs) - 6,
                           boardStart.y + i * sq + sq / 2 - fs / 2};
        DrawText(rankStr, (int)rankPos.x, (int)rankPos.y, fs, DARKGRAY);
    }
}

void Window::drawMoveHistoryPanel() {
    if (moveHistory.empty()) return;
    int w = GetScreenWidth();
    int panelX = w - 230;
    if (panelX < boardEnd.x + 10) return;
    int panelW = 220;
    int lineH = 18;
    int maxLines = std::min((int)moveHistory.size(), 24);
    int panelH = maxLines * lineH + 30;
    DrawRectangle(panelX, 60, panelW, panelH, Fade(LIGHTGRAY, 0.9f));
    DrawRectangleLines(panelX, 60, panelW, panelH, DARKGRAY);
    DrawText("Moves", panelX + 8, 66, 16, DARKGRAY);
    int start = std::max(0, (int)moveHistory.size() - maxLines);
    for (int i = start; i < (int)moveHistory.size(); ++i) {
        int y = 88 + (i - start) * lineH;
        std::string line = std::to_string(i/2 + 1) + ". " + moveHistory[i].san;
        DrawText(line.c_str(), panelX + 8, y, 14, BLACK);
    }
}

void Window::drawCapturedPiecesPanel() {
    float sq = boardWidth/8;
    int iconSize = (int)(sq/3);
    // The file coordinate labels (drawCoordinateLabels) are drawn at
    // boardEnd.y+4 with this same font-size formula; start below them
    // instead of right on top of them.
    int coordFs = std::max(12, (int)(sq / 6));
    int y = (int)boardEnd.y + coordFs + 10;
    int x = (int)boardStart.x;
    if (y + iconSize > GetScreenHeight()) return;
    DrawText("Captured:", x, y, 14, DARKGRAY);
    int xw = x + 80;
    for (PieceID p : capturedByWhite) {
        DrawTexturePro(sprites[p], {0,0,spriteWidth,spriteHeight},
                       {(float)xw, (float)y, (float)iconSize, (float)iconSize},
                       {0,0}, 0, WHITE);
        xw += iconSize - 4;
    }
    int xb = x + 80;
    int yb = y + iconSize + 4;
    if (yb + iconSize > GetScreenHeight()) return;
    DrawText("by Black:", x, yb, 14, DARKGRAY);
    xb = x + 80;
    for (PieceID p : capturedByBlack) {
        DrawTexturePro(sprites[p], {0,0,spriteWidth,spriteHeight},
                       {(float)xb, (float)yb, (float)iconSize, (float)iconSize},
                       {0,0}, 0, WHITE);
        xb += iconSize - 4;
    }
}

void Window::drawDebugOverlay() {
    int fs = 14;
    int y = 110;
    DrawText(("FPS: " + std::to_string(GetFPS())).c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("State: " + std::to_string((int)gameState)).c_str(), 20, y, fs, GREEN); y += fs+2;
    Vector2 m = getMouse();
    Pos sq = getSquare(m);
    std::string ms = "Mouse: (" + std::to_string((int)m.x) + "," + std::to_string((int)m.y) + ") sq=(" +
                     std::to_string(sq.row) + "," + std::to_string(sq.column) + ")";
    DrawText(ms.c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("Player: " + std::string(currentPlayer==White?"White":"Black")).c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("Quantum: " + std::string(quantumMode?"ON":"OFF")).c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("Flipped: " + std::string(boardFlipped?"Y":"N")).c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("Net: " + std::string(isNetworkGame()?"Y":"N") + " wait=" + std::string(waitingForOpponent?"Y":"N")).c_str(), 20, y, fs, GREEN); y += fs+2;
    DrawText(("Quantum pieces: " + std::to_string(game.getQuantumPieces().size())).c_str(), 20, y, fs, PURPLE); y += fs+2;
    for (auto& qp : game.getQuantumPieces()) {
        std::string line = "  #" + std::to_string(qp.id) + ": " + std::to_string(qp.branches.size()) + " branches";
        DrawText(line.c_str(), 20, y, fs, PURPLE); y += fs+2;
    }
}

void Window::drawPromotionDialog() {
    if (!promotionPending) return;
    int w = GetScreenWidth(), h = GetScreenHeight();
    DrawRectangle(0, 0, w, h, Fade(BLACK, 0.6f));
    const char* title = "Promote pawn to:";
    int tw = MeasureText(title, 28);
    DrawText(title, w/2 - tw/2, h/2 - 100, 28, WHITE);

    const PieceID choices[4] = {
        promotionColor==White?WQueen:BQueen,
        promotionColor==White?WRook:BRook,
        promotionColor==White?WBishop:BBishop,
        promotionColor==White?WKnight:BKnight
    };
    const char* labels[4] = {"Queen", "Rook", "Bishop", "Knight"};
    int bw = 110, bh = 110;
    int total = 4*bw + 3*12;
    int startX = w/2 - total/2;
    Vector2 mouse = getMouse();
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    for (int i=0;i<4;i++) {
        Rectangle r{(float)(startX + i*(bw+12)), (float)(h/2 - bh/2), (float)bw, (float)bh};
        bool hover = isInside(mouse, r);
        DrawRectangleRec(r, hover ? GRAY : DARKGRAY);
        DrawRectangleLines(r.x, r.y, r.width, r.height, BLACK);
        DrawTexturePro(sprites[choices[i]], {0,0,spriteWidth,spriteHeight},
                       {r.x+5, r.y+5, r.width-10, r.height-30}, {0,0}, 0, WHITE);
        DrawText(labels[i], (int)(r.x + (bw - MeasureText(labels[i],14))/2), (int)(r.y + bh - 22), 14, WHITE);
        if (hover && clicked) performPromotion(choices[i]);
    }
}

void Window::performPromotion(PieceID chosen) {
    promotionPending = false;

    if (promotionIsQuantumBranch) {
        bool wasCaptureTarget = !game.isEmpty(promotionBranchDest);
        PieceID capturedPreview = wasCaptureTarget ? game.getPieceID(promotionBranchDest) : InvalidPiece;
        Pos resolved = game.collapse(promotionQuantumId, chosen);
        lastMove = {promotionBranchDest, resolved};
        audio.playQuantumCollapse();
        if (resolved == promotionBranchDest) {
            if (wasCaptureTarget) {
                if (promotionColor == White) capturedByWhite.push_back(capturedPreview);
                else capturedByBlack.push_back(capturedPreview);
                audio.playCapture();
            } else {
                audio.playMove();
            }
        } else {
            audio.playMiss();
        }
        sendNetworkCollapse(promotionQuantumId, resolved, chosen);
        promotionIsQuantumBranch = false;
        endTurn();
        return;
    }

    bool wasCapture = !game.isEmpty(promotionMove.end);
    game.movePiece(promotionMove, chosen);
    lastMove = promotionMove;
    if (wasCapture) audio.playCapture(); else audio.playMove();
    recordMove(promotionMove, chosen, wasCapture);
    // Encode the chosen piece so the network peer promotes to the same type.
    sendNetworkMove(promotionMove, NetMsgType::Move, (int)chosen);
    endTurn();
}

void Window::drawCommitDialog() {
    if (gameState != quantumConfirm) return;
    int w = GetScreenWidth(), h = GetScreenHeight();
    DrawRectangle(0, 0, w, h, Fade(BLACK, 0.5f));

    float sq = boardWidth / 8;
    Vector2 p1 = getSquarePosition(moves.m1.end);
    Vector2 p2 = getSquarePosition(moves.m2.end);
    DrawRectangleV(p1, {sq, sq}, Fade(PURPLE, 0.35f));
    DrawRectangleV(p2, {sq, sq}, Fade(PURPLE, 0.35f));
    DrawLineEx({p1.x+sq/2, p1.y+sq/2}, {p2.x+sq/2, p2.y+sq/2}, 3, Fade(PURPLE, 0.6f));

    const char* title = (selectedQuantumId == kInvalidQuantumId) ? "Quantum Superposition" : "Split Again";
    int tw = MeasureText(title, 30);
    DrawText(title, w/2 - tw/2, h/2 - 80, 30, WHITE);

    Vector2 mouse = getMouse();
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    Rectangle commitR = {(float)(w/2 - 120), (float)(h/2 - 20), 110, 45};
    Rectangle cancelR = {(float)(w/2 + 10), (float)(h/2 - 20), 110, 45};

    if (drawButton("Commit", commitR, mouse, clicked)) {
        commitSplit();
    }
    if (drawButton("Cancel", cancelR, mouse, clicked)) {
        validMovePositions.clear();
        moves = {};
        selectedQuantumId = kInvalidQuantumId;
        gameState = selectPiece;
    }

    DrawText("ESC to cancel", w/2 - MeasureText("ESC to cancel", 18)/2, h/2 + 50, 18, GRAY);
}

std::string Window::moveToSAN(const Move& m, PieceID movedType, bool capture, bool check, bool mate) {
    if (movedType==WKing || movedType==BKing) {
        if (std::abs(m.end.column - m.start.column) == 2) {
            return (m.end.column == 6 ? "O-O" : "O-O-O");
        }
    }
    std::string s;
    char pieceLetter = ' ';
    switch (movedType) {
        case WKing: case BKing: pieceLetter='K'; break;
        case WQueen: case BQueen: pieceLetter='Q'; break;
        case WRook: case BRook: pieceLetter='R'; break;
        case WBishop: case BBishop: pieceLetter='B'; break;
        case WKnight: case BKnight: pieceLetter='N'; break;
        case WPawn: case BPawn: pieceLetter=' '; break;
        default: break;
    }
    if (pieceLetter != ' ') s += pieceLetter;
    if (capture) {
        if (pieceLetter == ' ') s += 'a' + m.start.column;
        s += 'x';
    }
    s += 'a' + m.end.column;
    s += '8' - m.end.row;
    if (mate) s += '#';
    else if (check) s += '+';
    return s;
}

void Window::recordMove(const Move& m, PieceID movedType, bool capture) {
    bool check = game.isInCheck(currentPlayer == White ? Black : White);
    // checkGameEnd already ran or will run; we approximate mate via checkmate() of the opponent-to-be
    bool mate = false;
    SquareColor movedColor = (currentPlayer == White) ? White : Black;
    SquareColor opp = (movedColor == White) ? Black : White;
    if (game.isCheckmate(opp)) mate = true;
    std::string san = moveToSAN(m, movedType, capture, check, mate);
    moveHistory.push_back({san, movedColor});
}
