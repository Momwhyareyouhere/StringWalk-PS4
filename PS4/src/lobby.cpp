#include "lobby.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "platform.h"

LobbyManager lobby;

static const uint64_t CONNECT_TIMEOUT_US = 5 * 1000000ull;  // CONNECT_TIMEOUT = 5 seconds
static const char* HOST_ID = "p1";
static const char* GUEST_IDS[] = {"p2", "p3", "p4"};

#if defined(SW_PS4) || !defined(MSG_NOSIGNAL)
// The PS4 headers carry Linux's value, which means something else to the console's kernel
#undef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static void setNonBlocking(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#ifdef SW_PS4
    // The console ignores O_NONBLOCK on sockets; its own option is SO_NBIO (0x1200)
    int nb = 1;
    if (setsockopt(fd, SOL_SOCKET, 0x1200, &nb, sizeof nb) != 0) logf("SO_NBIO failed: errno %d", errno);
    // No SIGPIPE when writing to a closed connection (SO_NOSIGPIPE, 0x0800 on FreeBSD)
    setsockopt(fd, SOL_SOCKET, 0x0800, &nb, sizeof nb);
#endif
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

// True if the socket can be read (POLLIN) or written (POLLOUT) right now without waiting.
// Every recv/send/accept asks first, so the game never hangs even on a blocking socket.
static bool ready(int fd, short events)
{
#ifdef SW_PS4
    // poll() hangs on the console instead of returning at once; the calls use DONTWAIT there instead
    (void)fd; (void)events;
    return true;
#endif
    pollfd p{fd, events, 0};
    int rc = ::poll(&p, 1, 0);
    if (rc < 0) {
        static bool logged = false;
        if (!logged) { logf("poll failed: errno %d", errno); logged = true; }
        return false;
    }
    return rc > 0 && (p.revents & (events | POLLERR | POLLHUP | POLLNVAL));
}

// Per-call "don't wait" flag, works even if the socket itself is blocking.
// The PS4 headers carry Linux's MSG_DONTWAIT (0x40), but the console's kernel wants FreeBSD's 0x80.
#ifdef SW_PS4
static const int DONTWAIT = 0x80;
#else
static const int DONTWAIT = MSG_DONTWAIT;
#endif

// First few network steps go to the log, to see where things stop if the console misbehaves
static int netLogBudget = 40;
#define NETLOG(...) do { if (netLogBudget > 0) { netLogBudget--; logf(__VA_ARGS__); } } while (0)

static Json msgOf(const char* type)
{
    Json j = Json::object();
    j.set("type", Json::string(type));
    return j;
}

// ------------------------------------------------------------------ helpers

static uint32_t utf8Decode(const std::string& s, size_t& i)
{
    unsigned char c = (unsigned char)s[i];
    int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
    if (n < 0) { i++; return 0xFFFD; }
    uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k <= n; k++) {
        if (i + k >= s.size() || ((unsigned char)s[i + k] & 0xC0) != 0x80) { i++; return 0xFFFD; }
        cp = (cp << 6) | ((unsigned char)s[i + k] & 0x3F);
    }
    i += n + 1;
    return cp;
}

std::string cleanName(const std::string& name, const std::string& fallback)
{
    // Keep printable characters only
    std::vector<std::pair<uint32_t, std::string>> chars;
    size_t i = 0;
    while (i < name.size()) {
        size_t start = i;
        uint32_t cp = utf8Decode(name, i);
        bool printable = cp >= 0x20 && !(cp >= 0x7F && cp <= 0x9F) && cp != 0xFFFD && cp != 0x2028 && cp != 0x2029;
        if (printable) chars.emplace_back(cp, name.substr(start, i - start));
    }
    // strip()
    auto isSpace = [](uint32_t cp) { return cp == ' ' || cp == 0xA0 || cp == 0x3000 || (cp >= 0x2000 && cp <= 0x200A); };
    size_t b = 0, e = chars.size();
    while (b < e && isSpace(chars[b].first)) b++;
    while (e > b && isSpace(chars[e - 1].first)) e--;
    std::string out;
    for (size_t k = b; k < e && k - b < (size_t)MAX_NAME_LENGTH; k++) out += chars[k].second;
    return out.empty() ? fallback : out;
}

std::string LobbyManager::localIp()
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    std::string result = "127.0.0.1";
    if (fd < 0) return result;
    sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(80);
    inet_pton(AF_INET, "8.8.8.8", &addr.sin_addr);
    if (connect(fd, (sockaddr*)&addr, sizeof addr) == 0) {
        socklen_t len = sizeof addr;
        char ip[INET_ADDRSTRLEN] = {};
        if (getsockname(fd, (sockaddr*)&addr, &len) == 0 && inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip))
            result = ip;
    }
    close(fd);
    return result;
}

