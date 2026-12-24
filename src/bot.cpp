#include <Geode/Geode.hpp>
#ifdef GEODE_IS_MOBILE
#define GEODE_MOBILE_DEFAULT true
#else
#define GEODE_MOBILE_DEFAULT false
#endif
#include "core.hpp"
#include "ui.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/CheckpointObject.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include "practice.hpp"

using namespace moz;

namespace {
    // layer that drives player object i (0 or 1)
    int ownerOf(int i) { return state().twoPlayer ? i : 0; }

    bool hidden[2] = {};  // icons we hid ourselves

    // Everything that reaches the game is saved, exactly as it came. Filtering here
    // swallowed the fast release + press of Scarlet Utils and hold glitches.
    void record(Track& t, int button, bool down, unsigned frame) {
        t.in.push_back({ frame, button, down });
    }

    // above zero while the game itself may flip gravity (spider, dual, respawn)
    int allowFlip = 0;

    // drop everything from frame f on
    void trim(Track& t, unsigned f) {
        std::erase_if(t.in, [f](Input const& i) { return i.frame >= f; });
        if (t.pos.size() > f) t.pos.resize(f);
    }

    // After a cut the macro may end while holding: close that hold, then press
    // again if the real button is still down.
    void syncHeld(GJBaseGameLayer* l, Track& t, int p, unsigned f) {
        std::map<int, bool> held;
        for (auto& i : t.in) held[i.button] = i.down;
        auto player = p == 1 ? l->m_player2 : l->m_player1;
        for (auto [button, down] : held) if (down) {
            t.in.push_back({ f, button, false });
            if (player) player->releaseButton(static_cast<PlayerButton>(button));
        }
        auto ui = l->m_uiLayer;
        bool holding[2] = { ui->m_p1Jumping || ui->m_p1TouchId != -1, ui->m_p2Jumping || ui->m_p2TouchId != -1 };
        if (GameManager::sharedState()->getGameVariable("0010")) std::swap(holding[0], holding[1]);
        if (holding[p]) l->handleButton(true, static_cast<int>(PlayerButton::Jump), p == 0);
    }

    void hidePlayer(PlayerObject* p, int i) {
        p->toggleVisibility(false);
        hidden[i] = true;
    }

    void showPlayers(GJBaseGameLayer* l) {
        PlayerObject* players[2] = { l->m_player1, l->m_player2 };
        for (int i = 0; i < 2; i++) {
            if (hidden[i] && players[i]) players[i]->toggleVisibility(true);
            hidden[i] = false;
        }
    }

    // the only layer being recorded on a 2 player level, -1 otherwise
    int soloLayer() {
        auto& s = state();
        if (s.mode != Mode::Record || !s.twoPlayer || s.rec[0] == s.rec[1]) return -1;
        // Scarlet presses for each icon by itself; moving its presses to the other
        // icon made it press again every tick (the 170+ CPS spam)
        if (Loader::get()->isModLoaded("scarlet.utils")) return -1;
        return s.rec[0] ? 0 : 1;
    }

    // on a 2 player level, the icon that is neither recorded nor played is switched off
    bool idle(GJBaseGameLayer* l, int i) {
        auto& s = state();
        return s.mode != Mode::Idle && s.twoPlayer && l->m_gameState.m_isDualMode && !s.rec[i] && !s.play[i];
    }

    void setHud(PlayLayer* pl) {
        auto& s = state();
        auto hud = static_cast<CCLabelBMFont*>(pl->m_uiLayer->getChildByID("status"_spr));
        if (!hud) return;
        std::string text;
        if (s.mode == Mode::Record) {
            // say which player this take belongs to
            char const* who = !s.twoPlayer ? "PLAYER 1" : s.rec[0] && s.rec[1] ? "PLAYER 1 + 2" : s.rec[1] ? "PLAYER 2" : "PLAYER 1";
            size_t count = 0;
            for (int p = 0; p < 2; p++) if (s.rec[p]) count += s.t[p].in.size();
            text = fmt::format("REC  {}   {}  {} inputs", who, frameOf(pl), count);
        }
        else if (s.mode == Mode::Play) text = fmt::format("PLAY  {}", frameOf(pl));
        if (s.advance) text += fmt::format("{}FRAME ADVANCE  {}/s", text.empty() ? "" : "   ", stepRate());
        hud->setString(text.c_str());
    }
}

