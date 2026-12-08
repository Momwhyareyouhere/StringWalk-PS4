#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "config.h"
#include "platform.h"

static const int SPAWN_SPACING = 90;  // pixels between multiplayer spawn points
static const double GRAVITY = 0.25;
static const double JUMP_VELOCITY = -14.0;
static const double PLAYER_FRAME_SPEED = 0.75;

// ------------------------------------------------------------------ shared sprites

namespace {
struct Sprites {
    Image face, faceNeutral, faceHappy, dirt, grass;
    std::map<std::string, Image> byName;  // entity icons ("egg.png" -> sprites/egg.rgba)
    std::vector<FrameRect> faceFrames;    // non-empty 16x16 cells of face.png
    bool loaded = false;
} sprites;

bool frameEmpty(const Image& img, int fx, int fy, int fw, int fh)
{
    for (int y = 0; y < fh; y++)
        for (int x = 0; x < fw; x++)
            if (img.rgba[((size_t)(fy + y) * img.w + fx + x) * 4 + 3]) return false;
    return true;
}

const Image* spriteFor(const std::string& icon)
{
    auto it = sprites.byName.find(icon);
    if (it != sprites.byName.end()) return &it->second;
    std::string base = icon.size() > 4 ? icon.substr(0, icon.size() - 4) : icon;
    Image& img = sprites.byName[icon];
    img.load(assetPath("sprites/" + base + ".rgba"));
    return &img;
}

void loadSprites()
{
    if (sprites.loaded) return;
    sprites.loaded = true;
    sprites.face.load(assetPath("sprites/face.rgba"));
    sprites.faceNeutral.load(assetPath("sprites/face_neutral.rgba"));
    sprites.faceHappy.load(assetPath("sprites/face_happy.rgba"));
    sprites.dirt.load(assetPath("sprites/dirt.rgba"));
    sprites.grass.load(assetPath("sprites/grass.rgba"));
    // Spritesheet: 16x16 cells, row by row, skipping fully transparent ones
    const Image& f = sprites.face;
    for (int row = 0; row < f.h / 16; row++)
        for (int col = 0; col < f.w / 16; col++)
            if (!frameEmpty(f, col * 16, row * 16, 16, 16)) sprites.faceFrames.push_back({col * 16, row * 16, 16, 16});
}

long long randomSeed()
{
    uint64_t t = nowMicros() * 6364136223846793005ull + 1442695040888963407ull;
    return (long long)(t >> 17);
}
}  // namespace

// ------------------------------------------------------------------ Entity

void Entity::updateAnimation(double dt)
{
    size_t count = !iconFrames.empty() ? iconFrames.size() : sheetFrames.size();
    if (count == 0) return;
    frameTimer += dt;
    if (frameTimer >= frameSpeed) {
        frameTimer = 0;
        frameIndex = (frameIndex + 1) % (int)count;
    }
}

void Entity::draw(Canvas& c, double camX, double camY, double sx, double sy) const
{
    // drawPixmap(int(x - camera.x), int(y - camera.y), width, height, pixmap)
    int lx = (int)(x - camX), ly = (int)(y - camY);
    int x0 = (int)std::floor(lx * sx), y0 = (int)std::floor(ly * sy);
    int x1 = (int)std::floor((lx + width) * sx), y1 = (int)std::floor((ly + height) * sy);
    if (!iconFrames.empty()) {
        const Image* img = iconFrames[(size_t)frameIndex % iconFrames.size()];
        if (img) c.blitRect(*img, 0, 0, img->w, img->h, x0, y0, x1, y1);
    } else if (!sheetFrames.empty() && image) {
        const FrameRect& r = sheetFrames[(size_t)frameIndex % sheetFrames.size()];
        c.blitRect(*image, r.x, r.y, r.w, r.h, x0, y0, x1, y1);
    } else if (image) {
        c.blitRect(*image, 0, 0, image->w, image->h, x0, y0, x1, y1);
    }
}

// ------------------------------------------------------------------ Terrain

int Terrain::chunkHeight(int chunkX) const
{
    auto it = heights.find(chunkX);
    if (it != heights.end()) return it->second;
    int h = (int)PyRandom(chunkX).randint(1, 6);
    heights[chunkX] = h;
    return h;
}

int Terrain::worldToChunk(double x) const { return (int)std::floor(x / CHUNK_WORLD_WIDTH); }

double Terrain::getSurfaceY(double worldX) const
{
    // world_x = int(world_x): truncate toward zero first, then floor-divide into chunks.
    // Every column of a chunk has the chunk's height, loaded or not.
    long long wx = (long long)worldX;
    return (double)chunkHeight(worldToChunk((double)wx)) * TILE_SIZE;
}