std::string LobbyManager::nameFor(const std::string& id) const
{
    for (auto& p : roster)
        if (p.id == id) return p.name;
    return "Player";
}

void LobbyManager::setStatus(const std::string& key, std::map<std::string, std::string> args)
{
    status = key;
    statusArgs = std::move(args);
    changes++;
}

void LobbyManager::setRoster(const std::vector<LobbyPlayer>& players)
{
    roster = players;
    changes++;
    if (game) {
        for (auto& id : game->remotePlayerIds()) {
            bool present = false;
            for (auto& p : players) if (p.id == id) present = true;
            if (!present) game->removeRemotePlayer(id);
        }
    }
}

// ------------------------------------------------------------------ lifecycle

std::string LobbyManager::hostLobby(const std::string& name)
{
    closeLobby();
#ifndef SW_PS4
    signal(SIGPIPE, SIG_IGN);
#endif
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return strerror(errno);
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(LOBBY_PORT);
    if (bind(fd, (sockaddr*)&addr, sizeof addr) != 0 || listen(fd, 8) != 0) {
        std::string err = strerror(errno);
        logf("Host lobby failed: %s", err.c_str());
        close(fd);
        return err;
    }
    setNonBlocking(fd);
    listenFd = fd;
    isHost = true;
    localId = HOST_ID;
    username = cleanName(name.empty() ? username : name);
    hostAddress = localIp();
    setRoster({{HOST_ID, username}});
    setStatus("status_lobby_open", {{"address", hostAddress + ":" + std::to_string(LOBBY_PORT)}});
    logf("Hosting lobby on %s:%d", hostAddress.c_str(), LOBBY_PORT);
    return "";
}

void LobbyManager::joinLobby(const std::string& host, const std::string& name)
{
    closeLobby();
#ifndef SW_PS4
    signal(SIGPIPE, SIG_IGN);
#endif
    joinHost = host;
    joinError.clear();
    joinErrorReason.clear();
    joinFinished = false;

    std::string connectHost = host;
    if (host == "localhost" || host == "127.0.0.1" || host == localIp()) connectHost = "127.0.0.1";

    sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons(LOBBY_PORT);
    if (inet_pton(AF_INET, connectHost.c_str(), &addr.sin_addr) != 1) {
        addrinfo hints;
        memset(&hints, 0, sizeof hints);
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        int rc = getaddrinfo(connectHost.c_str(), nullptr, &hints, &res);
        if (rc != 0 || !res) {
            joinError = "error_join_failed";
            joinErrorReason = rc ? gai_strerror(rc) : "unknown host";
            joinFinished = true;
            return;
        }
        addr.sin_addr = ((sockaddr_in*)res->ai_addr)->sin_addr;
        freeaddrinfo(res);
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        joinError = "error_join_failed";
        joinErrorReason = strerror(errno);
        joinFinished = true;
        return;
    }
    setNonBlocking(fd);
    username = cleanName(name.empty() ? username : name);
    int rc = connect(fd, (sockaddr*)&addr, sizeof addr);
    {
        char ip[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip);
        logf("Join %s (typed '%s'), port %d: connect rc %d, errno %d", ip, host.c_str(), LOBBY_PORT, rc,
             rc ? errno : 0);
    }
    server = Conn();
    server.fd = fd;
    connectPending = true;
    connectStart = nowMicros();
    if (rc == 0) finishConnect(0);
    else if (errno != EINPROGRESS && errno != EWOULDBLOCK && errno != EINTR) finishConnect(errno);
}

void LobbyManager::finishConnect(int err)
{
    logf("Join result: %s (%d)", err ? strerror(err) : "connected", err);
    connectPending = false;
    joinFinished = true;
    if (err) {
        close(server.fd);
        server = Conn();
        joinError = err == ECONNREFUSED ? "error_join_refused"
                  : err == ETIMEDOUT    ? "error_join_timeout"
                                        : "error_join_failed";
        joinErrorReason = strerror(err);
        return;
    }
    serverFd = server.fd;
    isHost = false;
    localId.clear();  // assigned by the host's "welcome"
    hostAddress = joinHost;
    setRoster({});
    setStatus("status_connected");
    Json hello = msgOf("hello");
    hello.set("name", Json::string(username));
    sendTo(server, hello);
}

void LobbyManager::closeLobby()
{
    closing = true;
    if (connectPending) { close(server.fd); connectPending = false; }
    if (serverFd >= 0) { flush(server); close(serverFd); }
    serverFd = -1;
    server = Conn();
    for (auto& p : peers) { flush(p); close(p.fd); }
    peers.clear();
    if (listenFd >= 0) close(listenFd);
    listenFd = -1;

    setRoster({});
    isHost = false;
    localId.clear();
    hostAddress.clear();
    setStatus("status_no_lobby");
    closing = false;
}