namespace moz {
    int stepRate() { return Mod::get()->getSavedValue<int>("hold-rate", 45); }
    void setStepRate(int v) { Mod::get()->setSavedValue<int>("hold-rate", v); }

    bool startRecord() {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (!pl) { notify("Open a level first"); return false; }
        stopBot(true);
        bool two = s.twoPlayer;
        s.rec[0] = two ? s.simple || s.layer[0] : true;
        s.rec[1] = two && (s.simple || s.layer[1]);
        if (!two && s.layer[1] && !s.layer[0]) notify("Not a 2 player level, recording Player 1");
        unsigned f = frameOf(pl);
        bool editing = false;
        for (int p = 0; p < 2; p++) {
            s.play[p] = false;
            Track now = best(p);
            s.last[p] = {};
            s.backup[p] = {};
            if (!s.rec[p]) {
                // its macro runs along, so portals and speed act as in the full run
                s.play[p] = two && !now.in.empty();
                s.t[p] = std::move(now);
                continue;
            }
            // Edit: keep what comes before this moment, but only if the icon really is
            // where the macro has it (stopped or switched over during playback)
            auto icon = p == 1 ? pl->m_player2 : pl->m_player1;
            bool here = icon && f > 0 && f < now.pos.size() && now.pos[f].set
                && std::abs(icon->getPositionX() - now.pos[f].x) < 6.f
                && std::abs(icon->getPositionY() - now.pos[f].y) < 6.f;
            s.backup[p] = now;
            s.t[p] = {};
            if (here) {
                s.t[p] = std::move(now);
                trim(s.t[p], f);
                editing = true;
            }
        }
        // position fixes of the second icon belong to layer 1 here
        if (!two) { s.t[1] = {}; s.last[1] = {}; s.backup[1] = {}; }
        s.macroLock = Mod::get()->getSavedValue<bool>("grav-lock", false);
        s.mode = Mode::Record;
        if (editing) for (int p = 0; p < 2; p++) if (s.rec[p]) syncHeld(pl, s.t[p], p, f);
        for (auto& t : s.t) t.next = std::lower_bound(t.in.begin(), t.in.end(), f,
            [](Input const& i, unsigned v) { return i.frame < v; }) - t.in.begin();
        setHud(pl);
        std::string who = !two ? "Player 1" : s.rec[0] && s.rec[1] ? "Player 1 + 2" : s.rec[1] ? "Player 2" : "Player 1";
        notify(editing ? fmt::format("Editing {} from frame {}", who, f) : "Recording " + who);
        return true;
    }

    bool startPlay() {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (!pl) { notify("Open a level first"); return false; }
        stopBot(true);
        bool both = s.full || s.simple;
        bool want[2] = { s.twoPlayer ? both || s.layer[0] : true, s.twoPlayer && (both || s.layer[1]) };
        auto empty = [&] {
            for (int p = 0; p < 2; p++) if (want[p] && !best(p).in.empty()) return false;
            return true;
        };
        if (empty()) loadMacro(macroDir() / (currentName() + ".gdr"), want[0], want[1]);
        if (empty()) { notify("No macro for the picked players"); return false; }
        for (int p = 0; p < 2; p++) {
            s.t[p] = best(p);
            s.last[p] = {};
            s.play[p] = want[p] && !s.t[p].in.empty();
        }
        s.advance = s.stepOnce = s.stepHeld = false;
        refreshFrameButtons();
        s.mode = Mode::Play;
        pl->resetLevelFromStart();
        notify("Playing");
        return true;
    }

    void stopBot(bool quiet) {
        auto& s = state();
        if (s.mode == Mode::Record)
            for (int p = 0; p < 2; p++) if (s.rec[ownerOf(p)]) {
                s.t[p] = best(p);
                s.last[p] = {};
                // nothing was recorded at all: keep the macro that was there
                if (s.t[p].in.empty() && s.backup[p].pos.size() > s.t[p].pos.size()) s.t[p] = s.backup[p];
            }
        bool was = s.mode != Mode::Idle, playing = s.mode == Mode::Play || s.play[0] || s.play[1];
        s.mode = Mode::Idle;
        s.rec[0] = s.rec[1] = s.play[0] = s.play[1] = false;
        if (auto pl = PlayLayer::get()) {
            // a macro stopped mid-click must not leave the icon holding
            if (playing) for (auto player : { pl->m_player1, pl->m_player2 })
                if (player) for (int b = 1; b <= 3; b++) player->releaseButton(static_cast<PlayerButton>(b));
            showPlayers(pl);
            setHud(pl);
        }
        if (was && !quiet) notify("Stopped");
    }

