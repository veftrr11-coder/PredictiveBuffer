// Predictive Input Buffer - wave press/release buffer for Geode 6 / GD 2.2091
// UNTESTED: written without access to the Geode SDK. Expect to fix small
// compile errors (member names/bindings) on first build.
#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <vector>
#include <algorithm>

using namespace geode::prelude;

namespace {
    constexpr float TICK = 1.f / 240.f;        // simulation step
    constexpr float BASE_SPEED = 311.58f;      // units/sec at 1x speed
    constexpr float HITBOX = 9.f;              // approximate wave hitbox size

    bool cfgEnabled()  { return Mod::get()->getSettingValue<bool>("enabled"); }
    int  cfgFrames()   { return (int)Mod::get()->getSettingValue<int64_t>("buffer-frames"); }
    int  cfgLookahead(){ return (int)Mod::get()->getSettingValue<int64_t>("lookahead"); }
    bool cfgLog()      { return Mod::get()->getSettingValue<bool>("log-delays"); }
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
    };

    // Would the wave hit something if it moves `delayTicks` in `heldNow`
    // direction, then `lookTicks` more in the new direction?
    bool wouldCrash(PlayerObject* player, bool heldNow, bool heldAfter, int delayTicks, int lookTicks) {
        float speed = player->m_playerSpeed * BASE_SPEED * TICK;
        float vSpeed = speed * (player->m_vehicleSize < 1.f ? 2.f : 1.f);
        float flip = player->m_isUpsideDown ? -1.f : 1.f;
        float dir = player->m_isGoingLeft ? -1.f : 1.f;

        CCPoint pos = player->getPosition();
        float reach = (delayTicks + lookTicks) * speed + 60.f;

        // collect nearby obstacles once
        std::vector<CCRect> obstacles;
        for (auto obj : CCArrayExt<GameObject*>(m_objects)) {
            if (!obj || obj->m_isDisabled) continue;
            if (obj->m_objectType != GameObjectType::Hazard &&
                obj->m_objectType != GameObjectType::Solid) continue;
            float ox = obj->getPositionX();
            if (ox < pos.x - 60.f || ox > pos.x + reach) continue;
            obstacles.push_back(obj->getObjectRect());
        }

        int total = delayTicks + lookTicks;
        for (int t = 0; t < total; ++t) {
            bool up = (t < delayTicks) ? heldNow : heldAfter;
            pos.x += speed * dir;
            pos.y += (up ? vSpeed : -vSpeed) * flip;
            CCRect hb(pos.x - HITBOX / 2, pos.y - HITBOX / 2, HITBOX, HITBOX);
            for (auto& r : obstacles) {
                if (hb.intersectsRect(r)) return true;
            }
        }
        return false;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto f = m_fields.self();
        if (f->replaying || !cfgEnabled() || button != 1) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        PlayerObject* player = isPlayer1 ? m_player1 : m_player2;
        if (!player || !player->m_isDart) {   // wave only
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        // keep ordering if earlier inputs are still waiting
        if (!f->pending.empty()) {
            float last = 0.f;
            for (auto& p : f->pending) last = std::max(last, p.timeLeft);
            f->pending.push_back({down, button, isPlayer1, last + TICK});
            return;
        }

        bool heldNow = !down;
        int look = cfgLookahead();
        if (!wouldCrash(player, heldNow, down, 0, look)) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        int maxTicks = cfgFrames() * 4; // frames at 60 FPS -> ticks at 240 Hz
        for (int d = 1; d <= maxTicks; ++d) {
            if (!wouldCrash(player, heldNow, down, d, look)) {
                f->pending.push_back({down, button, isPlayer1, d * TICK});
                if (cfgLog()) log::info("Delayed {} by {} ticks", down ? "press" : "release", d);
                return;
            }
        }
        // no delay helps: send it untouched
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
                } else ++it;
            }
            f->replaying = true;
            for (auto& p : ready) GJBaseGameLayer::handleButton(p.down, p.button, p.isPlayer1);
            f->replaying = false;
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(PBPlayLayer, PlayLayer) {
    void resetLevel() {
        PlayLayer::resetLevel();
        static_cast<PBLayer*>(static_cast<GJBaseGameLayer*>(this))->m_fields->pending.clear();
    }
};
