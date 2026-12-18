#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

#include <algorithm>
#include <string>

using namespace geode::prelude;

namespace {
    bool g_flightEnabled = false;
    bool g_jumpHeld = false;
    float g_flightSpeed = 360.f;
    PlayLayer* g_currentPlayLayer = nullptr;

    bool isCubeMode(PlayerObject* player) {
        return player &&
            !player->m_isShip &&
            !player->m_isBird &&
            !player->m_isBall &&
            !player->m_isDart &&
            !player->m_isRobot &&
            !player->m_isSpider &&
            !player->m_isSwing &&
            !player->m_isDashing;
    }

    void refreshPanel(CCNode* panel) {
        if (!panel) return;

        if (auto* state = static_cast<CCLabelBMFont*>(panel->getChildByID("flyicon-state"_spr))) {
            state->setString(g_flightEnabled ? "FLIGHT: ON" : "FLIGHT: OFF");
        }

        if (auto* speed = static_cast<CCLabelBMFont*>(panel->getChildByID("flyicon-speed"_spr))) {
            auto value = std::string("VERTICAL SPEED: ") + std::to_string(static_cast<int>(g_flightSpeed));
            speed->setString(value.c_str());
        }
    }

    CCNode* makeButtonGraphic(char const* caption, ccColor4B color, float width) {
        auto* background = CCLayerColor::create(color, width, 28.f);
        if (!background) return nullptr;

        auto* label = CCLabelBMFont::create(caption, "bigFont.fnt");
        if (!label) return background;

        label->setScale(0.38f);
        label->setPosition({ width / 2.f, 14.f });
        background->addChild(label);
        return background;
    }
}

// Keep a reliable pointer to the active PlayLayer. This avoids relying on the
// PlayLayer::get() binding, which is not correctly placed in some 2.2091 builds.
class $modify(FlyIconPlayLayer, PlayLayer) {
    void update(float dt) {
        // Set this before the original update so input hooks can identify the active layer.
        g_currentPlayLayer = this;
        PlayLayer::update(dt);
    }
};

// Apply the flight velocity BEFORE vanilla PlayerObject physics uses it.
// The earlier build assigned m_yVelocity after PlayerObject::update, which was too late.
class $modify(FlyIconPlayerObject, PlayerObject) {
    void update(float dt) {
        if (g_flightEnabled && g_currentPlayLayer &&
            this == g_currentPlayLayer->m_player1 && !m_isDead && isCubeMode(this)) {
            float verticalSpeed = g_jumpHeld ? g_flightSpeed : -g_flightSpeed * 0.55f;
            if (m_isUpsideDown) {
                verticalSpeed = -verticalSpeed;
            }

            m_yVelocity = verticalSpeed;
            m_isOnGround = false;
        }

        PlayerObject::update(dt);
    }
};

class $modify(FlyIconGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_flightEnabled && this == static_cast<GJBaseGameLayer*>(g_currentPlayLayer) &&
            isPlayer1 && button == 1 && isCubeMode(m_player1)) {
            g_jumpHeld = down;
            return;
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(FlyIconPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        if (getChildByID("flyicon-panel"_spr)) return;

        auto* panel = CCLayerColor::create({ 8, 18, 38, 238 }, 250.f, 112.f);
        if (!panel) return;

        panel->setID("flyicon-panel"_spr);
        panel->setAnchorPoint({ 0.f, 0.f });
        panel->setPosition({ 16.f, 16.f });
        this->addChild(panel, 100);

        auto* title = CCLabelBMFont::create("FLYICON // CUBE FLIGHT", "bigFont.fnt");
        if (title) {
            title->setScale(0.46f);
            title->setPosition({ 125.f, 93.f });
            panel->addChild(title);
        }

        auto* state = CCLabelBMFont::create("FLIGHT: OFF", "bigFont.fnt");
        if (state) {
            state->setID("flyicon-state"_spr);
            state->setScale(0.43f);
            state->setPosition({ 125.f, 73.f });
            panel->addChild(state);
        }

        auto* speed = CCLabelBMFont::create("VERTICAL SPEED: 360", "bigFont.fnt");
        if (speed) {
            speed->setID("flyicon-speed"_spr);
            speed->setScale(0.34f);
            speed->setPosition({ 125.f, 55.f });
            panel->addChild(speed);
        }

        auto* hint = CCLabelBMFont::create("HOLD JUMP TO RISE  /  RELEASE TO DESCEND", "chatFont.fnt");
        if (hint) {
            hint->setScale(0.40f);
            hint->setPosition({ 125.f, 9.f });
            panel->addChild(hint);
        }

        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->setPosition({ 0.f, 0.f });
        panel->addChild(menu);

        auto* toggle = CCMenuItemExt::createSpriteExtra(
            makeButtonGraphic("TOGGLE FLIGHT", { 20, 120, 160, 255 }, 104.f),
            [panel](CCMenuItemSpriteExtra*) {
                g_flightEnabled = !g_flightEnabled;
                g_jumpHeld = false;
                refreshPanel(panel);
            }
        );
        if (toggle) {
            toggle->setPosition({ 58.f, 31.f });
            menu->addChild(toggle);
        }

        auto* slower = CCMenuItemExt::createSpriteExtra(
            makeButtonGraphic("-", { 45, 75, 125, 255 }, 38.f),
            [panel](CCMenuItemSpriteExtra*) {
                g_flightSpeed = std::max(100.f, g_flightSpeed - 40.f);
                refreshPanel(panel);
            }
        );
        if (slower) {
            slower->setPosition({ 153.f, 31.f });
            menu->addChild(slower);
        }

        auto* faster = CCMenuItemExt::createSpriteExtra(
            makeButtonGraphic("+", { 20, 145, 115, 255 }, 38.f),
            [panel](CCMenuItemSpriteExtra*) {
                g_flightSpeed = std::min(900.f, g_flightSpeed + 40.f);
                refreshPanel(panel);
            }
        );
        if (faster) {
            faster->setPosition({ 205.f, 31.f });
            menu->addChild(faster);
        }

        refreshPanel(panel);
    }
};

$on_mod(Loaded) {
    log::info("FlyIcon loaded for Geometry Dash 2.2091.");
}
