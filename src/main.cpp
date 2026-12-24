#include "core.hpp"
#include "xmas.hpp"
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>

using namespace moz;

// same size as the game's own buttons in that row
static void addButton(CCNode* root, char const* menuID, float scale = 1.f) {
    auto menu = root->getChildByID(menuID);
    if (!menu) return;
    auto ref = menu->getChildByType<CCMenuItemSpriteExtra>(0);
    auto spr = CCSprite::create("btn.png"_spr);
    if (!spr) return;
    float size = (ref ? ref->getScaledContentSize().height : 40.f) * scale;
    spr->setScale(size / spr->getContentSize().height);
    auto holder = CCNode::create();
    holder->setContentSize({ size, size });
    holder->addChildAtPosition(spr, Anchor::Center);
    auto btn = CCMenuItemExt::createSpriteExtra(holder, [](auto) { openMenu(); });
    btn->setID("moz-button"_spr);
    menu->addChild(btn);
    menu->updateLayout();
}

class $modify(MozMain, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        addButton(this, "bottom-menu");
        static bool checked = false;
        if (!checked && Mod::get()->getSettingValue<bool>("auto-update")) {
            checked = true;
            update::check(true);
        }
        return true;
    }
};

class $modify(MozPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // right column, same size as the other buttons
        addButton(this, "right-button-menu");
        xmas::attach(this);
    }
};

namespace moz {
    void resumeLevel() {
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        if (auto pause = scene->getChildByType<PauseLayer>(0)) pause->onResume(nullptr);
    }
}

$execute {
    auto on = [](char const* key, std::function<void(bool down, bool repeat)> fn) {
        listenForKeybindSettingPresses(key, [fn](Keybind const&, bool down, bool repeat, double) {
            if (!state().capturingKey) fn(down, repeat);
        });
    };
    on("open-menu", [](bool down, bool repeat) { if (down && !repeat) openMenu(); });
    on("record", [](bool down, bool repeat) { if (down && !repeat && PlayLayer::get() && !render::active()) startRecord(); });
    on("play", [](bool down, bool repeat) { if (down && !repeat && PlayLayer::get() && !render::active()) startPlay(); });
    on("stop", [](bool down, bool repeat) {
        if (!down || repeat) return;
        if (render::active()) render::request(true);
        else stopBot();
    });
    on("render-cancel", [](bool down, bool repeat) { if (down && !repeat) render::request(false); });
    on("frame-advance", [](bool down, bool repeat) { if (down && !repeat && PlayLayer::get()) toggleAdvance(); });
    // no repeat: one press toggles once, a release always arrives
    on("speed-1", [](bool down, bool repeat) { if (!repeat && (!down || PlayLayer::get())) speedInput(0, down); });
    on("speed-2", [](bool down, bool repeat) { if (!repeat && (!down || PlayLayer::get())) speedInput(1, down); });
    on("step-frame", [](bool down, bool repeat) { if (!repeat) holdStep(down); });
}
