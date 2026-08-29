#ifndef NETWORK_H
#define NETWORK_H

#include "types.h"
#include <string>
#include <functional>
#include <thread>
#include <array>
#include <vector>

enum class NetworkRole {
    None,
    Host,
    Client
};

enum class NetMsgType {
    None,
    Move,       // classical move: data[0..3]=sr,sc,er,ec  data[4]=promoteTo(-1 if none)
    Split,      // first split of a classical piece into a quantum piece:
                // qid=new id, data[0..1]=originR,originC, destinations=branch squares
    Resplit,    // split one existing branch further:
                // qid, data[0..1]=branchR,branchC, destinations=new branch squares
    BranchMove, // move one branch without splitting:
                // qid, data[0..1]=branchR,branchC, data[2..3]=destR,destC
    Collapse,   // authoritative resolved square for a quantum piece, as part
                // of a turn-ending action (a branch's own capture/promotion,
                // or a capture attempt on a branch — hit or miss):
                // qid, data[0..1]=resultR,resultC, data[2]=promoteTo(-1 if none),
                // data[3]=1 if this resolves a failed capture attempt on our
                // OWN branch (play a miss cue, not a move/capture cue) else 0
    CheckResolve, // authoritative resolved square for a quantum piece that
                  // was an ambiguous threat to the now-current player's king
                  // (see Window::maybeResolveCheckAmbiguity) — does NOT end a
                  // turn; the turn already changed via an earlier message.
                  // qid, data[0..1]=resultR,resultC, data[2]=promoteTo(-1 if none)
    Miss,       // unused by the current flow (kept for wire compatibility);
                // a capture-attempt miss is now folded into Collapse above.
    Chat,
    Disconnect
};

struct NetMessage {
    NetMsgType type = NetMsgType::None;
    QuantumPieceId qid = kInvalidQuantumId;
    int data[6] = {-1, -1, -1, -1, -1, -1};
    std::vector<Pos> destinations; // variable-length branch list (Split/Resplit)
    std::string text;
};

class NetworkManager {
    int listenSocket = -1;
    int clientSocket = -1;
    NetworkRole role = NetworkRole::None;
    std::thread listenThread;
    bool running = false;

    // Per-instance receive buffer. Was previously a function-static buffer,
    // which is shared across instances and not thread-safe.
    std::array<char, 4096> partialBuf{};
    int partialLen = 0;

    int connectSocket(const char* host, int port);

public:
    // Non-default: on Windows this calls WSAStartup (undone by the
    // destructor's WSACleanup); a no-op on POSIX platforms.
    NetworkManager();
    ~NetworkManager();

    bool startHost(int port = 5555);
    bool connectToHost(const char* host, int port = 5555);
    void disconnect();
    bool isConnected() const;
    NetworkRole getRole() const { return role; }

    bool sendMessage(const NetMessage& msg);
    NetMessage receiveMessage();

    // Best-effort local LAN-facing IPv4 address (e.g. "192.168.1.42"), for
    // display so a host can tell a friend what to connect to. Empty string
    // if it couldn't be determined. Doesn't require startHost()/connectToHost()
    // to have been called first.
    std::string getLocalIP() const;
};

#endif