bool LobbyManager::startGame()
{
    if (!isHost || !peerConnected()) return false;
    long long seed = (long long)(((nowMicros() * 6364136223846793005ull) >> 33) & 0x7fffffff);  // randrange(2**31)
    Json start = msgOf("start");
    start.set("seed", Json::integer(seed));
    broadcast(start);
    startLocal(seed);
    return true;
}

void LobbyManager::startLocal(long long seed)
{
    setStatus("status_game_running");
    if (onStart) onStart(seed);
}

// ------------------------------------------------------------------ sending

void LobbyManager::flush(Conn& c)
{
    while (c.fd >= 0 && !c.out.empty()) {
        if (!ready(c.fd, POLLOUT)) break;
        ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL | DONTWAIT);
        NETLOG("send %d bytes -> %d (errno %d)", (int)c.out.size(), (int)n, n < 0 ? errno : 0);
        if (n > 0) { c.out.erase(0, (size_t)n); continue; }
        if (n < 0 && errno == EINTR) continue;
        break;  // EAGAIN: rest goes out on the next poll; errors show up as a closed read
    }
}

void LobbyManager::sendTo(Conn& c, const Json& data)
{
    if (c.fd < 0) return;
    if (c.out.size() > (1u << 20)) return;  // peer stopped reading; don't grow forever
    c.out += data.dump() + "\n";
    flush(c);
}

void LobbyManager::broadcast(const Json& data, const std::string& exclude)
{
    for (auto& p : peers)
        if (p.id != exclude) sendTo(p, data);
}

void LobbyManager::broadcastRoster()
{
    Json list = Json::array();
    for (auto& p : roster) {
        Json j = Json::object();
        j.set("id", Json::string(p.id));
        j.set("name", Json::string(p.name));
        list.arr.push_back(j);
    }
    Json msg = msgOf("roster");
    msg.set("players", list);
    broadcast(msg);
}

void LobbyManager::send(Json data)
{
    if (!inLobby()) return;
    data.set("id", localId.empty() ? Json() : Json::string(localId));
    if (isHost) broadcast(data);
    else sendTo(server, data);
}

// ------------------------------------------------------------------ receiving

bool LobbyManager::readLines(Conn& c, std::vector<Json>& out)
{
    bool open = true;
    char buf[8192];
    while (true) {
        if (!ready(c.fd, POLLIN)) break;
        ssize_t n = recv(c.fd, buf, sizeof buf, DONTWAIT);
        if (n != -1 || (errno != EAGAIN && errno != EWOULDBLOCK)) NETLOG("recv -> %d (errno %d)", (int)n, n < 0 ? errno : 0);
        if (n > 0) { c.in.append(buf, (size_t)n); continue; }
        if (n == 0) { open = false; break; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) open = false;
        break;
    }
    size_t start = 0, nl;
    while ((nl = c.in.find('\n', start)) != std::string::npos) {
        bool ok = false;
        Json msg = Json::parse(c.in.substr(start, nl - start), &ok);
        if (!ok) logf("Bad message");
        else if (msg.isObject()) out.push_back(msg);
        start = nl + 1;
    }
    c.in.erase(0, start);
    return open;
}

void LobbyManager::onHello(Conn& guest, const Json& msg)
{
    const Json* rawName = msg.get("name");
    std::string name = cleanName(rawName ? rawName->toText() : "", "Player " + guest.id.substr(1));
    std::vector<LobbyPlayer> players;
    for (auto& p : roster) if (p.id != guest.id) players.push_back(p);
    players.push_back({guest.id, name});
    std::sort(players.begin(), players.end(), [](const LobbyPlayer& a, const LobbyPlayer& b) { return a.id < b.id; });
    setRoster(players);
    Json welcome = msgOf("welcome");
    welcome.set("id", Json::string(guest.id));
    sendTo(guest, welcome);
    broadcastRoster();
    setStatus("status_player_joined", {{"name", name}, {"count", std::to_string(playerCount())},
                                       {"max", std::to_string(MAX_PLAYERS)}});
}

void LobbyManager::onGuestMessage(Conn& guest, Json msg)
{
    std::string kind = msg.getString("type");
    if (kind == "hello") {
        onHello(guest, msg);
    } else if (kind == "pos" || kind == "leave") {
        msg.set("id", Json::string(guest.id));  // never trust the sender's own id
        applyPlayerMessage(msg);
        broadcast(msg, guest.id);
    }
}

