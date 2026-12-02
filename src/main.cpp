// Predictive Input Buffer - all-gamemode press/release buffer for Geode 6 / GD 2.2091
//
// When you press or release, the mod simulates the player a short time ahead.
// If acting right now leads to a crash but acting 1-2 frames later does not,
// the input is held back by the smallest delay that is safe.
//
// The physics below are approximations of GD's, tuned for short look-aheads.
// They are good enough to compare "now" against "a few ticks later", not to
// replay a level exactly.
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr float TICK = 1.f / 240.f;     // GD 2.2 physics step
    constexpr int TICKS_PER_FRAME = 4;      // one 60 FPS frame
    constexpr float GAP = 0.01f;            // keeps snapped hitboxes off surfaces

    enum class Mode { Cube, Ship, Ball, Ufo, Wave, Robot, Spider, Swing };

    Mode getMode(PlayerObject* p) {
        if (p->m_isShip) return Mode::Ship;
        if (p->m_isBird) return Mode::Ufo;
        if (p->m_isBall) return Mode::Ball;
        if (p->m_isDart) return Mode::Wave;
        if (p->m_isRobot) return Mode::Robot;
        if (p->m_isSpider) return Mode::Spider;
        if (p->m_isSwing) return Mode::Swing;
        return Mode::Cube;
    }

    char const* modeSetting(Mode m) {
        switch (m) {
            case Mode::Cube: return "mode-cube";
            case Mode::Ship: return "mode-ship";
            case Mode::Ball: return "mode-ball";
            case Mode::Ufo: return "mode-ufo";
            case Mode::Wave: return "mode-wave";
            case Mode::Robot: return "mode-robot";
            case Mode::Spider: return "mode-spider";
            case Mode::Swing: return "mode-swing";
        }
        return "mode-cube";
    }

    char const* modeName(Mode m) {
        switch (m) {
            case Mode::Cube: return "cube";
            case Mode::Ship: return "ship";
            case Mode::Ball: return "ball";
            case Mode::Ufo: return "ufo";
            case Mode::Wave: return "wave";
            case Mode::Robot: return "robot";
            case Mode::Spider: return "spider";
            case Mode::Swing: return "swing";
        }
        return "?";
    }

    bool getBool(char const* key) { return Mod::get()->getSettingValue<bool>(key); }
    int getInt(char const* key) { return static_cast<int>(Mod::get()->getSettingValue<int64_t>(key)); }

    // Modes where a click starts an arc that plays out over many ticks.
    bool isArcMode(Mode m) { return m != Mode::Ship && m != Mode::Wave; }

    // Modes that die when their head hits the underside of a block.
    bool diesOnHeadHit(Mode m) {
        return m == Mode::Cube || m == Mode::Robot || m == Mode::Ball || m == Mode::Spider;
    }

    // Modes that act again on landing while the button is still held.
    bool repeatsWhileHeld(Mode m) {
        return m == Mode::Cube || m == Mode::Robot || m == Mode::Ball || m == Mode::Spider;
    }

    // Approximate GD physics in units/second and units/second^2.
    struct Physics {
        float gravity = 3450.f;
        float jump = 670.f;
        float terminal = 900.f;
        float shipUp = 1400.f;
        float shipDown = 1150.f;
        float shipMaxUp = 430.f;
        float shipMaxDown = 380.f;
    };

    Physics physicsFor(Mode m, bool mini, float gravityMod) {
        Physics ph;
        switch (m) {
            case Mode::Cube:   ph.gravity = 3450.f; ph.jump = mini ? 560.f : 670.f; ph.terminal = 900.f; break;
            case Mode::Robot:  ph.gravity = 3450.f; ph.jump = mini ? 440.f : 520.f; ph.terminal = 900.f; break;
            case Mode::Ufo:    ph.gravity = 2050.f; ph.jump = mini ? 360.f : 430.f; ph.terminal = 600.f; break;
            case Mode::Ball:   ph.gravity = 2070.f; ph.terminal = 900.f; break;
            case Mode::Swing:  ph.gravity = 1720.f; ph.terminal = 540.f; break;
            case Mode::Spider: ph.gravity = 3450.f; ph.terminal = 900.f; break;
            case Mode::Ship:
                if (mini) { ph.shipUp *= 1.15f; ph.shipDown *= 1.15f; }
                break;
            case Mode::Wave: break;
        }
        if (gravityMod > 0.1f && gravityMod < 5.f) {
            ph.gravity *= gravityMod;
            ph.shipUp *= gravityMod;
            ph.shipDown *= gravityMod;
        }
        return ph;
    }

    struct World {
        std::vector<CCRect> hazards;
        std::vector<CCRect> solids;
    };

    bool hitsAny(std::vector<CCRect> const& rects, CCRect const& box) {
        for (auto const& r : rects) {
            if (box.intersectsRect(r)) return true;
        }
        return false;
    }

    struct Sim {
        Mode mode;
        Physics ph;
        float hw, hh;        // half hitbox size
        float x, y, vx, vy;  // absolute world units
        float dir;           // +1 = normal gravity, -1 = flipped
        float waveSpeed;
        bool held;
        bool grounded;
        float boost = 0.f;   // robot hold boost time left

        CCRect box(float px, float py) const { return CCRect(px - hw, py - hh, hw * 2.f, hh * 2.f); }

        // Is there ground right under the player (relative to gravity)?
        bool supported(World const& w) const {
            CCRect probe = box(x, y - dir * 1.f);
            return hitsAny(w.solids, probe);
        }

        void spiderTeleport(World const& w) {
            dir = -dir;
            CCRect cur = box(x, y);
            float bestY = 0.f;
            bool found = false;
            for (auto const& r : w.solids) {
                if (r.getMaxX() < cur.getMinX() || r.getMinX() > cur.getMaxX()) continue;
                if (dir > 0.f) {   // now falling down: look for tops below us
                    if (r.getMaxY() > cur.getMinY() + GAP) continue;
                    float ny = r.getMaxY() + hh + GAP;
                    if (!found || ny > bestY) { bestY = ny; found = true; }
                } else {           // now falling up: look for bottoms above us
                    if (r.getMinY() < cur.getMaxY() - GAP) continue;
                    float ny = r.getMinY() - hh - GAP;
                    if (!found || ny < bestY) { bestY = ny; found = true; }
                }
            }
            vy = 0.f;
            if (found) { y = bestY; grounded = true; }
            else grounded = false;
        }

        void press(World const& w) {
            switch (mode) {
                case Mode::Cube:
                    if (grounded) { vy = dir * ph.jump; grounded = false; }
                    break;
                case Mode::Robot:
                    if (grounded) { vy = dir * ph.jump; grounded = false; boost = 0.25f; }
                    break;
                case Mode::Ufo:
                    vy = dir * ph.jump; grounded = false;
                    break;
                case Mode::Ball:
                    if (grounded) { dir = -dir; vy = 0.f; grounded = false; }
                    break;
                case Mode::Swing:
                    dir = -dir; vy *= 0.8f; grounded = false;
                    break;
                case Mode::Spider:
                    if (grounded) spiderTeleport(w);
                    break;
                case Mode::Ship:
                case Mode::Wave:
                    break; // driven by the held state
            }
        }

        void release() {
            if (mode == Mode::Robot) boost = 0.f;
        }

        void updateVelocity() {
            switch (mode) {
                case Mode::Wave:
                    vy = (held ? 1.f : -1.f) * dir * waveSpeed;
                    if (grounded && !held) vy = 0.f;
                    break;
                case Mode::Ship: {
                    float rel = vy * dir + (held ? ph.shipUp : -ph.shipDown) * TICK;
                    rel = std::clamp(rel, -ph.shipMaxDown, ph.shipMaxUp);
                    if (grounded && rel < 0.f) rel = 0.f;
                    vy = rel * dir;
                    break;
                }
                default: {
                    float g = ph.gravity;
                    if (mode == Mode::Robot && held && boost > 0.f) g *= 0.25f;
                    boost = std::max(0.f, boost - TICK);
                    float rel = vy * dir - g * TICK;
                    rel = std::max(rel, -ph.terminal);
                    if (grounded && rel < 0.f) rel = 0.f;
                    vy = rel * dir;
                    break;
                }
            }
        }

        // Returns true if this tick kills the player.
        bool step(World const& w) {
            if (held && grounded && repeatsWhileHeld(mode)) press(w);
            updateVelocity();

            // horizontal move: any hazard or block side is a crash
            x += vx * TICK;
            CCRect bx = box(x, y);
            if (hitsAny(w.hazards, bx) || hitsAny(w.solids, bx)) return true;
            if (grounded && !supported(w)) grounded = false;

            // vertical move
            float ny = y + vy * TICK;
            CCRect by = box(x, ny);
            if (hitsAny(w.hazards, by)) return true;

            bool towardGround = vy * dir < 0.f;
            bool hitSolid = false;
            float snap = ny;
            for (auto const& r : w.solids) {
                if (!by.intersectsRect(r)) continue;
                hitSolid = true;
                bool landOnTop = (vy < 0.f);   // moving down in world space
                float target = landOnTop ? r.getMaxY() + hh + GAP : r.getMinY() - hh - GAP;
                snap = landOnTop ? std::max(snap, target) : std::min(snap, target);
            }
            if (hitSolid) {
                if (!towardGround && diesOnHeadHit(mode)) return true;
                y = snap;
                vy = 0.f;
                if (towardGround) grounded = true;
            } else {
                y = ny;
            }
            return false;
        }
    };
}