    void toggleAdvance() {
        auto& s = state();
        s.advance = !s.advance;
        s.stepOnce = s.stepHeld = false;
        if (auto pl = PlayLayer::get()) setHud(pl);
        refreshFrameButtons();
    }

    void holdStep(bool down) {
        auto& s = state();
        if (down && !s.stepHeld && s.advance) {
            s.stepOnce = true;
            s.heldFor = s.stepBank = 0;
        }
        s.stepHeld = down && s.advance;
    }

    static std::string speedKey(int slot, char const* what) { return fmt::format("speed{}-{}", slot + 1, what); }
    static bool speedFlag(int slot, char const* what) {
        return Mod::get()->getSavedValue<bool>(speedKey(slot, what), false);
    }
    int speedPercent(int slot) {
        return std::clamp(Mod::get()->getSavedValue<int>(speedKey(slot, "percent"), slot ? 200 : 50), 5, 1000);
    }
    bool speedActive(int slot) {
        if (!speedFlag(slot, "on")) return false;
        if (!speedFlag(slot, "hold")) return true;
        // "hold = off": running normally, holding pauses it
        return state().speedHeld[slot] != speedFlag(slot, "release");
    }
    float hackSpeed() {
        // slot 2 wins while both are active
        for (int slot = 1; slot >= 0; slot--)
            if (speedActive(slot)) return speedPercent(slot) / 100.f;
        return 0.f;
    }
    void speedInput(int slot, bool down) {
        if (!down && !state().speedHeld[slot]) return;
        state().speedHeld[slot] = down;
        if (down && !speedFlag(slot, "hold"))
            Mod::get()->setSavedValue<bool>(speedKey(slot, "on"), !speedFlag(slot, "on"));
        refreshFrameButtons();
    }

    void refreshFrameButtons() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        auto menu = pl->m_uiLayer->getChildByID("frame-menu"_spr);
        if (!menu) return;
        bool frames = Mod::get()->getSettingValue<bool>("frame-buttons");
        for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) child->setVisible(frames);
        if (auto fa = menu->getChildByID("advance"_spr))
            if (auto back = static_cast<CCSprite*>(fa->getChildByIDRecursive("back"_spr)))
                back->setColor(state().advance ? ui::YELLOW : ui::DARK);
        for (int i = 0; i < 2; i++) {
            auto button = menu->getChildByID(fmt::format("{}/speed{}", Mod::get()->getID(), i + 1));
            if (!button) continue;
            button->setVisible(Mod::get()->getSavedValue<bool>("speed-buttons", GEODE_MOBILE_DEFAULT));
            if (auto back = static_cast<CCSprite*>(button->getChildByIDRecursive("back"_spr)))
                back->setColor(speedActive(i) ? ui::YELLOW : ui::DARK);
        }
    }
}

// music and effects follow the game speed
static void setAudioSpeed(float speed) {
    static float current = 1.f;
    if (speed == current) return;
    auto engine = FMODAudioEngine::sharedEngine();
    FMOD::ChannelGroup* master = nullptr;
    if (!engine || !engine->m_system || engine->m_system->getMasterChannelGroup(&master) != FMOD_OK || !master) return;
    master->setPitch(speed);
    current = speed;
}

// Gravity lock: portals, pads and orbs only turn the icon, the physics stay normal.
class $modify(MozPlayer, PlayerObject) {
    struct Fields { bool turned = false, drawn = false; };

    void flipGravity(bool flip, bool noEffects) {
        auto pl = PlayLayer::get();
        PlayerObject* self = this;
        if (!allowFlip && pl && (self == pl->m_player1 || self == pl->m_player2) && gravityLocked()) {
            m_fields->turned = flip;
            return;
        }
        PlayerObject::flipGravity(flip, noEffects);
    }

    // spiders teleport by flipping, they keep working as usual
    void spiderTestJump(bool dynamic) {
        allowFlip++;
        PlayerObject::spiderTestJump(dynamic);
        allowFlip--;
    }
};