void Terrain::checkCollision(Body& e) const
{
    e.isOnGround = false;
    e.previousX = e.x;
    e.previousY = e.y;

    // 1. Y axis: ground under the entity's centre
    double surfaceY = getSurfaceY(e.x + e.width / 2.0);
    if (e.y + e.height >= surfaceY) {
        e.y = surfaceY - e.height;
        e.velocityY = std::min(e.velocityY, 0.0);
        e.isOnGround = true;
    }

    // 2. X axis: walls
    if (e.velocityX != 0) {
        int step = e.velocityX > 0 ? 1 : -1;
        double nextX = e.x + e.velocityX;
        double sampleYs[3] = {e.y + 1, e.y + e.height / 2.0, e.y + e.height - 1};
        auto blocked = [&](double x) {
            for (double y : sampleYs) if (isSolidAt(x, y)) return true;
            return false;
        };
        if (blocked(nextX + (step > 0 ? e.width : 0))) {
            for (int guard = 0; guard < 100000 && !blocked(e.x + step + (step > 0 ? e.width : 0)); guard++)
                e.x += step;
            e.velocityX = 0;
        }
    }
}

void Terrain::draw(Canvas& c, double camX, double camY, double sx, double sy, double playerX) const
{
    int playerChunk = worldToChunk(playerX);
    for (int chunkX = playerChunk - RENDER_DISTANCE; chunkX <= playerChunk + RENDER_DISTANCE; chunkX++) {
        if (!loaded.count(chunkX)) continue;
        double surfaceY = (double)chunkHeight(chunkX) * TILE_SIZE;
        for (int i = 0; i < CHUNK_SIZE; i++) {
            double worldX = (double)chunkX * CHUNK_WORLD_WIDTH + i * TILE_SIZE;
            int lx = (int)(worldX - camX), ly = (int)(surfaceY - camY);
            int x0 = (int)std::floor(lx * sx), x1 = (int)std::floor((lx + TILE_SIZE) * sx);
            if (x1 < 0 || x0 >= c.w) continue;
            int fillHeight = (int)(WORLD_HEIGHT * TILE_SIZE - surfaceY);
            // Dirt brush, its pattern starting at the surface tile
            for (int ty = 0; ty < fillHeight; ty += TILE_SIZE) {
                int th = std::min(TILE_SIZE, fillHeight - ty);
                int y0 = (int)std::floor((ly + ty) * sy), y1 = (int)std::floor((ly + ty + th) * sy);
                if (y1 < 0 || y0 >= c.h) continue;
                int srcH = sprites.dirt.h * th / TILE_SIZE;
                c.blitRect(sprites.dirt, 0, 0, sprites.dirt.w, std::max(1, srcH), x0, y0, x1, y1);
            }
            // Separate texture for the top tile (surface)
            int y0 = (int)std::floor(ly * sy), y1 = (int)std::floor((ly + TILE_SIZE) * sy);
            c.blitRect(sprites.grass, 0, 0, sprites.grass.w, sprites.grass.h, x0, y0, x1, y1);
        }
    }
}

// ------------------------------------------------------------------ Game

Game::Game(long long seed, int vw, int vh, int fps, bool dbg, const std::map<std::string, std::string>& binds)
    : targetFps(fps > 0 ? fps : 60), viewW(vw), viewH(vh), debug(dbg), bindings(binds),
      rng(seed >= 0 ? seed : randomSeed()), lastTime(nowMicros())
{
    loadSprites();
    setView(vw, vh);
    applyBindings();

    playerEntity = buildPlayerEntity("local_player");

    // Spread multiplayer spawns out by player slot (p1..p4) so nobody starts inside someone else
    spawnX = 50;
    if (seed >= 0 && lobby.localId.size() >= 2) {
        int slot = atoi(lobby.localId.c_str() + 1) - 1;
        spawnX = 50 + slot * SPAWN_SPACING;
    }
    player.x = spawnX;

    initWorld();
    resolveSpawnPosition();
    setupEntities();
    lobby.game = this;
}

Game::~Game()
{
    if (lobby.game == this) lobby.game = nullptr;
}

