#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CheckpointObject.hpp>
using namespace geode::prelude;
#include "practice.hpp"

struct Input { unsigned frame; int button; bool down; };
struct Pos { float x = 0, y = 0, rot = 0; bool set = false; };
struct Track { std::vector<Input> in; std::vector<Pos> pos; size_t next = 0; };
enum class Mode { Idle, Record, Play };

static Mode g_mode = Mode::Idle;
static Track g_t[2], g_last[2];
static bool g_use[2] = { true, false };
static bool g_inject = false;
static std::string g_slot = "Simple";
static std::string g_name;
static bool g_noclip = false;
static bool g_advance = false, g_step = false;
static float g_speed = 1.f;

static unsigned frameOf(GJBaseGameLayer* l) { return l->m_gameState.m_currentProgress; }

static size_t reach(Track const& t) {
    return std::max<size_t>(t.pos.size(), t.in.empty() ? 0 : t.in.back().frame + 1);
}

static void showPlayers(GJBaseGameLayer* l) {
    if (l->m_player1) l->m_player1->setVisible(true);
    if (l->m_player2 && l->m_gameState.m_isDualMode) l->m_player2->setVisible(true);
}

static std::string fileName(PlayLayer* pl, std::string const& slot) {
    std::string name = pl ? std::string(pl->m_level->m_levelName) : Mod::get()->getSavedValue<std::string>("level");
    for (auto& c : name) if (!std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-') c = '_';
    int id = pl ? pl->m_level->m_levelID.value() : Mod::get()->getSavedValue<int>("id");
    if (!g_name.empty()) return fmt::format("{}_{}.gdr", g_name, slot);
    return fmt::format("{}_{}_{}.gdr", name, id, slot);
}

static auto fileFor(PlayLayer* pl, std::string const& slot) {
    return Mod::get()->getSaveDir() / fileName(pl, slot);
}

static void notify(std::string const& text) { Notification::create(text)->show(); }

static void save(std::string const& slot) {
    auto pl = PlayLayer::get();
    auto inputs = matjson::Value::array();
    auto fixes = matjson::Value::array();
    for (int p = 0; p < 2; p++) {
        if (slot == "P1" && p != 0) continue;
        if (slot == "P2" && p != 1) continue;
        if (slot == "Simple" && p != 0) continue;
        // the longest attempt survives a restart from 0
        auto& t = reach(g_t[p]) >= reach(g_last[p]) ? g_t[p] : g_last[p];
        for (auto& i : t.in) inputs.push(matjson::makeObject({
            {"frame", i.frame}, {"btn", i.button}, {"2p", p == 1}, {"down", i.down}
        }));
        for (size_t f = 0; f < t.pos.size(); f++) if (t.pos[f].set) fixes.push(matjson::makeObject({
            {"f", f}, {"p", p}, {"x", t.pos[f].x}, {"y", t.pos[f].y}, {"r", t.pos[f].rot}
        }));
    }
    if (inputs.size() == 0) return notify("Nothing to save yet");
    auto root = matjson::makeObject({
        {"gameVersion", 2.2}, {"version", 1.0}, {"author", "MOZ Unit"}, {"framerate", 240.0},
        {"bot", matjson::makeObject({{"name", "MOZ Unit"}, {"version", "2.0.0"}})},
        {"inputs", inputs}, {"mozFixes", fixes}
    });
    auto path = fileFor(pl, slot);
    auto name = fileName(pl, slot);
    auto res = utils::file::writeString(path, root.dump(matjson::NO_INDENTATION));
    notify(res ? "Saved " + name : "Save failed");
}

static bool load(std::string const& slot) {
    auto text = utils::file::readString(fileFor(PlayLayer::get(), slot));
    if (!text) return false;
    auto parsed = matjson::parse(text.unwrap());
    if (!parsed) return false;
    auto root = parsed.unwrap();
    g_t[0] = {}; g_t[1] = {};
    g_last[0] = {}; g_last[1] = {};
    for (auto& v : root["inputs"]) {
        int p = v["2p"].asBool().unwrapOr(false) ? 1 : 0;
        g_t[p].in.push_back({ static_cast<unsigned>(v["frame"].asInt().unwrapOr(0)),
            static_cast<int>(v["btn"].asInt().unwrapOr(1)), v["down"].asBool().unwrapOr(false) });
    }
    for (auto& v : root["mozFixes"]) {
        int p = v["p"].asInt().unwrapOr(0) ? 1 : 0;
        size_t f = v["f"].asInt().unwrapOr(0);
        if (f > 5000000) continue;
        if (f >= g_t[p].pos.size()) g_t[p].pos.resize(f + 1);
        g_t[p].pos[f] = { static_cast<float>(v["x"].asDouble().unwrapOr(0)),
            static_cast<float>(v["y"].asDouble().unwrapOr(0)),
            static_cast<float>(v["r"].asDouble().unwrapOr(0)), true };
    }
    g_use[0] = !g_t[0].in.empty(); g_use[1] = !g_t[1].in.empty();
    return true;
}

static void start(Mode mode, std::string const& slot) {
    g_mode = Mode::Idle;
    auto pl = PlayLayer::get();
    if (mode == Mode::Play && !load(slot)) return notify("No saved macro for this level");
    if (mode == Mode::Record) {
        g_slot = slot;
        int p = slot == "P2" ? 1 : 0;
        g_t[p] = {}; g_last[p] = {};
        g_use[0] = p == 0; g_use[1] = p == 1;
    }
    if (pl && mode == Mode::Play) pl->resetLevel();
    g_mode = mode;
    if (!pl) for (auto& t : g_t) t.next = 0;
    notify(mode == Mode::Record ? "Recording " + slot + ", resume the level" : "Playing " + slot);
}

static void stop() {
    g_mode = Mode::Idle;
    if (auto pl = PlayLayer::get()) {
        showPlayers(pl);
        if (auto hud = static_cast<CCLabelBMFont*>(pl->m_uiLayer->getChildByID("status"_spr))) hud->setString("");
    }
    notify("Stopped");
}

class $modify(MozGame, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) {
            int p = (!isPlayer1 && m_levelSettings->m_twoPlayerMode) ? 1 : 0;
            if (g_mode == Mode::Play && g_use[p] && !g_inject) return;
            if (g_mode == Mode::Record) {
                // in solo recording of P2 the P2 controls are the second side
                if (g_use[p]) g_t[p].in.push_back({ frameOf(this), button, down });
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this || g_mode == Mode::Idle)
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        unsigned f = frameOf(this);
        if (g_mode == Mode::Play) for (int p = 0; p < 2; p++) {
            auto& t = g_t[p];
            while (g_use[p] && t.next < t.in.size() && t.in[t.next].frame <= f) {
                auto i = t.in[t.next++];
                g_inject = true;
                this->handleButton(i.down, i.button, p == 0);
                g_inject = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (auto hud = static_cast<CCLabelBMFont*>(m_uiLayer->getChildByID("status"_spr)))
            hud->setString(fmt::format("{} frame {} inputs {}", g_mode == Mode::Record ? "REC" : "PLAY",
                f, g_t[0].in.size() + g_t[1].in.size()).c_str());
        PlayerObject* players[2] = { m_player1, m_player2 };
        for (int p = 0; p < 2; p++) {
            auto obj = players[p];
            if (!obj || (p == 1 && !m_gameState.m_isDualMode)) continue;
            auto& t = g_t[p];
            if (g_mode == Mode::Record) {
                if (obj->m_isDead) continue;
                if (!g_use[p]) { if (m_levelSettings->m_twoPlayerMode) obj->setVisible(false); continue; }
                if (f >= t.pos.size()) t.pos.resize(f + 1);
                t.pos[f] = { obj->getPositionX(), obj->getPositionY(), obj->getRotation(), true };
            } else if (g_use[p] && f < t.pos.size() && t.pos[f].set) {
                obj->setPosition({ t.pos[f].x, t.pos[f].y });
                obj->setRotation(t.pos[f].rot);
            }
        }
    }
};

class $modify(MozCheckpoint, CheckpointObject) {
    struct Fields { Snapshot p1, p2; bool saved = false; unsigned frame = 0; };
};

class $modify(MozScheduler, CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (!pl || pl->m_isPaused) return CCScheduler::update(dt);
        if (!g_advance) return CCScheduler::update(dt * g_speed);
        if (!g_step) return;
        g_step = false;
        CCScheduler::update(1.f / 240.f + 0.000001f);
    }
};

static void toggleAdvance() {
    g_advance = !g_advance;
    g_step = false;
    notify(g_advance ? "Frame advance on" : "Frame advance off");
}

class $modify(MozPlay, PlayLayer) {
    void storeCheckpoint(CheckpointObject* cp) {
        if (cp) static_cast<MozCheckpoint*>(cp)->m_fields->frame = frameOf(this);
        if (cp && m_player1 && m_player2) {
            auto f = static_cast<MozCheckpoint*>(cp)->m_fields.self();
            f->p1.save(m_player1);
            f->p2.save(m_player2);
            f->saved = true;
        }
        PlayLayer::storeCheckpoint(cp);
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        if (!cp) return;
        auto f = static_cast<MozCheckpoint*>(cp)->m_fields.self();
        if (!f->saved) return;
        f->p1.apply(m_player1);
        f->p2.apply(m_player2);
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        auto add = [menu](char const* text, float x, std::function<void()> fn) {
            auto spr = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_05.png", .7f);
            spr->setScale(.7f);
            spr->setOpacity(170);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [fn](auto) { fn(); });
            btn->setPosition({ x, 60.f });
            menu->addChild(btn);
        };
        auto width = CCDirector::get()->getWinSize().width;
        add("FA", width - 90.f, [] { toggleAdvance(); });
        add("Step", width - 40.f, [] { if (g_advance) g_step = true; });
        menu->setID("frame-menu"_spr);
        menu->setVisible(Mod::get()->getSettingValue<bool>("frame-buttons"));
        m_uiLayer->addChild(menu, 100);
        auto hud = CCLabelBMFont::create("", "chatFont.fnt");
        hud->setID("status"_spr);
        hud->setAnchorPoint({ 0.f, 0.f });
        hud->setPosition({ 5.f, 5.f });
        hud->setScale(.6f);
        m_uiLayer->addChild(hud, 100);
    }

#if GEODE_COMP_GD_VERSION >= 22090
    bool init(GJGameLevel* level, bool dontCreateObjects) {
#else
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
#endif
        if (level) {
            Mod::get()->setSavedValue<std::string>("level", level->m_levelName);
            Mod::get()->setSavedValue<int>("id", level->m_levelID.value());
        }
#if GEODE_COMP_GD_VERSION >= 22090
        return PlayLayer::init(level, dontCreateObjects);
#else
        return PlayLayer::init(level, useReplay, dontCreateObjects);
#endif
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // noclip only for the player that is not being recorded
        if (g_mode == Mode::Record && m_levelSettings->m_twoPlayerMode && m_gameState.m_isDualMode) {
            int p = player == m_player2 ? 1 : 0;
            if (!g_use[p]) return;
        }
        if (g_noclip && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
    }

    void resetLevel() {
        g_inject = true;
        PlayLayer::resetLevel();
        g_inject = false;
        bool fromCheckpoint = m_isPracticeMode && m_checkpointArray && m_checkpointArray->count() > 0;
        if (fromCheckpoint) {
            auto cp = static_cast<MozCheckpoint*>(m_checkpointArray->lastObject());
            m_gameState.m_currentProgress = cp->m_fields->frame;
        }
        unsigned f = frameOf(this);
        for (int p = 0; p < 2; p++) {
            auto& t = g_t[p];
            if (g_mode == Mode::Record && g_use[p]) {
                if (fromCheckpoint) g_last[p] = {};
                else if (reach(t) > reach(g_last[p])) g_last[p] = t;
                // only the failed part after the respawn point is replaced
                std::erase_if(t.in, [f](Input const& i) { return i.frame >= f; });
                if (t.pos.size() > f) t.pos.resize(f);
                std::map<int, bool> held;
                for (auto& i : t.in) held[i.button] = i.down;
                auto player = p == 1 ? m_player2 : m_player1;
                for (auto [button, down] : held) if (down) {
                    t.in.push_back({ f, button, false });
                    if (player) player->releaseButton(static_cast<PlayerButton>(button));
                }
            }
            t.next = std::lower_bound(t.in.begin(), t.in.end(), f,
                [](Input const& i, unsigned v) { return i.frame < v; }) - t.in.begin();
        }
    }

    void levelComplete() {
        if (g_mode == Mode::Record) { save(g_slot); g_mode = Mode::Idle; }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        g_mode = Mode::Idle;
        g_advance = false;
        PlayLayer::onQuit();
    }
};

class MozMenu : public geode::Popup {
    ScrollLayer* m_scroll = nullptr;
    CCNode* m_highlight = nullptr;
    CCLabelBMFont* m_title = nullptr;
    CCMenu* m_menu = nullptr;
    std::string m_slot = "Simple";
    float m_y = 0;

    static CCScale9Sprite* glass(float w, float h, GLubyte alpha) {
        auto s = CCScale9Sprite::create("pill.png"_spr);
        s->setContentSize({ w, h });
        s->setOpacity(alpha);
        return s;
    }
    static CCLabelBMFont* text(std::string const& t, float scale) {
        auto l = CCLabelBMFont::create(t.c_str(), "ui.fnt"_spr);
        l->setScale(scale);
        return l;
    }
    static CCMenuItemSpriteExtra* item(CCNode* face, std::function<void()> fn) {
        auto b = CCMenuItemExt::createSpriteExtra(face, [fn](auto) { fn(); });
        b->m_scaleMultiplier = 1.03f;
        return b;
    }
    static void put(CCNode* parent, CCNode* child, float x, float y, float ax = .5f) {
        child->setAnchorPoint({ ax, .5f });
        child->setPosition({ x, y });
        parent->addChild(child);
    }
    // one button on a row of the scrolling page
    void button(std::string const& t, float x, float y, float w, std::function<void()> fn) {
        auto face = CCNode::create();
        face->setContentSize({ w, 24.f });
        put(face, glass(w, 24.f, 60), w / 2, 12.f);
        put(face, text(t, .5f), w / 2, 12.f);
        auto b = item(face, fn);
        b->setPosition({ x, y });
        m_menu->addChild(b);
    }
    void label(std::string const& t, float y) {
        put(m_scroll->m_contentLayer, text(t, .52f), 14.f, y, 0.f);
    }
    void line() {
        auto l = CCLayerColor::create({ 255, 255, 255, 35 }, 250.f, .5f);
        l->setPosition({ 8.f, m_y });
        m_scroll->m_contentLayer->addChild(l);
        m_y -= 12.f;
    }
    void toggle(std::string const& name, bool on, std::function<bool(bool)> fn) {
        put(m_scroll->m_contentLayer, glass(258.f, 32.f, 28), 133.f, m_y - 16.f);
        label(name, m_y - 16.f);
        auto face = CCNode::create();
        face->setContentSize({ 30.f, 20.f });
        auto track = CCSprite::create("track.png"_spr);
        track->setOpacity(on ? 210 : 80);
        put(face, track, 15.f, 10.f);
        auto knob = CCSprite::create("knob.png"_spr);
        put(face, knob, on ? 20.f : 10.f, 10.f);
        auto state = std::make_shared<bool>(on);
        auto b = item(face, [state, knob, track, fn] {
            if (!fn(!*state)) return notify("Not added yet");
            *state = !*state;
            knob->stopAllActions();
            knob->runAction(CCEaseSineOut::create(CCMoveTo::create(.18f, { *state ? 20.f : 10.f, 10.f })));
            track->setOpacity(*state ? 210 : 80);
        });
        b->setPosition({ 238.f, m_y - 16.f });
        m_menu->addChild(b);
        m_y -= 36.f;
    }
    void field(std::string const& name, std::string const& value, std::function<void(std::string const&)> fn) {
        label(name, m_y - 13.f);
        put(m_scroll->m_contentLayer, glass(122.f, 24.f, 45), 199.f, m_y - 13.f);
        auto input = TextInput::create(120.f, name, "ui.fnt"_spr);
        input->hideBG();
        input->setScale(.9f);
        input->setString(value);
        input->setCallback(fn);
        put(m_scroll->m_contentLayer, input, 199.f, m_y - 13.f);
        m_y -= 30.f;
    }

    void page(int index) {
        static char const* names[] = { "Record", "Assist", "Prediction", "Edit", "Render", "Keybinds", "Settings" };
        m_title->setString(names[index]);
        m_highlight->stopAllActions();
        m_highlight->runAction(CCEaseSineOut::create(CCMoveTo::create(.2f, { 72.f, 212.f - 29.f * index })));
        auto content = m_scroll->m_contentLayer;
        content->removeAllChildren();
        float const height = index == 0 ? 390.f : 225.f;
        content->setContentSize({ 266.f, height });
        m_menu = CCMenu::create();
        m_menu->setPosition({ 0.f, 0.f });
        content->addChild(m_menu, 2);
        m_y = height - 4.f;
        if (index == 0) {
            field("Replay Name", g_name, [](std::string const& v) {
                g_name.clear();
                for (char c : v) if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-' || c == '_') g_name += c;
            });
            button("Load", 69.f, m_y - 13.f, 126.f, [this] { notify(load(m_slot) ? "Loaded" : "No saved macro"); });
            button("Save", 199.f, m_y - 13.f, 126.f, [this] { save(m_slot); });
            m_y -= 32.f;
            button("Record", 46.f, m_y - 13.f, 80.f, [this] { start(Mode::Record, m_slot); });
            button("Play", 133.f, m_y - 13.f, 80.f, [this] { start(Mode::Play, m_slot); });
            button("Stop", 220.f, m_y - 13.f, 80.f, [] { stop(); });
            m_y -= 36.f;
            line();
            field("TPS", "240", [](std::string const&) {});
            field("Speed", fmt::format("{}", g_speed), [](std::string const& v) {
                if (auto n = utils::numFromString<float>(v)) g_speed = std::clamp(n.unwrap(), .1f, 3.f);
            });
            line();
            toggle("Frame Advance", g_advance, [](bool) { toggleAdvance(); return true; });
            toggle("Intentional Death", false, [](bool) { return false; });
            line();
            label("Player", m_y - 13.f);
            auto picked = text(m_slot, .5f);
            put(content, picked, 62.f, m_y - 13.f, 0.f);
            float x = 130.f;
            for (std::string slot : { "Simple", "P1", "P2" }) {
                button(slot, x, m_y - 13.f, 46.f, [this, slot, picked] { m_slot = slot; picked->setString(slot.c_str()); });
                x += 52.f;
            }
            m_y -= 32.f;
            button("Combine P1 + P2", 69.f, m_y - 13.f, 126.f, [] {
                g_mode = Mode::Idle;
                if (!load("P1")) return notify("Record P1 first");
                auto first = g_t[0];
                if (!load("P2")) return notify("Record P2 first");
                g_t[0] = first;
                save("Full");
            });
            button("Play both", 199.f, m_y - 13.f, 126.f, [] { start(Mode::Play, "Full"); });
        } else if (index == 1) {
            auto no = [](bool) { return false; };
            toggle("Hitboxes", false, no);
            toggle("Layout", false, no);
            toggle("Noclip", g_noclip, [](bool v) { g_noclip = v; return true; });
            toggle("Trajectory", false, no);
            toggle("Backstepping", false, no);
            toggle("Autoclicker", false, no);
        } else if (index == 5) {
            for (auto [name, key] : { std::pair{ "Open menu", "open-menu" }, std::pair{ "Frame advance", "frame-advance" }, std::pair{ "Step frame", "step-frame" } }) {
                label(name, m_y - 13.f);
                button("Change", 199.f, m_y - 13.f, 122.f, [] { openSettingsPopup(Mod::get()); });
                m_y -= 32.f;
            }
        } else if (index == 6) {
            toggle("Frame buttons", Mod::get()->getSettingValue<bool>("frame-buttons"), [](bool v) {
                Mod::get()->setSettingValue<bool>("frame-buttons", v);
                return true;
            });
            button("Open macro folder", 133.f, m_y - 13.f, 258.f, [] { utils::file::openFolder(Mod::get()->getSaveDir()); });
        } else {
            label("Not added yet", m_y - 13.f);
        }
        m_scroll->scrollToTop();
    }

    bool init() {
        if (!Popup::init(430.f, 292.f)) return false;
        m_bgSprite->setVisible(false);
        auto close = CCSprite::createWithSpriteFrameName("GJ_closeBtn_001.png");
        this->setCloseButtonSpr(close, .6f);
        put(m_mainLayer, CCSprite::create("panel.png"_spr), 215.f, 146.f);
        auto logo = CCSprite::create("btn.png"_spr);
        logo->setScale(28.f / logo->getContentSize().height);
        put(m_mainLayer, logo, 30.f, 252.f);
        put(m_mainLayer, text("MOZ Unit", .85f), 50.f, 252.f, 0.f);
        m_title = text("Record", .9f);
        put(m_mainLayer, m_title, 168.f, 254.f, 0.f);
        auto divider = CCLayerColor::create({ 255, 255, 255, 40 }, 258.f, .5f);
        divider->setPosition({ 160.f, 233.f });
        m_mainLayer->addChild(divider);

        m_highlight = glass(124.f, 26.f, 55);
        m_highlight->setPosition({ 72.f, 212.f });
        m_mainLayer->addChild(m_highlight);
        auto tabs = CCMenu::create();
        tabs->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(tabs, 2);
        static char const* names[] = { "Record", "Assist", "Prediction", "Edit", "Render", "Keybinds", "Settings" };
        for (int i = 0; i < 7; i++) {
            auto face = CCNode::create();
            face->setContentSize({ 124.f, 26.f });
            put(face, CCSprite::create(fmt::format("{}/i{}.png", Mod::get()->getID(), i).c_str()), 17.f, 13.f);
            put(face, text(names[i], .55f), 33.f, 13.f, 0.f);
            auto b = item(face, [this, i] { page(i); });
            b->setPosition({ 72.f, 212.f - 29.f * i });
            tabs->addChild(b);
        }
        m_scroll = ScrollLayer::create({ 266.f, 222.f });
        m_scroll->setPosition({ 156.f, 6.f });
        m_mainLayer->addChild(m_scroll);
        page(0);
        return true;
    }

public:
    static MozMenu* create() {
        auto ret = new MozMenu();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
};

static void openMenu() {
    auto scene = CCDirector::get()->getRunningScene();
    if (!scene || scene->getChildByID("moz-menu"_spr)) return;
    if (auto pl = PlayLayer::get()) if (!pl->m_isPaused) pl->pauseGame(false);
    auto menu = MozMenu::create();
    menu->setID("moz-menu"_spr);
    menu->show();
}

// same size as the game's own buttons in that row
static void addButton(CCNode* root, char const* menuID) {
    auto menu = root->getChildByID(menuID);
    if (!menu) return;
    auto ref = menu->getChildByType<CCMenuItemSpriteExtra>(0);
    auto spr = CCSprite::create("btn.png"_spr);
    if (!spr) return;
    float size = ref ? ref->getContentSize().height : 40.f;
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
        return true;
    }
};

class $modify(MozPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        addButton(this, "left-button-menu");
    }
};

$execute {
    listenForKeybindSettingPresses("frame-advance", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && PlayLayer::get()) toggleAdvance();
    });
    listenForKeybindSettingPresses("step-frame", [](Keybind const&, bool down, bool, double) {
        if (down && g_advance) g_step = true;
    });
    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) openMenu();
    });
}