namespace {
    void showTurned(PlayerObject* p) {
        if (!p || !p->m_mainLayer) return;
        auto f = static_cast<MozPlayer*>(p)->m_fields.self();
        if (!gravityLocked()) f->turned = false;
        if (!f->turned && !f->drawn) return;
        float y = std::abs(p->m_mainLayer->getScaleY());
        p->m_mainLayer->setScaleY(f->turned ? -y : y);
        f->drawn = f->turned;
    }
}

class $modify(MozGame, GJBaseGameLayer) {
    // While stepping or rendering, the game must run exactly the physics ticks asked
    // for. Its own timer rounds and carries leftovers, which makes steps uneven.
    double getModifiedDelta(float dt) {
        double normal = GJBaseGameLayer::getModifiedDelta(dt);
        // Eclipse can change the tick rate (TPS bypass), so its timing is left alone
        static bool const eclipse = Loader::get()->isModLoaded("eclipse.eclipse-menu");
        if (eclipse || !state().exactTicks) return normal;
        double tick = std::min(1.0, static_cast<double>(m_gameState.m_timeWarp)) / 240.0;
        if (!(tick > 0.0)) return normal;
        m_extraDelta = 0.0;
        return std::max(1.0, std::round(dt / tick)) * tick;
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this && s.mode != Mode::Idle) {
            int p = (!isPlayer1 && m_levelSettings->m_twoPlayerMode) ? 1 : 0;
            // recording one player: every control drives that player only
            if (int solo = soloLayer(); solo >= 0 && !s.inject) {
                p = solo;
                isPlayer1 = !m_gameState.m_isDualMode || solo == 0;
            }
            if (s.play[p] && !s.inject) return;
            // recording Player 2 while Player 1 replays: the single icon belongs to Player 1
            if (p == 1 && !m_gameState.m_isDualMode && s.play[0] && !s.inject) return;
            if (s.mode == Mode::Record && s.rec[p]) record(s.t[p], button, down, frameOf(this));
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // portals, pads and orbs ignore the switched off icon, so it cannot change the other one
    bool canBeActivatedByPlayer(PlayerObject* player, EffectGameObject* object) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this && idle(this, player == m_player2 ? 1 : 0)) {
            int id = object ? object->m_objectID : 0;
            bool speedPortal = (id >= 200 && id <= 203) || id == 1334;
            if (!speedPortal) return false;
        }
        return GJBaseGameLayer::canBeActivatedByPlayer(player, object);
    }

    // Scarlet Utils queues its own clicks. While a macro plays they are removed
    // here, before they can disturb the replay or show up as CPS.
    void processQueuedButtons(float dt, bool clearInputQueue) {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this && s.mode != Mode::Idle && (s.play[0] || s.play[1]) && !m_queuedButtons.empty()) {
            bool flip = GameManager::sharedState()->getGameVariable("0010");
            std::vector<PlayerButtonCommand> keep;
            for (auto const& c : m_queuedButtons) {
                int p = m_levelSettings->m_twoPlayerMode && (c.m_isPlayer2 != flip) ? 1 : 0;
                if (!s.play[p]) keep.push_back(c);
            }
            m_queuedButtons.clear();
            for (auto const& c : keep) m_queuedButtons.push_back(c);
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }

    // dual portals must still set the second icon's gravity
    void toggleDualMode(GameObject* object, bool dual, PlayerObject* player, bool noEffects) {
        allowFlip++;
        GJBaseGameLayer::toggleDualMode(object, dual, player, noEffects);
        allowFlip--;
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this)
            return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (s.mode == Mode::Idle) {
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            showTurned(m_player1);
            showTurned(m_player2);
            return;
        }
        unsigned f = frameOf(this);
        for (int p = 0; p < 2; p++) {
            auto& t = s.t[p];
            while (s.play[p] && t.next < t.in.size() && t.in[t.next].frame <= f) {
                auto i = t.in[t.next++];
                // outside dual mode there is one icon, layer 1 wins if both play
                if (p == 1 && !m_gameState.m_isDualMode && (s.play[0] || s.rec[0])) continue;
                s.inject = true;
                this->handleButton(i.down, i.button, p == 0 || !m_gameState.m_isDualMode);
                s.inject = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        PlayerObject* players[2] = { m_player1, m_player2 };
        for (int i = 0; i < 2; i++) {
            auto obj = players[i];
            if (!obj || (i == 1 && !m_gameState.m_isDualMode)) continue;
            int p = ownerOf(i);
            auto& t = s.t[i];
            if (s.mode == Mode::Record && s.rec[p]) {
                if (obj->m_isDead) continue;
                // a broken frame number must not ask for gigabytes of memory
                if (f > 5000000) continue;
                if (f >= t.pos.size()) t.pos.resize(f + 1);
                t.pos[f] = { obj->getPositionX(), obj->getPositionY(), obj->getRotation(), true };
            } else if (s.play[p]) {
                if (f < t.pos.size() && t.pos[f].set) {
                    obj->setPosition({ t.pos[f].x, t.pos[f].y });
                    obj->setRotation(t.pos[f].rot);
                }
            } else if (idle(this, i)) {
                hidePlayer(obj, i);
            }
        }
        showTurned(m_player1);
        showTurned(m_player2);
    }
};