Entity* Game::buildPlayerEntity(const std::string& type)
{
    auto e = std::make_unique<Entity>();
    e->type = type;
    e->x = player.x;
    e->y = player.y;
    e->width = player.width;
    e->height = player.height;
    e->mass = 0.8;
    e->frameSpeed = PLAYER_FRAME_SPEED;
    if (type == "local_player") {
        // face.png spritesheet, frames [0, 2]
        e->image = &sprites.face;
        for (int i : {0, 2})
            if (i < (int)sprites.faceFrames.size()) e->sheetFrames.push_back(sprites.faceFrames[(size_t)i]);
    } else {
        e->iconFrames = {&sprites.faceNeutral, &sprites.faceHappy};
    }
    Entity* raw = e.get();
    entities.push_back(std::move(e));
    return raw;
}

void Game::setView(int w, int h)
{
    if (w < 320 || h < 240) { w = 1280; h = 720; }
    bool fontsChanged = scaleY != (double)SCREEN_H / h || !tagFont.face;
    viewW = w;
    viewH = h;
    scaleX = (double)SCREEN_W / viewW;
    scaleY = (double)SCREEN_H / viewH;
    background.clear();
    if (fontsChanged) {
        tagFont.~Font();
        new (&tagFont) Font();
        overlayFont.~Font();
        new (&overlayFont) Font();
        // Bold 10 pt (about 13 px) name tags and 12 px overlay labels, scaled with the world
        tagFont.load(assetPath("fonts/NotoSans-Bold.ttf"), std::max(8, (int)std::lround(13 * scaleY)));
        overlayFont.load(assetPath("fonts/NotoSans-Regular.ttf"), std::max(8, (int)std::lround(12 * scaleY)));
    }
}

void Game::applyBindings()
{
    auto get = [&](const char* action, int fallback) {
        auto it = bindings.find(action);
        int b = it == bindings.end() ? -1 : buttonFromName(it->second);
        return b >= 0 ? b : fallback;
    };
    bindJump = get("jump", BTN_CROSS);
    bindLeft = get("move_left", BTN_LEFT);
    bindRight = get("move_right", BTN_RIGHT);
    bindPause = get("pause", BTN_OPTIONS);
}

bool Game::pausePressed(const InputState& in) const
{
    return in.wasPressed(BTN_OPTIONS) || in.wasPressed(bindPause);
}

void Game::initWorld()
{
    int playerChunk = terrain.worldToChunk(player.x);
    if (loadedChunkCenter == playerChunk) return;
    loadedChunkCenter = playerChunk;
    for (int cx = playerChunk - Terrain::RENDER_DISTANCE; cx <= playerChunk + Terrain::RENDER_DISTANCE; cx++)
        terrain.addChunk(cx);
}

void Game::resolveSpawnPosition()
{
    double x = player.x;
    for (int y = -200; y < 200; y++) {
        if (terrain.isSolidAt(x, y)) {
            player.y = terrain.getSurfaceY(x) - player.height;
            player.isOnGround = false;
            return;
        }
    }
}

void Game::setupEntities()
{
    std::string index;
    readFile(assetPath("config/entity/index.txt"), index);
    size_t p = 0;
    while (p < index.size()) {
        size_t end = index.find('\n', p);
        if (end == std::string::npos) end = index.size();
        std::string file = index.substr(p, end - p);
        p = end + 1;
        if (file.empty()) continue;
        Json data = loadJsonFile(assetPath("config/entity/" + file));
        if (!data.isObject()) continue;

        int quantity = (int)data.getNumber("quantity", 1);
        const Json* rx = data.get("spawn_range_x");
        const Json* ry = data.get("spawn_range_y");
        long long x0 = 0, x1 = 5000;
        if (rx && rx->isArray() && rx->arr.size() >= 2) { x0 = (long long)rx->arr[0].num; x1 = (long long)rx->arr[1].num; }
        const Json* props = data.get("properties");
        double mass = props ? props->getNumber("mass", 1.0) : 1.0;
        const Image* icon = spriteFor(data.getString("icon", "egg.png"));

        for (int i = 0; i < quantity; i++) {
            long long randomX = rng.randint(x0, x1);
            long long randomY = 0;
            if (!ry) randomY = rng.randint(0, 5000);  // default [0, 5000]
            else if (ry->isNumber()) randomY = (long long)ry->num;
            else if (ry->isArray() && ry->arr.size() == 1) randomY = (long long)ry->arr[0].num;
            else if (ry->isArray() && ry->arr.size() >= 2) randomY = rng.randint((long long)ry->arr[0].num, (long long)ry->arr[1].num);

            auto e = std::make_unique<Entity>();
            e->x = (double)randomX;
            e->y = (double)randomY;
            e->width = 64;
            e->height = 64;
            e->mass = mass;
            e->image = icon;  // "animated": false -> static image
            entities.push_back(std::move(e));
        }
    }
}

