#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/MenuLayer.hpp>

#include "BotMenuPopup.hpp"
#include "LiveBot.hpp"
#include "MacroManager.hpp"

#include <algorithm>
#include <string>

using namespace geode::prelude;

namespace {
    PlayLayer* s_currentPlayLayer = nullptr;

    int macroButtonCode(PlayerButton button) {
        switch (button) {
            case PlayerButton::Jump: return 1;
            case PlayerButton::Left: return 2;
            case PlayerButton::Right: return 3;
            default: return 0;
        }
    }


    void checkForRestartNotice() {
        static bool shownRestartNotice = false;
        auto* mod = Mod::get();
        if (shownRestartNotice || !mod ||
            mod->getRequestedAction() != ModRequestedAction::Update) {
            return;
        }
        auto* popup = FLAlertLayer::create(
            "Restart required",
            "The new <cy>Live Level Bot</c> update has been downloaded. "
            "Please <cy>restart Geometry Dash</c> to apply it.",
            "OK"
        );
        if (popup) {
            shownRestartNotice = true;
            popup->show();
        }
    }

    void showHud(CCLabelBMFont*& label, CCLayer* parent, PlayLayer* layer) {
        auto& manager = MacroManager::get();
        if (!label && parent) {
            label = CCLabelBMFont::create("BOT OFF", "bigFont.fnt");
            if (label) {
                label->setScale(0.32f);
                label->setAnchorPoint({ 0.f, 1.f });
                auto const win = CCDirector::get()->getWinSize();
                label->setPosition({ 8.f, win.height - 8.f });
                label->setColor({ 130, 255, 150 });
                label->setZOrder(1000);
                label->setID("livebot-status-hud");
                parent->addChild(label);
            }
        }
        if (!label) return;
        auto const safeActive = manager.safeMode();
        auto const enabled = safeActive || (manager.mode() != BotMode::Off && manager.hudEnabled());
        label->setVisible(enabled);
        if (enabled && layer) {
            auto const progress = static_cast<int>(std::clamp(layer->getCurrentPercent(), 0.f, 100.f));
            label->setString(safeActive
                ? fmt::format("SAFE MODE ACTIVE  |  {}  {}%", MacroManager::modeName(manager.mode()), progress).c_str()
                : fmt::format("{}  {}%  t{}", MacroManager::modeName(manager.mode()), progress, manager.tick()).c_str());
        }
    }

}