class $modify(MozCheckpoint, CheckpointObject) {
    struct Fields { Snapshot p1, p2; bool saved = false, turned1 = false, turned2 = false; unsigned frame = 0; };
};

class $modify(MozScheduler, CCScheduler) {
    void update(float dt) {
        auto& s = state();
        auto pl = PlayLayer::get();
        if (!pl || pl->m_isPaused) {
            // a key released outside the game must not stay stuck
            s.speedHeld[0] = s.speedHeld[1] = false;
            setAudioSpeed(1.f);
            return CCScheduler::update(dt);
        }
        if (render::active()) setAudioSpeed(1.f);
        if (render::active())
            return render::tick(dt, [this](float step) {
                state().exactTicks = true;
                CCScheduler::update(step);
                state().exactTicks = false;
            });
        if (!s.advance) {
            // Speed hack first. It only changes how many ticks run per screen frame,
            // so macro frames stay the same. Without it the recording speed applies.
            float speed = hackSpeed();
            if (speed <= 0.f) speed = s.mode == Mode::Play ? 1.f : s.speed;
            setAudioSpeed(speed);
            CCScheduler::update(dt * speed);
            // once per screen frame: doing this every physics step slowed the game down
            if (s.mode != Mode::Idle) if (auto now = PlayLayer::get()) setHud(now);
            return;
        }
        setAudioSpeed(1.f);
        int steps = 0;
        if (s.stepOnce) {
            s.stepOnce = false;
            steps = 1;
        } else if (s.stepHeld) {
            s.heldFor += dt;
            if (s.heldFor > Mod::get()->getSavedValue<int>("step-delay", 150) / 1000.f) {
                s.stepBank += dt * stepRate();
                steps = std::min(static_cast<int>(s.stepBank), 8);
                s.stepBank = std::min(s.stepBank - steps, 1.f);
            }
        }
        s.exactTicks = true;
        for (int i = 0; i < steps; i++) CCScheduler::update(1.f / 240.f);
        s.exactTicks = false;
        if (steps) if (auto now = PlayLayer::get()) setHud(now);
    }
};