class $modify(PBLayer, GJBaseGameLayer) {
    struct Pending {
        bool down;
        int button;
        bool isPlayer1;
        float timeLeft;
    };
    struct Fields {
        std::vector<Pending> pending;
        bool replaying = false;
        CCPoint lastPos[2];
        CCPoint vel[2];
        bool velValid[2] = { false, false };
        bool lastValid[2] = { false, false };
    };

    void resetTracking() {
        auto f = m_fields.self();
        f->pending.clear();
        for (int i = 0; i < 2; ++i) { f->velValid[i] = false; f->lastValid[i] = false; }
    }

    World buildWorld(PlayerObject* player, Sim const& base, int ticks, bool withFloor) {
        World w;
        float reach = std::abs(base.vx) * ticks * TICK + 120.f;
        float minX = base.x - 120.f, maxX = base.x + reach;
        if (base.vx < 0.f) { minX = base.x - reach; maxX = base.x + 120.f; }
        float minY = base.y - 700.f, maxY = base.y + 700.f;

        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            if (!obj || obj->m_isDisabled) continue;
            auto type = obj->m_objectType;
            bool hazard = type == GameObjectType::Hazard;
            bool solid = type == GameObjectType::Solid;
            if (!hazard && !solid) continue;
            CCRect r = obj->getObjectRect();
            if (r.getMaxX() < minX || r.getMinX() > maxX) continue;
            if (r.getMaxY() < minY || r.getMinY() > maxY) continue;
            (hazard ? w.hazards : w.solids).push_back(r);
        }

