#include "network.h"

// Sockets are POSIX everywhere except Windows, which needs Winsock2 instead
// of sys/socket.h et al., plus explicit library init/cleanup and a couple of
// renamed calls (closesocket instead of close, ioctlsocket instead of
// fcntl). Everything below this block is written against the POSIX names;
// the Windows branch just makes those names resolve to the Winsock2
// equivalents.
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
    using socklen_t = int;
    static inline int closeSocket(int fd) { return closesocket(fd); }
    static int setNonBlocking(int fd) {
        u_long mode = 1;
        return ioctlsocket(fd, FIONBIO, &mode);
    }
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <netdb.h>
    static inline int closeSocket(int fd) { return close(fd); }
    static int setNonBlocking(int fd) {
        int flags = fcntl(fd, F_GETFL, 0);
        return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
#endif

#include <cstring>
#include <cstdio>
#include <cerrno>
#include <chrono>
#include <thread>
#include <sstream>

NetworkManager::NetworkManager() {
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
}

NetworkManager::~NetworkManager() {
    disconnect();
#ifdef _WIN32
    WSACleanup();
#endif
}

// Splits a line on '|' into tokens (no empty-token collapsing needed — every
// field in this protocol is always non-empty).
static std::vector<std::string> splitPipe(const std::string& line) {
    std::vector<std::string> tokens;
    std::stringstream ss(line);
    std::string tok;
    while (std::getline(ss, tok, '|')) tokens.push_back(tok);
    return tokens;
}

static int toInt(const std::vector<std::string>& t, size_t i, int fallback = -1) {
    if (i >= t.size()) return fallback;
    return atoi(t[i].c_str());
}

bool NetworkManager::startHost(int port) {
    listenSocket = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    if (listenSocket < 0) return false;

    int opt = 1;
    // Windows' setsockopt wants a `const char*` optval; POSIX's `const void*`
    // happily accepts the same reinterpret_cast.
    setsockopt(listenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(listenSocket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        closeSocket(listenSocket);
        listenSocket = -1;
        return false;
    }

    listen(listenSocket, 1);
    setNonBlocking(listenSocket);
    role = NetworkRole::Host;
    running = true;

    return true;
}

bool NetworkManager::connectToHost(const char* host, int port) {
    clientSocket = connectSocket(host, port);
    if (clientSocket < 0) return false;
    setNonBlocking(clientSocket);
    role = NetworkRole::Client;
    return true;
}

int NetworkManager::connectSocket(const char* host, int port) {
    int sock = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    if (sock < 0) return -1;

    hostent* server = gethostbyname(host);
    if (!server) {
        closeSocket(sock);
        return -1;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    memcpy(&addr.sin_addr.s_addr, server->h_addr, static_cast<size_t>(server->h_length));
    addr.sin_port = htons(port);

    if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        closeSocket(sock);
        return -1;
    }

    return sock;
}

void NetworkManager::disconnect() {
    running = false;
    if (listenThread.joinable())
        listenThread.join();
    if (clientSocket >= 0) {
        closeSocket(clientSocket);
        clientSocket = -1;
    }
    if (listenSocket >= 0) {
        closeSocket(listenSocket);
        listenSocket = -1;
    }
    role = NetworkRole::None;
    partialLen = 0;
}

bool NetworkManager::isConnected() const {
    return clientSocket >= 0;
}

std::string NetworkManager::getLocalIP() const {
    // Classic portable trick: a UDP "connect" never actually sends a packet
    // (UDP is connectionless) — it just asks the OS to pick the local
    // address/route it *would* use to reach that destination, which
    // getsockname() then reports. 8.8.8.8 is just a stable, always-routable
    // address for this purpose; nothing is sent to it.
    int sock = static_cast<int>(socket(AF_INET, SOCK_DGRAM, 0));
    if (sock < 0) return "";

    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &target.sin_addr);

    if (connect(sock, reinterpret_cast<sockaddr*>(&target), sizeof(target)) < 0) {
        closeSocket(sock);
        return "";
    }

    sockaddr_in local{};
    socklen_t len = sizeof(local);
    if (getsockname(sock, reinterpret_cast<sockaddr*>(&local), &len) < 0) {
        closeSocket(sock);
        return "";
    }

    char buf[INET_ADDRSTRLEN] = {0};
    const char* ok = inet_ntop(AF_INET, &local.sin_addr, buf, sizeof(buf));
    closeSocket(sock);
    return ok ? std::string(buf) : std::string();
}

bool NetworkManager::sendMessage(const NetMessage& msg) {
    int fd = clientSocket;
    if (fd < 0) return false;

    std::string line;
    switch (msg.type) {
    case NetMsgType::Move:
        // data[4] is the promotion piece type (-1 if not a promotion).
        line = "MOVE|" + std::to_string(msg.data[0]) + "|" + std::to_string(msg.data[1]) + "|" +
               std::to_string(msg.data[2]) + "|" + std::to_string(msg.data[3]) + "|" +
               std::to_string(msg.data[4]);
        break;
    case NetMsgType::Split: {
        line = "SPLIT|" + std::to_string(msg.qid) + "|" + std::to_string(msg.data[0]) + "|" +
               std::to_string(msg.data[1]) + "|" + std::to_string(msg.destinations.size());
        for (auto& d : msg.destinations)
            line += "|" + std::to_string(d.row) + "|" + std::to_string(d.column);
        break;
    }
    case NetMsgType::Resplit: {
        line = "RESPLIT|" + std::to_string(msg.qid) + "|" + std::to_string(msg.data[0]) + "|" +
               std::to_string(msg.data[1]) + "|" + std::to_string(msg.destinations.size());
        for (auto& d : msg.destinations)
            line += "|" + std::to_string(d.row) + "|" + std::to_string(d.column);
        break;
    }
    case NetMsgType::BranchMove:
        line = "BMOVE|" + std::to_string(msg.qid) + "|" + std::to_string(msg.data[0]) + "|" +
               std::to_string(msg.data[1]) + "|" + std::to_string(msg.data[2]) + "|" +
               std::to_string(msg.data[3]);
        break;
    case NetMsgType::Collapse:
        line = "COLLAPSE|" + std::to_string(msg.qid) + "|" + std::to_string(msg.data[0]) + "|" +
               std::to_string(msg.data[1]) + "|" + std::to_string(msg.data[2]) + "|" +
               std::to_string(msg.data[3]);
        break;
    case NetMsgType::CheckResolve:
        line = "CHECKRESOLVE|" + std::to_string(msg.qid) + "|" + std::to_string(msg.data[0]) + "|" +
               std::to_string(msg.data[1]) + "|" + std::to_string(msg.data[2]);
        break;
    case NetMsgType::Miss:
        line = "MISS|" + std::to_string(msg.data[0]) + "|" + std::to_string(msg.data[1]) + "|" +
               std::to_string(msg.data[2]) + "|" + std::to_string(msg.data[3]);
        break;
    case NetMsgType::Chat:
        line = "CHAT|" + msg.text;
        break;
    case NetMsgType::Disconnect:
        line = "DISCONNECT";
        break;
    default:
        return false;
    }
    line += "\n";

    // Windows' send() takes an `int` length (not size_t); our lines are
    // always tiny, so the narrowing cast is safe.
    int sent = send(fd, line.c_str(), static_cast<int>(line.size()), 0);
    return sent == static_cast<int>(line.size());
}

NetMessage NetworkManager::receiveMessage() {
    NetMessage msg;

    if (role == NetworkRole::Host) {
        if (clientSocket < 0) {
            sockaddr_in clientAddr{};
            socklen_t clientLen = sizeof(clientAddr);
            int newSock = static_cast<int>(accept(listenSocket, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen));
            if (newSock >= 0) {
                setNonBlocking(newSock);
                clientSocket = newSock;
            }
        }
    }

    int fd = clientSocket;
    if (fd < 0) return msg;

    int n = recv(fd, partialBuf.data() + partialLen,
                 static_cast<int>(partialBuf.size()) - partialLen - 1, 0);
    if (n <= 0) return msg;

    partialLen += static_cast<int>(n);
    partialBuf[static_cast<size_t>(partialLen)] = '\0';

    char* newline = strchr(partialBuf.data(), '\n');
    if (!newline) return msg;

    *newline = '\0';
    std::size_t lineLen = static_cast<std::size_t>(newline - partialBuf.data());
    std::string line(partialBuf.data(), lineLen);
    int remaining = partialLen - static_cast<int>(lineLen) - 1;
    memmove(partialBuf.data(), newline + 1, static_cast<size_t>(remaining));
    partialLen = remaining;

    std::vector<std::string> t = splitPipe(line);
    if (t.empty()) return msg;
    const std::string& tag = t[0];

    if (tag == "MOVE") {
        msg.type = NetMsgType::Move;
        msg.data[0] = toInt(t, 1); msg.data[1] = toInt(t, 2);
        msg.data[2] = toInt(t, 3); msg.data[3] = toInt(t, 4);
        msg.data[4] = toInt(t, 5, -1); // optional promotion field, backward compatible
    } else if (tag == "SPLIT") {
        msg.type = NetMsgType::Split;
        msg.qid = toInt(t, 1);
        msg.data[0] = toInt(t, 2); msg.data[1] = toInt(t, 3);
        int count = toInt(t, 4, 0);
        for (int i = 0; i < count; ++i) {
            int r = toInt(t, 5 + 2 * static_cast<size_t>(i));
            int c = toInt(t, 6 + 2 * static_cast<size_t>(i));
            msg.destinations.push_back({r, c});
        }
    } else if (tag == "RESPLIT") {
        msg.type = NetMsgType::Resplit;
        msg.qid = toInt(t, 1);
        msg.data[0] = toInt(t, 2); msg.data[1] = toInt(t, 3);
        int count = toInt(t, 4, 0);
        for (int i = 0; i < count; ++i) {
            int r = toInt(t, 5 + 2 * static_cast<size_t>(i));
            int c = toInt(t, 6 + 2 * static_cast<size_t>(i));
            msg.destinations.push_back({r, c});
        }
    } else if (tag == "BMOVE") {
        msg.type = NetMsgType::BranchMove;
        msg.qid = toInt(t, 1);
        msg.data[0] = toInt(t, 2); msg.data[1] = toInt(t, 3);
        msg.data[2] = toInt(t, 4); msg.data[3] = toInt(t, 5);
    } else if (tag == "COLLAPSE") {
        msg.type = NetMsgType::Collapse;
        msg.qid = toInt(t, 1);
        msg.data[0] = toInt(t, 2); msg.data[1] = toInt(t, 3);
        msg.data[2] = toInt(t, 4, -1);
        msg.data[3] = toInt(t, 5, 0);
    } else if (tag == "CHECKRESOLVE") {
        msg.type = NetMsgType::CheckResolve;
        msg.qid = toInt(t, 1);
        msg.data[0] = toInt(t, 2); msg.data[1] = toInt(t, 3);
        msg.data[2] = toInt(t, 4, -1);
    } else if (tag == "MISS") {
        msg.type = NetMsgType::Miss;
        msg.data[0] = toInt(t, 1); msg.data[1] = toInt(t, 2);
        msg.data[2] = toInt(t, 3); msg.data[3] = toInt(t, 4);
    } else if (tag == "DISCONNECT") {
        msg.type = NetMsgType::Disconnect;
    }

    return msg;
}