class $modify(MozPlay, PlayLayer) {
    void storeCheckpoint(CheckpointObject* cp) {
        if (cp) {
            auto f = static_cast<MozCheckpoint*>(cp)->m_fields.self();
            f->frame = frameOf(this);
            if (m_player1 && m_player2) {
                f->p1.save(m_player1);
                f->p2.save(m_player2);
                f->saved = true;
                f->turned1 = static_cast<MozPlayer*>(m_player1)->m_fields->turned;
                f->turned2 = static_cast<MozPlayer*>(m_player2)->m_fields->turned;
            }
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
        static_cast<MozPlayer*>(m_player1)->m_fields->turned = f->turned1;
        static_cast<MozPlayer*>(m_player2)->m_fields->turned = f->turned2;
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        menu->setID("frame-menu"_spr);
        auto width = CCDirector::get()->getWinSize().width;

        auto face = ui::roundFace("t_frame.png"_spr, 28.f, ui::DARK, ccWHITE);
        auto advance = ui::item(face, [] { toggleAdvance(); });
        advance->setID("advance"_spr);
        advance->setPosition({ width - 62.f, 48.f });
        menu->addChild(advance);

        auto step = ui::HoldButton::create(ui::roundFace("step.png"_spr, 28.f, ui::DARK, ccWHITE),
            [](bool down) { holdStep(down); });
        step->setPosition({ width - 26.f, 48.f });
        menu->addChild(step);
        for (int i = 0; i < 2; i++) {
            auto face = ui::roundFace("step.png"_spr, 28.f, ui::DARK, ccWHITE);
            auto name = ui::text(i ? "S2" : "S1", .3f, ccWHITE);
            name->setPosition({ 14.f, 32.f });
            face->addChild(name);
            auto button = ui::HoldButton::create(face, [i](bool down) { speedInput(i, down); });
            button->setID(fmt::format("{}/speed{}", Mod::get()->getID(), i + 1));
            button->setPosition({ width - 62.f + 36.f * i, 86.f });
            menu->addChild(button);
        }
        m_uiLayer->addChild(menu, 100);

        auto hud = ui::text("", .36f, ui::YELLOW);
        hud->setID("status"_spr);
        hud->setAnchorPoint({ 0.f, 1.f });
        hud->setScale(.45f);
        hud->setPosition({ 5.f, CCDirector::get()->getWinSize().height - 18.f });
        m_uiLayer->addChild(hud, 100);
        refreshFrameButtons();
    }

#if GEODE_COMP_GD_VERSION >= 22090
    bool init(GJGameLevel* level, bool dontCreateObjects) {
#else
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
#endif
        auto& s = state();
        if (level) {
            // a macro only fits the level it was made on
            if (s.levelID != -1 && (s.levelID != level->m_levelID.value() || s.levelName != std::string(level->m_levelName))) {
                for (int p = 0; p < 2; p++) { s.t[p] = {}; s.last[p] = {}; }
                s.name.clear();
                s.loadedName.clear();
                s.fullName.clear();
                s.full = false;
                s.status.clear();
            }
            s.levelID = level->m_levelID.value();
            s.levelName = level->m_levelName;
        }
#if GEODE_COMP_GD_VERSION >= 22090
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
#else
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
#endif
        s.twoPlayer = m_levelSettings && m_levelSettings->m_twoPlayerMode;
        return true;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        auto& s = state();
        // the icon nobody is driving cannot die
        if (object != m_anticheatSpike && idle(this, player == m_player2 ? 1 : 0)) return;
        if (s.noclip && object != m_anticheatSpike) return;
        PlayLayer::destroyPlayer(player, object);
    }

    void resetLevel() {
        auto& s = state();
        for (auto p : { m_player1, m_player2 })
            if (p) static_cast<MozPlayer*>(p)->m_fields->turned = false;
        s.inject = true;
        allowFlip++;
        PlayLayer::resetLevel();
        allowFlip--;
        s.inject = false;
        bool fromCheckpoint = m_isPracticeMode && m_checkpointArray && m_checkpointArray->count() > 0;
        if (fromCheckpoint) {
            auto cp = static_cast<MozCheckpoint*>(m_checkpointArray->lastObject());
            m_gameState.m_currentProgress = cp->m_fields->frame;
        }
        unsigned f = frameOf(this);
        for (int p = 0; p < 2; p++) {
            auto& t = s.t[p];
            if (s.mode == Mode::Record && s.rec[ownerOf(p)]) {
                if (fromCheckpoint) s.last[p] = {};
                else if (reach(t) > reach(s.last[p])) s.last[p] = t;
                // only the failed part after the respawn point is replaced
                trim(t, f);
                if (s.rec[p]) syncHeld(this, t, p, f);
            }
            t.next = std::lower_bound(t.in.begin(), t.in.end(), f,
                [](Input const& i, unsigned v) { return i.frame < v; }) - t.in.begin();
        }
    }

    void levelComplete() {
        auto& s = state();
        if (s.mode == Mode::Record) {
            // the take that finished the level wins over a longer failed one
            s.last[0] = s.last[1] = {};
            // only what was recorded, never the partner that just ran along
            saveMacro(s.rec[0], s.rec[1]);
            stopBot(true);
        }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& s = state();
        render::cancel();
        stopBot(true);
        s.advance = s.stepOnce = s.stepHeld = false;
        PlayLayer::onQuit();
    }
};