        // Standing on the level floor/ceiling (not on a block): add it as a long block.
        if (withFloor) {
            float edge = base.dir > 0.f ? base.y - base.hh : base.y + base.hh;
            CCRect floor = base.dir > 0.f
                ? CCRect(minX - 1000.f, edge - 1000.f - GAP, (maxX - minX) + 2000.f, 1000.f)
                : CCRect(minX - 1000.f, edge + GAP, (maxX - minX) + 2000.f, 1000.f);
            w.solids.push_back(floor);
        }
        return w;
    }

    Sim makeSim(PlayerObject* player, Mode mode, bool heldBefore) {
        auto f = m_fields.self();
        int idx = player == m_player1 ? 0 : 1;
        bool mini = player->m_vehicleSize < 1.f;

        Sim s{};
        s.mode = mode;
        s.ph = physicsFor(mode, mini, player->m_gravityMod);

        CCRect hb = player->getObjectRect();
        float size = 30.f * player->m_vehicleSize;
        s.hw = hb.size.width > 1.f ? hb.size.width / 2.f : size / 2.f;
        s.hh = hb.size.height > 1.f ? hb.size.height / 2.f : size / 2.f;

        CCPoint pos = player->getPosition();
        s.x = pos.x;
        s.y = pos.y;

        float fallbackVx = (player->m_playerSpeed / 0.9f) * 311.58f * (player->m_isGoingLeft ? -1.f : 1.f);
        if (f->velValid[idx] && std::abs(f->vel[idx].x) > 1.f) {
            s.vx = f->vel[idx].x;
            s.vy = f->vel[idx].y;
        } else {
            s.vx = fallbackVx;
            s.vy = 0.f;
        }

        s.dir = player->m_isUpsideDown ? -1.f : 1.f;
        s.waveSpeed = std::abs(s.vx) * (mini ? 2.f : 1.f);
        s.held = heldBefore;
        s.grounded = player->m_isOnGround;
        if (s.grounded) s.vy = 0.f;
        return s;
    }

    bool wouldCrash(Sim s, World const& w, bool down, int delay, int look) {
        int total = delay + look;
        for (int t = 0; t < total; ++t) {
            if (t == delay) {
                s.held = down;
                if (down) s.press(w);
                else s.release();
            }
            if (s.step(w)) return true;
        }
        return false;
    }

    bool shouldSkip(PlayerObject* player, Mode mode, bool down) {
        if (!player || player->m_isDead || player->m_isHidden) return true;
        if (m_isPlatformer || player->m_isPlatformer) return true;
        if (player->m_isSideways || player->m_isOnSlope || player->m_isDashing || player->m_isLocked) return true;
        if (!getBool(modeSetting(mode))) return true;
        // Never hold back a press that could be hitting an orb.
        if (down && (player->m_touchedRing ||
            (player->m_touchingRings && player->m_touchingRings->count() > 0))) return true;
        // Releases only change the outcome in these modes.
        if (!down && mode != Mode::Ship && mode != Mode::Wave && mode != Mode::Robot) return true;
        return false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto f = m_fields.self();
        if (f->replaying || button != 1 || !getBool("enabled")) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        // Keep inputs in order if earlier ones are still waiting.
        if (!f->pending.empty()) {
            float last = 0.f;
            for (auto& p : f->pending) last = std::max(last, p.timeLeft);
            f->pending.push_back({ down, button, isPlayer1, last + TICK });
            return;
        }

        PlayerObject* player = isPlayer1 ? m_player1 : m_player2;
        // In 2-player-off dual mode one button drives both; buffer on player 1.
        if (!player) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }
        Mode mode = getMode(player);
        if (shouldSkip(player, mode, down)) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        int look = isArcMode(mode) ? getInt("lookahead-arc") : getInt("lookahead");
        int maxDelay = getInt("buffer-frames") * TICKS_PER_FRAME;

        Sim base = makeSim(player, mode, !down);
        World probeWorld = buildWorld(player, base, 0, false);
        bool floor = base.grounded && !base.supported(probeWorld);
        World w = buildWorld(player, base, look + maxDelay, floor);

        if (!wouldCrash(base, w, down, 0, look)) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        for (int d = 1; d <= maxDelay; ++d) {
            if (!wouldCrash(base, w, down, d, look)) {
                f->pending.push_back({ down, button, isPlayer1, d * TICK });
                if (getBool("log-delays")) {
                    log::info("[{}] delayed {} by {} ticks", modeName(mode), down ? "press" : "release", d);
                }
                return;
            }
        }
        // No delay helps: send it untouched.
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto f = m_fields.self();
        if (!f->pending.empty()) {
            std::vector<Pending> ready;
            for (auto it = f->pending.begin(); it != f->pending.end();) {
                it->timeLeft -= dt;
                if (it->timeLeft <= 0.f) {
                    ready.push_back(*it);
                    it = f->pending.erase(it);
                } else {
                    ++it;
                }
            }
            f->replaying = true;
            for (auto& p : ready) GJBaseGameLayer::handleButton(p.down, p.button, p.isPlayer1);
            f->replaying = false;
        }

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        // Track real velocity from position changes; avoids guessing GD's units.
        if (dt > 0.f) {
            PlayerObject* players[2] = { m_player1, m_player2 };
            for (int i = 0; i < 2; ++i) {
                auto p = players[i];
                if (!p) { f->lastValid[i] = false; f->velValid[i] = false; continue; }
                CCPoint pos = p->getPosition();
                if (f->lastValid[i]) {
                    CCPoint v = (pos - f->lastPos[i]) / dt;
                    bool sane = std::abs(v.x) < 4000.f && std::abs(v.y) < 4000.f;
                    f->vel[i] = v;
                    f->velValid[i] = sane;
                }
                f->lastPos[i] = pos;
                f->lastValid[i] = true;
            }
        }
    }
};

class $modify(PBPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        static_cast<PBLayer*>(static_cast<GJBaseGameLayer*>(this))->resetTracking();
    }
};