void Game::applyPhysics(Body& e, double dtScale)
{
    e.previousX = e.x;
    e.previousY = e.y;
    if (!e.isOnGround) {
        e.velocityY += GRAVITY * e.mass * dtScale;
        e.velocityY = std::min(e.velocityY, 15.0);
    }
    e.y += e.velocityY * dtScale;
}

bool Game::shouldSimulate(const Entity& e) const
{
    double sx = e.x - camX, sy = e.y - camY;
    const double margin = 200;
    bool onScreen = -margin <= sx && sx <= viewW + margin && -margin <= sy && sy <= viewH + margin;
    return onScreen || std::fabs(e.x - player.x) < 1500;
}

void Game::handleMovement(double dt, const InputState& in)
{
    double dtScale = dt * 60;

    // Buttons held since the menu don't count until released
    ignoredController &= in.held;
    uint32_t held = in.held & ~ignoredController;
    auto isHeld = [&](int b) { return (held >> b) & 1u; };

    bool jumping = isHeld(bindJump);
    bool left = isHeld(bindLeft) || isHeld(BTN_LEFT) || isHeld(BTN_STICK_LEFT);
    bool right = isHeld(bindRight) || isHeld(BTN_RIGHT) || isHeld(BTN_STICK_RIGHT);
    bool running = isHeld(BTN_SQUARE) || isHeld(BTN_R1) || isHeld(BTN_R2);

    if (jumping && player.isOnGround) {
        player.velocityY = JUMP_VELOCITY;
        player.isOnGround = false;
    }

    player.isOnGround = false;
    for (auto& e : entities) e->isOnGround = false;
    player.velocityX = 0;

    if (left) { player.facingRight = false; player.velocityX -= player.speed; }
    if (right) { player.facingRight = true; player.velocityX += player.speed; }

    applyPhysics(player, dtScale);
    terrain.checkCollision(player);
    player.x += player.velocityX * dtScale;
    terrain.checkCollision(player);

    initWorld();

    for (auto& e : entities) {
        if (e->type == "local_player" || e->type == "remote_player" || !shouldSimulate(*e)) continue;
        applyPhysics(*e, dtScale);
        terrain.checkCollision(*e);
    }

    player.speed = running ? 10 : 5;
}

void Game::updateRemotePlayers(double dt)
{
    // Ease toward the latest network position so movement stays smooth between packets
    double blend = std::min(1.0, 20.0 * dt);
    for (auto& kv : remotePlayers) {
        auto t = remoteTargets.find(kv.first);
        if (t == remoteTargets.end()) continue;
        kv.second.x += (t->second.first - kv.second.x) * blend;
        kv.second.y += (t->second.second - kv.second.y) * blend;
    }
}

void Game::updateCamera(double dt)
{
    double targetX = player.x - viewW / 2.0 + player.width / 2.0;
    double targetY = player.y - viewH / 2.0 + player.height / 2.0;
    double smooth = std::min(1.0, 10.0 * dt);
    camX += (targetX - camX) * smooth;
    camY += (targetY - camY) * smooth;
}

void Game::tick(const InputState& in)
{
    uint64_t now = nowMicros();
    double dt = (double)(now - lastTime) / 1e6;
    lastTime = now;
    dt = std::min(dt, 0.033);
    actualFps = dt > 0 ? 1.0 / dt : targetFps;
    latencyMs = dt * 1000;

    if (isPaused) return;

    if (in.wasPressed(BTN_TOUCHPAD)) respawn();  // the R key on PC
    handleMovement(dt, in);
    for (auto& e : entities) e->updateAnimation(dt);
    updateRemotePlayers(dt);
    updateCamera(dt);
}

void Game::respawn()
{
    player.x = spawnX;
    player.y = 300;
    player.velocityX = 0;
    player.velocityY = 0;
    resolveSpawnPosition();
}

void Game::pause()
{
    isPaused = true;
}

void Game::resume(const InputState& in, const std::map<std::string, std::string>& binds, int fps)
{
    isPaused = false;
    lastTime = nowMicros();  // avoid a big time step after the pause
    ignoredController = in.held;
    bindings = binds;  // reload bindings and settings in case they changed in the menu
    applyBindings();
    if (fps > 0) targetFps = fps;
}

void Game::sendPosition()
{
    Json msg = Json::object();
    msg.set("type", Json::string("pos"));
    msg.set("x", Json::number(player.x));
    msg.set("y", Json::number(player.y));
    msg.set("vx", Json::number(player.velocityX));
    msg.set("vy", Json::number(player.velocityY));
    lobby.send(msg);
}

