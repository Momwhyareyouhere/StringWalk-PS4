#pragma once
// The game screen: a port of gui/gameWidget.py with utility/graphics/Terrain.py,
// Camera.py and utility/object/Entity.py / Player.py.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "gfx.h"
#include "input.h"
#include "lobby.h"
#include "pyrandom.h"

struct Body {  // Player dataclass + the physics fields of Entity
    double x = 50, y = 300;
    int width = 50, height = 50;
    double speed = 5;
    double velocityX = 0, velocityY = 0;
    double previousX = 0, previousY = 0;
    bool isOnGround = true;
    double mass = 1.0;
    bool facingRight = true;
};

struct FrameRect { int x, y, w, h; };

struct Entity : Body {
    std::string type;                 // "local_player", "remote_player" or "" (world object)
    const Image* image = nullptr;     // static image or spritesheet
    std::vector<const Image*> iconFrames;  // "frames" animation (one image per frame)
    std::vector<FrameRect> sheetFrames;    // "spritesheet" animation
    int frameIndex = 0;
    double frameTimer = 0, frameSpeed = 0.1;

    void updateAnimation(double dt);
    void draw(Canvas& c, double camX, double camY, double scaleX, double scaleY) const;
};

class Terrain {
public:
    static const int CHUNK_SIZE = 16, TILE_SIZE = 64, WORLD_HEIGHT = 20, RENDER_DISTANCE = 2;
    static const int CHUNK_WORLD_WIDTH = CHUNK_SIZE * TILE_SIZE;

    int worldToChunk(double x) const;
    double getSurfaceY(double worldX) const;
    bool isSolidAt(double x, double y) const { return y >= getSurfaceY(x); }
    void addChunk(int chunkX) { loaded[chunkX] = true; }
    void checkCollision(Body& e) const;
    void draw(Canvas& c, double camX, double camY, double sx, double sy, double playerX) const;

private:
    std::map<int, bool> loaded;
    mutable std::map<int, int> heights;
    int chunkHeight(int chunkX) const;  // random.Random(chunk_x).randint(1, 6)
};

class Game : public LobbyGame {
public:
    // seed < 0: single player (random world objects); otherwise the lobby's shared seed
    Game(long long seed, int viewW, int viewH, int targetFps, bool debug,
         const std::map<std::string, std::string>& bindings);
    ~Game() override;

    bool isPaused = false;
    int targetFps = 60;

    void tick(const InputState& in);
    void draw(Canvas& c);
    void pause();
    void resume(const InputState& in, const std::map<std::string, std::string>& bindings, int fps);
    void respawn();
    void setView(int w, int h);  // the "resolution" setting: how much of the world is visible
    bool pausePressed(const InputState& in) const;
    void sendPosition();

    // LobbyGame
    void setRemotePlayer(const std::string& id, double x, double y) override;
    void removeRemotePlayer(const std::string& id) override;
    std::vector<std::string> remotePlayerIds() const override;

private:
    int viewW, viewH;
    double scaleX = 0, scaleY = 0;
    bool debug;
    std::map<std::string, std::string> bindings;
    int bindJump = BTN_CROSS, bindLeft = BTN_LEFT, bindRight = BTN_RIGHT, bindPause = BTN_OPTIONS;
    uint32_t ignoredController = 0;  // buttons still held from the menu (e.g. Cross on "Resume")

    Body player;
    double spawnX = 50;
    std::vector<std::unique_ptr<Entity>> entities;
    Entity* playerEntity = nullptr;
    std::map<std::string, Body> remotePlayers;
    std::map<std::string, std::pair<double, double>> remoteTargets;
    std::map<std::string, Entity*> remoteEntities;
    Terrain terrain;
    int loadedChunkCenter = 0x7fffffff;
    double camX = 0, camY = 0;
    PyRandom rng;
    uint64_t lastTime;
    double actualFps = 60, latencyMs = 0;

    std::vector<uint32_t> background;  // pre-rendered gradient in screen pixel format
    uint32_t backgroundFormat = 0;
    Font tagFont, overlayFont;

    void applyBindings();
    void initWorld();
    void resolveSpawnPosition();
    void setupEntities();
    void handleMovement(double dt, const InputState& in);
    void applyPhysics(Body& e, double dtScale);
    bool shouldSimulate(const Entity& e) const;
    void updateRemotePlayers(double dt);
    void updateCamera(double dt);
    void drawBackground(Canvas& c);
    void drawNameTags(Canvas& c);
    Entity* buildPlayerEntity(const std::string& type);
};
