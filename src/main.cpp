#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

static bool enabled() { return Mod::get()->getSettingValue<bool>("enabled"); }
static int earlyTicks() { return Mod::get()->getSettingValue<int64_t>("early-ticks"); }
static bool waveOn() { return Mod::get()->getSettingValue<bool>("wave-enabled"); }
static int waveTicks() { return Mod::get()->getSettingValue<int64_t>("wave-ticks"); }
static int lateTicks() { return Mod::get()->getSettingValue<int64_t>("late-ticks"); }

struct Input {
    bool held = false;            // is the real button down?
    bool releasePending = false;  // early-click release being delayed
    int age = 0;                  // ticks since the last real press
    int releaseAt = 0;            // when to send a delayed release
    int pressWait = 0;            // wave: ticks until the press is sent
};
static Input s_input[2];

static bool isCube(PlayerObject* p) {
    return !p->m_isShip && !p->m_isBall && !p->m_isBird && !p->m_isSwing
        && !p->m_isDart && !p->m_isRobot && !p->m_isSpider;
}

// Modes where a slightly longer tap doesn't change how you fly
static bool canBuffer(PlayerObject* p) {
    return p && (isCube(p) || p->m_isBall || p->m_isSpider);
}

class $modify(ForgivePlayer, PlayerObject) {
    struct Fields {
        bool wasOnGround = true;
        int wait = 0;
    };

    void updateJump(float dt) {
        auto layer = PlayLayer::get();
        if (enabled() && layer && (this == layer->m_player1 || this == layer->m_player2)) {
            bool second = this == layer->m_player2 && layer->m_levelSettings->m_twoPlayerMode;
            auto& in = s_input[second ? 1 : 0];
            // Landed while still holding an old press: wait before jumping again
            if (isCube(this) && m_isOnGround && !m_fields->wasOnGround
                && in.held && in.age > lateTicks()) {
                this->releaseButton(PlayerButton::Jump);
                m_fields->wait = lateTicks();
            }
            m_fields->wasOnGround = m_isOnGround;
        }
        PlayerObject::updateJump(dt);
    }
};

class $modify(ForgiveLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (!enabled() || button != static_cast<int>(PlayerButton::Jump) || !PlayLayer::get()) {
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }
        bool second = !isPlayer1 && m_levelSettings->m_twoPlayerMode;
        auto& in = s_input[second ? 1 : 0];

        if (down) {
            if (in.releasePending) GJBaseGameLayer::handleButton(false, button, isPlayer1);
            in = {};
            in.held = true;
            auto wavePlayer = second ? m_player2 : m_player1;
            if (waveOn() && wavePlayer && wavePlayer->m_isDart) {
                in.pressWait = waveTicks();
                return;
            }
            return GJBaseGameLayer::handleButton(true, button, isPlayer1);
        }

        in.held = false;
        // A real release cancels any waiting jump
        for (auto p : { m_player1, m_player2 }) {
            if (p) static_cast<ForgivePlayer*>(p)->m_fields->wait = 0;
        }
        auto player = second ? m_player2 : m_player1;
        // Tap shorter than the wave delay: press now, release next tick
        if (in.pressWait > 0) {
            in.pressWait = 0;
            GJBaseGameLayer::handleButton(true, button, isPlayer1);
            in.releasePending = true;
            in.releaseAt = in.age + 1;
            return;
        }
        if (in.age < earlyTicks() && canBuffer(player) && !player->m_isOnGround) {
            in.releasePending = true;
            in.releaseAt = earlyTicks();
            return;
        }
        GJBaseGameLayer::handleButton(false, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (isHalfTick || !enabled() || !PlayLayer::get()) return;

        for (int i = 0; i < 2; i++) {
            auto& in = s_input[i];
            if (in.age < 1000) in.age++;
            if (in.pressWait > 0 && --in.pressWait == 0) {
                GJBaseGameLayer::handleButton(true, static_cast<int>(PlayerButton::Jump), i == 0);
            }
            if (in.releasePending && in.age >= in.releaseAt) {
                in.releasePending = false;
                GJBaseGameLayer::handleButton(false, static_cast<int>(PlayerButton::Jump), i == 0);
            }
        }
        for (auto p : { m_player1, m_player2 }) {
            if (!p) continue;
            auto fields = static_cast<ForgivePlayer*>(p)->m_fields.self();
            if (fields->wait > 0 && --fields->wait == 0) p->pushButton(PlayerButton::Jump);
        }
    }
};

// Safe mode: test mode stops progress and completions from being saved
class $modify(PlayLayer) {
    void resetLevel() {
        s_input[0] = {};
        s_input[1] = {};
        if (enabled()) m_isTestMode = true;
        PlayLayer::resetLevel();
    }

    void levelComplete() {
        if (enabled()) m_isTestMode = true;
        PlayLayer::levelComplete();
    }
};