void Game::setRemotePlayer(const std::string& id, double x, double y)
{
    if (!remotePlayers.count(id)) {
        Body p;
        p.x = x;  // first update: appear in place instead of sliding in
        p.y = y;
        remotePlayers[id] = p;
    }
    remoteTargets[id] = {x, y};
}

void Game::removeRemotePlayer(const std::string& id)
{
    remotePlayers.erase(id);
    remoteTargets.erase(id);
    auto it = remoteEntities.find(id);
    if (it == remoteEntities.end()) return;
    Entity* e = it->second;
    remoteEntities.erase(it);
    entities.erase(std::remove_if(entities.begin(), entities.end(),
                                  [e](const std::unique_ptr<Entity>& p) { return p.get() == e; }),
                   entities.end());
}

std::vector<std::string> Game::remotePlayerIds() const
{
    std::vector<std::string> ids;
    for (auto& kv : remotePlayers) ids.push_back(kv.first);
    return ids;
}

// ------------------------------------------------------------------ drawing

void Game::drawBackground(Canvas& c)
{
    // QLinearGradient(0, 0, width, height) made while the widget still had its minimum size
    // (600x400), #1e1e1e -> #000080, padded beyond: mostly navy on a big window.
    uint32_t format = (uint32_t)c.rs | (uint32_t)c.gs << 8 | (uint32_t)c.bs << 16;
    if (background.size() != (size_t)c.w * c.h || backgroundFormat != format) {
        background.resize((size_t)c.w * c.h);
        backgroundFormat = format;
        const double gx = 600, gy = 400, len2 = gx * gx + gy * gy;
        for (int y = 0; y < c.h; y++) {
            double ly = (y + 0.5) / scaleY;
            for (int x = 0; x < c.w; x++) {
                double lx = (x + 0.5) / scaleX;
                double t = std::max(0.0, std::min(1.0, (lx * gx + ly * gy) / len2));
                int r = (int)std::lround(0x1e * (1 - t));
                int g = r;
                int b = (int)std::lround(0x1e * (1 - t) + 0x80 * t);
                background[(size_t)y * c.w + x] = c.pack((uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b);
            }
        }
    }
    for (int y = 0; y < c.h; y++)
        memcpy(c.px + (size_t)y * c.pitch, background.data() + (size_t)y * c.w, (size_t)c.w * 4);
}

void Game::drawNameTags(Canvas& c)
{
    if (remotePlayers.empty() && !lobby.inLobby()) return;  // single player: no tags

    std::vector<std::pair<const Body*, std::string>> tags;
    tags.push_back({&player, lobby.username});
    for (auto& kv : remotePlayers) tags.push_back({&kv.second, lobby.nameFor(kv.first)});

    for (auto& tag : tags) {
        const Body& p = *tag.first;
        int x = (int)(p.x - camX), y = (int)(p.y - camY);
        // QRect(x - 60, y - 24, width + 120, 20), text centred
        double cx = (x - 60 + (p.width + 120) / 2.0) * scaleX;
        double cy = (y - 24 + 10) * scaleY;
        int tw = tagFont.width(tag.second);
        int tx = (int)(cx - tw / 2.0), ty = (int)(cy - tagFont.height / 2.0);
        int off = std::max(1, (int)std::lround(scaleX));
        // shadow (0, 0, 0, 180), then white text
        Canvas& cc = c;
        tagFont.draw(cc, tx + off, ty + off, tag.second, 0x000000);
        tagFont.draw(cc, tx, ty, tag.second, 0xffffff);
    }
}

void Game::draw(Canvas& c)
{
    drawBackground(c);
    terrain.draw(c, camX, camY, scaleX, scaleY, player.x);

    // Make sure every player has a sprite, and keep sprites on their players
    for (auto& kv : remotePlayers) {
        if (!remoteEntities.count(kv.first)) remoteEntities[kv.first] = buildPlayerEntity("remote_player");
        Entity* e = remoteEntities[kv.first];
        e->x = kv.second.x;
        e->y = kv.second.y;
    }
    playerEntity->x = player.x;
    playerEntity->y = player.y;

    for (auto& e : entities) e->draw(c, camX, camY, scaleX, scaleY);

    drawNameTags(c);

    if (debug) {
        std::string fps = Text::get("fps") + ": " + std::to_string((int)actualFps);
        std::string latency = Text::get("latency") + ": " + std::to_string((int)latencyMs) + " ms";
        overlayFont.draw(c, (int)(10 * scaleX), (int)(10 * scaleY), fps, 0xffffff);
        overlayFont.draw(c, (int)(10 * scaleX), (int)(30 * scaleY), latency, 0xffffff);
    }
}
