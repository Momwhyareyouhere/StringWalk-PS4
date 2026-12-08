#pragma once
// LAN lobby for 2-4 players over TCP, wire-compatible with the PC version (network/lobbyManager.py):
// the host listens on port 50555 and relays between up to three guests; messages are
// newline-separated JSON objects (hello, welcome, roster, pos, start, leave, full).
//
// Everything is non-blocking and driven by poll() once per frame.
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "json.h"

static const int LOBBY_PORT = 50555;
static const int MAX_PLAYERS = 4;
static const int MAX_NAME_LENGTH = 16;

// Printable, trimmed, at most MAX_NAME_LENGTH characters (clean_name)
std::string cleanName(const std::string& name, const std::string& fallback = "Player");

struct LobbyPlayer { std::string id, name; };

struct LobbyGame {  // what the lobby needs from a running game
    virtual void setRemotePlayer(const std::string& id, double x, double y) = 0;
    virtual void removeRemotePlayer(const std::string& id) = 0;
    virtual std::vector<std::string> remotePlayerIds() const = 0;
    virtual ~LobbyGame() {}
};

class LobbyManager {
public:
    bool isHost = false;
    std::string localId;
    std::string username = "Player";
    std::vector<LobbyPlayer> roster;  // host first
    std::string status = "status_no_lobby";
    std::map<std::string, std::string> statusArgs;
    std::string hostAddress;

    LobbyGame* game = nullptr;
    std::function<void(long long seed)> onStart;  // a multiplayer game starts (set by the app)
    int changes = 0;  // bumped whenever the state shown in the lobby menu changes

    bool inLobby() const { return listenFd >= 0 || serverFd >= 0; }
    bool connecting() const { return connectPending; }
    int playerCount() const { return (int)roster.size(); }
    bool peerConnected() const { return inLobby() && playerCount() >= 2; }
    std::string nameFor(const std::string& id) const;

    // Returns "" or an OS error message (error_create_failed)
    std::string hostLobby(const std::string& name);
    // Starts connecting; the outcome arrives through poll(): joinError is set on failure
    void joinLobby(const std::string& host, const std::string& name);
    void closeLobby();
    bool startGame();  // host only
    void send(Json data);  // own pos/leave message to everyone else
    void poll();

    // Result of the last joinLobby(): "" while connecting or after success, else a translation
    // key (error_join_refused / error_join_timeout / error_join_failed) with joinErrorReason
    std::string joinError, joinErrorReason, joinHost;
    bool joinFinished = false;

private:
    struct Conn { int fd = -1; std::string id; std::string in, out; };
    int listenFd = -1;
    int serverFd = -1;
    Conn server;
    std::vector<Conn> peers;  // host only
    bool connectPending = false;
    uint64_t connectStart = 0;
    bool closing = false;

    void setStatus(const std::string& key, std::map<std::string, std::string> args = {});
    void setRoster(const std::vector<LobbyPlayer>& players);
    void sendTo(Conn& c, const Json& data);
    void broadcast(const Json& data, const std::string& exclude = "");
    void broadcastRoster();
    void flush(Conn& c);
    bool readLines(Conn& c, std::vector<Json>& out);  // false: connection closed
    void onHello(Conn& guest, const Json& msg);
    void onGuestMessage(Conn& guest, Json msg);
    void onHostMessage(const Json& msg);
    void applyPlayerMessage(const Json& msg);
    void guestLeft(size_t index);
    void hostGone();
    void startLocal(long long seed);
    void finishConnect(int err);
    static std::string localIp();
};

extern LobbyManager lobby;