class $modify(LiveBotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* hud = nullptr;
        CCMenu* floatingMenu = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        s_currentPlayLayer = this;
        auto const id = level ? static_cast<int>(level->m_levelID) : 0;
        auto const name = level ? std::string(level->m_levelName.c_str()) : std::string("Unknown Level");
        MacroManager::get().beginLevel(this, id, name);
        LiveBot::get().reset(this);
        return true;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        LiveBot::get().update(this, dt);
        showHud(m_fields->hud, m_uiLayer, this);
        auto& manager = MacroManager::get();
        if (!m_fields->floatingMenu && m_uiLayer) {
            // Keep the bot toggle and studio launcher in the gameplay layer.
            // Opening the studio from PauseLayer necessarily leaves the level paused.
            auto* botText = CCLabelBMFont::create("LB", "bigFont.fnt");
            auto* botSprite = botText
                ? CircleButtonSprite::create(botText, CircleBaseColor::Green, CircleBaseSize::Small)
                : nullptr;
            auto* botItem = botSprite
                ? CCMenuItemSpriteExtra::create(botSprite, this, menu_selector(LiveBotPlayLayer::onLiveBotButton))
                : nullptr;

            auto* studioText = CCLabelBMFont::create("UI", "bigFont.fnt");
            auto* studioSprite = studioText
                ? CircleButtonSprite::create(studioText, CircleBaseColor::Blue, CircleBaseSize::Small)
                : nullptr;
            auto* studioItem = studioSprite
                ? CCMenuItemSpriteExtra::create(studioSprite, this, menu_selector(LiveBotPlayLayer::onOpenBotStudio))
                : nullptr;

            auto* menu = CCMenu::create();
            if (menu && botItem && studioItem) {
                botItem->setPosition({ -22.f, 0.f });
                studioItem->setPosition({ 22.f, 0.f });
                menu->addChild(botItem);
                menu->addChild(studioItem);
                auto const win = CCDirector::get()->getWinSize();
                menu->setPosition({ win.width - 54.f, win.height - 34.f });
                menu->setZOrder(1001);
                menu->setID("livebot-floating-menu");
                m_uiLayer->addChild(menu);
                m_fields->floatingMenu = menu;
            }
        }
        if (m_fields->floatingMenu) {
            m_fields->floatingMenu->setVisible(manager.floatingButtonEnabled());
        }
    }

    CheckpointObject* markCheckpoint() {
        auto* checkpoint = PlayLayer::markCheckpoint();
        if (checkpoint) MacroManager::get().onCheckpointPlaced();
        return checkpoint;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto const hasCheckpoint = m_isPracticeMode && getLastCheckpoint() != nullptr;
        MacroManager::get().onLevelReset(hasCheckpoint);
        LiveBot::get().reset(this);
    }

    void levelComplete() {
        auto& manager = MacroManager::get();
        if (manager.safeMode()) {
            // Let the vanilla end screen run in test mode so the attempt cannot
            // commit normal completion rewards or a new percentage.
            auto const wasTestMode = m_isTestMode;
            m_isTestMode = true;
            PlayLayer::levelComplete();
            m_isTestMode = wasTestMode;
            return;
        }
        manager.saveOnLevelComplete();
        PlayLayer::levelComplete();
    }

    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey,
        bool noRetry, bool noTitle) {
        if (MacroManager::get().safeMode()) return;
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }

    void onQuit() {
        LiveBot::get().releaseAll(this);
        MacroManager::get().endLevel(this);
        if (s_currentPlayLayer == this) s_currentPlayLayer = nullptr;
        PlayLayer::onQuit();
    }

    void onLiveBotButton(CCObject*) {
        auto& manager = MacroManager::get();
        if (manager.mode() == BotMode::LiveBot) {
            LiveBot::get().releaseAll(this);
            manager.setMode(BotMode::Off);
        } else {
            manager.setMode(BotMode::LiveBot);
            LiveBot::get().reset(this);
        }
    }

    void onOpenBotStudio(CCObject*) {
        BotMenuPopup::open();
    }

    void openBotStudioAfterResume(float) {
        BotMenuPopup::open();
    }
};

class $modify(LiveBotPlayerObject, PlayerObject) {
    void update(float dt) {
        if (s_currentPlayLayer && this == s_currentPlayLayer->m_player1) {
            MacroManager::get().onPhysicsStep(s_currentPlayLayer,
                s_currentPlayLayer->m_player1, s_currentPlayLayer->m_player2, dt);
        }
        PlayerObject::update(dt);
    }

    bool pushButton(PlayerButton button) {
        auto& manager = MacroManager::get();
        if (manager.shouldBlockManualInput()) return false;
        manager.captureButton(this, macroButtonCode(button), true);
        return PlayerObject::pushButton(button);
    }

    bool releaseButton(PlayerButton button) {
        auto& manager = MacroManager::get();
        if (manager.shouldBlockManualInput()) return false;
        manager.captureButton(this, macroButtonCode(button), false);
        return PlayerObject::releaseButton(button);
    }
};

class $modify(LiveBotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto* sprite = ButtonSprite::create("Bot & Macros", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        if (!sprite) return;
        sprite->setScale(0.48f);
        auto* button = CCMenuItemSpriteExtra::create(sprite, this,
            menu_selector(LiveBotPauseLayer::onOpenBotStudio));
        if (!button) return;
        button->setID("livebot-open-studio");
        auto* menu = CCMenu::create();
        if (!menu) return;
        menu->addChild(button);
        auto const win = CCDirector::get()->getWinSize();
        menu->setPosition({ win.width / 2.f, win.height / 2.f });
        this->addChild(menu, 100);
    }

    void onOpenBotStudio(CCObject*) {
        auto* playLayer = s_currentPlayLayer;
        if (!playLayer) {
            BotMenuPopup::open();
            return;
        }
        this->onResume(nullptr);
        playLayer->scheduleOnce(
            schedule_selector(LiveBotPlayLayer::openBotStudioAfterResume), 0.f
        );
    }
};

class $modify(LiveBotMenuLayer, MenuLayer) {
    void onEnter() {
        MenuLayer::onEnter();
        checkForRestartNotice();
    }

    void update(float dt) {
        MenuLayer::update(dt);
        checkForRestartNotice();
    }
};


class $modify(LiveBotSafeGameLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool valid) {
        if (MacroManager::get().safeMode()) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, valid);
    }
};