void LobbyManager::onHostMessage(const Json& msg)
{
    std::string kind = msg.getString("type");
    if (kind == "welcome") {
        const Json* id = msg.get("id");
        localId = id ? id->toText() : "";
        changes++;
    } else if (kind == "roster") {
        std::vector<LobbyPlayer> players;
        for (auto& p : msg.getArray("players")) {
            if (!p.isObject()) continue;
            const Json* id = p.get("id");
            const Json* name = p.get("name");
            players.push_back({id ? id->toText() : "None", cleanName(name ? name->toText() : "")});
        }
        setRoster(players);
    } else if (kind == "start") {
        startLocal((long long)msg.getNumber("seed", 0));
    } else if (kind == "full") {
        setStatus("status_lobby_full");
    } else if (kind == "pos" || kind == "leave") {
        applyPlayerMessage(msg);
    }
}

void LobbyManager::applyPlayerMessage(const Json& msg)
{
    const Json* idv = msg.get("id");
    if (!idv || idv->isNull()) return;
    std::string id = idv->toText();
    if (id.empty() || id == localId || !game) return;
    if (msg.getString("type") == "leave") {
        game->removeRemotePlayer(id);
        return;
    }
    const Json* x = msg.get("x");
    const Json* y = msg.get("y");
    if (!x || !y || !x->isNumber() || !y->isNumber()) return;
    game->setRemotePlayer(id, x->num, y->num);
}

void LobbyManager::guestLeft(size_t index)
{
    std::string id = peers[index].id;
    close(peers[index].fd);
    peers.erase(peers.begin() + (long)index);
    if (closing) return;
    std::string name = nameFor(id);
    std::vector<LobbyPlayer> players;
    for (auto& p : roster) if (p.id != id) players.push_back(p);
    setRoster(players);
    setStatus("status_player_left", {{"name", name}});
    broadcastRoster();
}

void LobbyManager::hostGone()
{
    close(serverFd);
    serverFd = -1;
    server = Conn();
    setRoster({});
    localId.clear();
    if (status != "status_lobby_full") setStatus("status_host_closed");
    else changes++;
}

void LobbyManager::poll()
{
    // Pending connect (join)
    if (connectPending) {
#ifdef SW_PS4
        // Without poll(): connected once the socket has a peer, failed once SO_ERROR says so
        int err = 0;
        socklen_t len = sizeof err;
        getsockopt(server.fd, SOL_SOCKET, SO_ERROR, &err, &len);
        sockaddr_in peer;
        socklen_t plen = sizeof peer;
        if (err) finishConnect(err);
        else if (getpeername(server.fd, (sockaddr*)&peer, &plen) == 0) finishConnect(0);
        else if (nowMicros() - connectStart > CONNECT_TIMEOUT_US) finishConnect(ETIMEDOUT);
    }
    if (false) {
#endif
        pollfd pfd{server.fd, POLLOUT, 0};
        if (::poll(&pfd, 1, 0) > 0) {
            int err = 0;
            socklen_t len = sizeof err;
            getsockopt(server.fd, SOL_SOCKET, SO_ERROR, &err, &len);
            if (!err && (pfd.revents & (POLLERR | POLLHUP))) err = ECONNREFUSED;
            finishConnect(err);
        } else if (nowMicros() - connectStart > CONNECT_TIMEOUT_US) {
            finishConnect(ETIMEDOUT);
        }
    }

    // Host: accept new guests
    if (listenFd >= 0) {
        while (ready(listenFd, POLLIN)) {
            sockaddr_in addr;
            socklen_t len = sizeof addr;
            int fd = accept(listenFd, (sockaddr*)&addr, &len);
            if (fd < 0) break;
            setNonBlocking(fd);
            Conn c;
            c.fd = fd;
            for (const char* gid : GUEST_IDS) {
                bool used = false;
                for (auto& p : peers) if (p.id == gid) used = true;
                if (!used) { c.id = gid; break; }
            }
            if (c.id.empty()) {
                sendTo(c, msgOf("full"));
                close(fd);
                continue;
            }
            peers.push_back(c);
        }

        for (size_t i = 0; i < peers.size();) {
            std::vector<Json> msgs;
            bool open = readLines(peers[i], msgs);
            std::string id = peers[i].id;
            for (auto& m : msgs) {
                // onGuestMessage may broadcast; look the guest up again in case the list changed
                for (auto& p : peers) if (p.id == id) { onGuestMessage(p, m); break; }
            }
            flush(peers[i]);
            if (!open) guestLeft(i);
            else i++;
        }
    }

    // Guest: messages from the host
    if (serverFd >= 0) {
        std::vector<Json> msgs;
        bool open = readLines(server, msgs);
        for (auto& m : msgs) {
            onHostMessage(m);
            if (serverFd < 0) break;
        }
        if (serverFd >= 0) {
            flush(server);
            if (!open) hostGone();
        }
    }
}
