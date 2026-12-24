#include "core.hpp"
#include "ui.hpp"
#include "xmas.hpp"
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <chrono>

using namespace moz;
using namespace moz::ui;

namespace {
    constexpr float LEFT = 116.f, WIDE = 394.f, MID = LEFT + WIDE / 2;
    constexpr float MENU_W = LEFT + WIDE + 10.f, MENU_H = 290.f;
    char const* const TABS[] = { "Bot", "MACROs", "Frame", "Render", "Assist", "Keys", "Settings", "Speed" };
    char const* const TAB_ICONS[] = { "t_macro", "t_files", "t_frame", "t_render", "t_assist", "t_keys", "t_settings" };

    class RenamePopup : public geode::Popup {
        bool init(std::filesystem::path path, std::function<void()> done) {
            if (!Popup::init(240.f, 120.f)) return false;
            this->setTitle("Rename macro");
            auto name = std::make_shared<std::string>(paths::text(path.stem()));
            auto input = TextInput::create(200.f, "Name", "ui.fnt"_spr);
            input->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_[]+");
            input->setMaxCharCount(64);
            input->setString(*name);
            input->setCallback([name](std::string const& v) { *name = v; });
            put(m_mainLayer, input, 120.f, 64.f);
            auto face = CCNode::create();
            face->setContentSize({ 80.f, 26.f });
            put(face, pill(80.f, 26.f, YELLOW), 40.f, 13.f);
            put(face, text("OK", .5f, INK), 40.f, 13.f);
            auto ok = item(face, [this, path, name, done] {
                if (!renameMacro(path, *name)) return notify("Name is empty or already used");
                done();
                this->onClose(nullptr);
            });
            ok->setPosition({ 120.f, 26.f });
            m_buttonMenu->addChild(ok);
            return true;
        }
    public:
        static void open(std::filesystem::path const& path, std::function<void()> done) {
            auto ret = new RenamePopup();
            if (ret->init(path, std::move(done))) {
                ret->autorelease();
                ret->show();
            } else delete ret;
        }
    };

    // where the menu was left, so it opens there again
    struct Place { int tab = 0, kind = 2, sort = 0; float scrolled = 0; std::string search; } s_place;

    // hides the menu and pause screen for 2 seconds and marks both icons
    class Marker : public CCNode {
        float m_left = 2.f;
        std::vector<Ref<CCNode>> m_hidden;
        CCNode* m_marks[2] = {};
        CCLabelBMFont* m_count = nullptr;
    public:
        static void show(CCNode* menu) {
            auto scene = CCDirector::get()->getRunningScene();
            auto pl = PlayLayer::get();
            if (!scene || !pl || scene->getChildByID("marker"_spr)) return;
            auto ret = new Marker();
            ret->init();
            ret->autorelease();
            ret->setID("marker"_spr);
            for (CCNode* node : { menu, static_cast<CCNode*>(scene->getChildByType<PauseLayer>(0)) })
                if (node && node->isVisible()) {
                    node->setVisible(false);
                    ret->m_hidden.push_back(node);
                }
            for (int i = 0; i < 2; i++) {
                if (i && !pl->m_gameState.m_isDualMode) continue;
                auto color = i ? ccColor3B { 80, 200, 255 } : YELLOW;
                auto mark = CCNode::create();
                auto ring = CCDrawNode::create();
                ccColor4F const c = { color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f };
                for (int k = 0; k < 40; k++) {
                    float a = k * .15708f, b = a + .15708f;
                    ring->drawSegment({ std::cos(a) * 24.f, std::sin(a) * 24.f },
                        { std::cos(b) * 24.f, std::sin(b) * 24.f }, 1.4f, c);
                }
                mark->addChild(ring);
                auto name = text(i ? "P2" : "P1", .6f, color);
                name->setPosition({ 0.f, 36.f });
                mark->addChild(name);
                ret->addChild(mark);
                ret->m_marks[i] = mark;
            }
            ret->m_count = text("2s", .7f, ccWHITE);
            auto win = CCDirector::get()->getWinSize();
            ret->m_count->setPosition({ win.width / 2, win.height - 22.f });
            ret->addChild(ret->m_count);
            scene->addChild(ret, 1000);
            ret->place();
            ret->scheduleUpdate();
        }
        void place() {
            auto pl = PlayLayer::get();
            if (!pl) return;
            auto win = CCDirector::get()->getWinSize();
            PlayerObject* players[2] = { pl->m_player1, pl->m_player2 };
            for (int i = 0; i < 2; i++) {
                if (!m_marks[i] || !players[i] || !players[i]->getParent()) continue;
                auto at = players[i]->getParent()->convertToWorldSpace(players[i]->getPosition());
                // an icon outside the screen is marked at the edge
                m_marks[i]->setPosition({ std::clamp(at.x, 26.f, win.width - 26.f), std::clamp(at.y, 26.f, win.height - 46.f) });
            }
        }
        void update(float dt) override {
            m_left -= std::min(dt, .1f);
            place();
            if (m_left > 0.f) {
                m_count->setString(m_left > 1.f ? "2s" : "1s");
                return;
            }
            for (auto& node : m_hidden) node->setVisible(true);
            m_hidden.clear();
            this->removeFromParent();
        }
    };

    class MozMenu;
    void reopen();
    bool quietShow = false;  // reopening for a theme change does not fade

    // scrollWheel returns bool on one SDK and void on another, so copy the game's own type
    template <class C, class R> R wheelType(R (C::*)(float, float));
    using WheelResult = decltype(wheelType(&cocos2d::CCLayer::scrollWheel));

    // wheel scrolling glides to its target instead of jumping
    class SmoothScroll : public ScrollLayer {
        float m_left = 0;
        CCScale9Sprite* m_thumb = nullptr;
        SmoothScroll(CCSize size) : ScrollLayer({ 0, 0, size.width, size.height }, true, true) {}
        WheelResult scrollWheel(float y, float) override {
            // only when the mouse is over the list, and never a broken number
            auto mouse = this->convertToNodeSpace(geode::cocos::getMousePos());
            bool over = CCRect(0.f, 0.f, this->getContentWidth() + 10.f, this->getContentHeight()).containsPoint(mouse);
            if (!over || !std::isfinite(y)) return WheelResult(false);
            float span = std::max(0.f, m_contentLayer->getContentHeight() - this->getContentHeight());
            m_left = std::clamp(m_left + y * 2.4f, -span, span);
            return WheelResult(true);
        }

        // round thumb on the right that follows the list
        void thumb(float dt) {
            float view = this->getContentHeight(), all = m_contentLayer->getContentHeight();
            if (!m_thumb) return;
            m_thumb->setVisible(all > view + 1.f);
            if (all <= view + 1.f) return;
            float length = std::max(22.f, view * view / all);
            float at = std::clamp(-m_contentLayer->getPositionY() / (all - view), 0.f, 1.f);
            // the thumb is drawn scaled down, see ui::box
            float k = m_thumb->getScale();
            m_thumb->setContentSize({ 5.f / k, length / k });
            float goal = length / 2 + (view - length) * at;
            float now = m_thumb->getPositionY();
            m_thumb->setPosition({ this->getContentWidth() + 5.f, now + (goal - now) * std::min(1.f, dt * 18.f) });
        }
        void update(float dt) override {
            ScrollLayer::update(dt);
            thumb(dt);
            // a finger on the list wins over a wheel glide
            if (m_touchDown) m_left = 0;
            if (std::abs(m_left) < .1f) return;
            float step = m_left * (1.f - std::exp(-dt * 10.f));
            m_left -= step;
            float low = std::min(0.f, this->getContentHeight() - m_contentLayer->getContentHeight());
            // setPosition also updates which rows are drawn
            m_contentLayer->setPosition({ m_contentLayer->getPositionX(),
                std::clamp(m_contentLayer->getPositionY() + step, low, 0.f) });
        }
    public:
        static SmoothScroll* create(CCSize size) {
            auto ret = new SmoothScroll(size);
            ret->autorelease();
            // SDK 6 centres a scroll layer on its position, SDK 5 does not
            ret->setAnchorPoint({ 0.f, 0.f });
            // a swipe that starts on a button scrolls the list instead of pressing it
            ret->setStealingTouches(true);
            ret->m_thumb = pill(5.f, 30.f, YELLOW, 190);
            ret->m_thumb->setPosition({ size.width + 5.f, size.height - 15.f });
            ret->addChild(ret->m_thumb, 5);
            ret->scheduleUpdate();
            return ret;
        }
    };

    // fade every visible part in or out, keeping its own opacity
    void fade(CCNode* node, float time, bool in) {
        if (!node) return;
        if (auto rgba = typeinfo_cast<CCRGBAProtocol*>(node)) {
            auto to = rgba->getOpacity();
            if (in) rgba->setOpacity(0);
            node->stopActionByTag(77);
            auto action = CCEaseSineInOut::create(CCFadeTo::create(time, in ? to : 0));
            action->setTag(77);
            node->runAction(action);
        }
        // these two pass their opacity down on their own
        if (typeinfo_cast<CCScale9Sprite*>(node) || typeinfo_cast<CCLabelBMFont*>(node)) return;
        for (auto child : CCArrayExt<CCNode*>(node->getChildren())) fade(child, time, in);
    }

    class MozMenu : public geode::Popup {
        CCNode* m_page = nullptr;
        CCMenu* m_menu = nullptr;
        CCNode* m_highlight = nullptr;
        CCLabelBMFont* m_title = nullptr;
        std::vector<CCLabelBMFont*> m_tabLabels;
        std::vector<CCSprite*> m_tabIcons;
        std::vector<MacroInfo> m_macros;
        int m_tab = 0, m_kind = 2, m_sort = 0;
        int m_open = 0;  // drop-down shown: 1 macro kind, 2 order
        std::string m_search;
        CCNode* m_list = nullptr;
        std::string m_capturing;
        Ref<SmoothScroll> m_scroll;
        float m_scrolled = 0;  // how far the macro list is scrolled from its top
        bool m_closing = false;
        bool m_loading = false, m_busy = false;
        int m_lastTab = -1;
        ListenerHandle m_keys;

        // rebuilding inside a button callback would delete the button mid-press
        void refresh() {
            queueInMainThread([self = Ref(this)] { if (self->getParent()) self->build(); });
        }
        void select(int tab) {
            if (tab != m_tab) { keepScroll(); m_scroll = nullptr; m_open = 0; }
            m_tab = tab;
            m_capturing.clear();
            state().capturingKey = false;
            if (tab == 1) reload();
            refresh();
        }
        void keepScroll() {
            if (m_scroll) m_scrolled = m_scroll->m_contentLayer->getPositionY()
                - (m_scroll->getContentHeight() - m_scroll->m_contentLayer->getContentHeight());
        }
        void reload() {
            m_loading = true;
            listMacrosAsync([self = Ref(this)](std::vector<MacroInfo> found) {
                self->m_macros = std::move(found);
                self->m_loading = false;
                if (self->getParent()) self->refresh();
            });
        }
        // spinning ring with a caption
        void spinner(CCNode* parent, float x, float y) {
            auto ring = CCSprite::create("ring.png"_spr);
            ring->setScale(26.f / ring->getContentSize().width);
            ring->setColor(YELLOW);
            put(parent, ring, x, y);
            // a dot circling the ring
            auto dot = CCDrawNode::create();
            dot->drawDot({ 0.f, 13.f }, 3.f, { 1.f, 1.f, 1.f, 1.f });
            dot->setPosition({ x, y });
            dot->runAction(CCRepeatForever::create(CCRotateBy::create(.8f, 360.f)));
            parent->addChild(dot, 2);
            put(parent, text("Loading...", .42f, GREY), x, y - 26.f);
        }
        void loadAsync(std::filesystem::path const& path, bool l1, bool l2, std::function<void(bool)> done) {
            if (m_busy) return;
            m_busy = true;
            refresh();
            loadMacroAsync(path, l1, l2, [self = Ref(this), done](bool ok) {
                self->m_busy = false;
                done(ok);
                if (self->getParent()) self->refresh();
            });
        }
        // close the menu, unpause, then run
        void closeThen(std::function<void()> fn) {
            queueInMainThread([self = Ref(this), fn] {
                self->shut();
                resumeLevel();
                fn();
            });
        }

        // ---- widgets ----
        void add(CCNode* face, float x, float y, std::function<void()> fn) {
            auto b = item(face, std::move(fn));
            b->setPosition({ x, y });
            m_menu->addChild(b);
        }
        void label(std::string const& t, float x, float y, float scale = .42f, ccColor3B color = ccWHITE, float ax = 0.f) {
            put(m_page, text(t, scale, color), x, y, ax);
        }
        void backing(float x, float y, float w, float h, GLubyte alpha = 16) {
            put(m_page, card(w, h, alpha), x, y);
        }
        void button(std::string const& t, float x, float y, float w, std::function<void()> fn, bool primary = false) {
            auto face = CCNode::create();
            face->setContentSize({ w, 24.f });
            put(face, pill(w, 24.f, primary ? YELLOW : DARK), w / 2, 12.f);
            put(face, fit(text(t, .42f, primary ? INK : ccWHITE), w - 10.f), w / 2, 12.f);
            add(face, x, y, std::move(fn));
        }
        void round(char const* file, std::string const& caption, float x, float y, float size, std::function<void()> fn, bool lit = false) {
            add(roundFace(fmt::format("{}/{}.png", Mod::get()->getID(), file).c_str(), size,
                lit ? YELLOW : DARK, lit ? INK : ccWHITE), x, y, std::move(fn));
            if (!caption.empty()) label(caption, x, y - size / 2 - 8.f, .32f, GREY, .5f);
        }
        void toggle(std::string const& name, float y, bool on, std::function<void(bool)> fn) {
            backing(MID, y, WIDE, 26.f);
            label(name, LEFT + 10.f, y);
            auto face = CCNode::create();
            face->setContentSize({ 30.f, 18.f });
            put(face, icon("track.png"_spr, 26.f, on ? YELLOW : DARK), 15.f, 9.f);
            put(face, icon("knob.png"_spr, 11.f, on ? INK : GREY), on ? 21.f : 9.f, 9.f);
            add(face, LEFT + WIDE - 22.f, y, [this, on, fn] { fn(!on); refresh(); });
        }
        // [-] value [+]
        void stepper(std::string const& name, float y, std::string const& value, std::function<void(int)> move) {
            backing(MID, y, WIDE, 26.f);
            label(name, LEFT + 10.f, y);
            round("minus", "", LEFT + WIDE - 104.f, y, 19.f, [this, move] { move(-1); refresh(); });
            put(m_page, fit(text(value, .42f, YELLOW), 64.f), LEFT + WIDE - 59.f, y);
            round("plus", "", LEFT + WIDE - 14.f, y, 19.f, [this, move] { move(1); refresh(); });
        }
        // stepper over a fixed list of saved integers
        void choice(std::string const& name, float y, char const* key, int fallback,
            std::vector<int> values, std::function<std::string(int)> show) {
            int now = Mod::get()->getSavedValue<int>(key, fallback);
            int index = 0;
            for (int i = 0; i < static_cast<int>(values.size()); i++) if (values[i] <= now) index = i;
            stepper(name, y, show(now), [key, values, index](int d) {
                int next = std::clamp(index + d, 0, static_cast<int>(values.size()) - 1);
                Mod::get()->setSavedValue<int>(key, values[next]);
            });
        }
        void flag(std::string const& name, float y, char const* key, bool fallback) {
            toggle(name, y, Mod::get()->getSavedValue<bool>(key, fallback), [key](bool v) {
                Mod::get()->setSavedValue<bool>(key, v);
            });
        }
        void speedRow(float y) {
            static float const speeds[] = { .1f, .25f, .5f, .75f, 1.f, 1.5f, 2.f, 3.f };
            int index = 0;
            for (int i = 0; i < 8; i++) if (speeds[i] <= state().speed + .001f) index = i;
            stepper("Recording speed", y, fmt::format("{}x", state().speed), [index](int d) {
                state().speed = speeds[std::clamp(index + d, 0, 7)];
            });
        }

        // ---- pages ----
        void macroPage() {
            auto& s = state();
            backing(MID, 234.f, WIDE, 28.f);
            label("Name", LEFT + 10.f, 234.f);
            auto input = TextInput::create((WIDE - 84.f) / .8f, "Replay name", "ui.fnt"_spr);
            input->hideBG();
            input->setScale(.8f);
            input->setMaxCharCount(64);
            input->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_[]+");
            input->setString(s.name);
            input->setCallback([](std::string const& v) { state().name = v; });
            put(m_page, input, LEFT + 175.f + (WIDE - 314.f) / 2, 234.f);

            bool normal = PlayLayer::get() && !s.twoPlayer;
            bool simple = normal || s.simple;
            if (simple) {
                backing(MID, 198.f, WIDE, 36.f, 26);
                label("SIMPLE MACRO", MID, 203.f, .5f, YELLOW, .5f);
                label("Plain bot, no player picking", MID, 188.f, .3f, GREY, .5f);
            }
            for (int p = 0; !simple && p < 2; p++) {
                bool on = s.full || s.layer[p];
                auto face = CCNode::create();
                float const w = (WIDE - 8.f) / 2;
                face->setContentSize({ w, 36.f });
                put(face, pill(w, 36.f, on ? YELLOW : DARK), w / 2, 18.f);
                put(face, text(p ? "PLAYER 2" : "PLAYER 1", .5f, on ? INK : ccWHITE), w / 2, 23.f);
                put(face, text(fmt::format("{} inputs", best(p).in.size()), .3f, on ? INK : GREY), w / 2, 10.f);
                add(face, LEFT + w / 2 + (w + 8.f) * p, 198.f, [this, p] {
                    auto& s = state();
                    if (s.full) return notify("Full macro: both players are locked together");
                    // only one player at a time
                    if (s.layer[p] && !s.layer[1 - p]) return;
                    // the other player must not be saved over this player's file
                    if (!s.loadedName.empty() && s.name == s.loadedName) s.name.clear();
                    s.layer[p] = true;
                    s.layer[1 - p] = false;
                    // switching player while recording restarts the take for the new one
                    if (s.mode == Mode::Record && s.twoPlayer) return closeThen([] {
                        startRecord();
                        if (auto pl = PlayLayer::get()) pl->resetLevelFromStart();
                    });
                    refresh();
                });
            }

            float x = LEFT + 26.f;
            float const gap = (WIDE - 52.f) / 5;
            round("record", "Record", x, 150.f, 33.f, [this] { closeThen([] { startRecord(); }); }, s.mode == Mode::Record);
            round("play", "Play", x += gap, 150.f, 33.f, [this] {
                auto& s = state();
                bool both = s.full || s.simple;
                bool w1 = !s.twoPlayer || both || s.layer[0], w2 = s.twoPlayer && (both || s.layer[1]);
                if (PlayLayer::get() && ((w1 && best(0).in.empty()) || (w2 && best(1).in.empty())))
                    return loadAsync(macroDir() / (currentName() + ".gdr"), w1, w2, [this](bool) {
                        if (this->getParent()) closeThen([] { startPlay(); });
                    });
                closeThen([] { startPlay(); });
            }, s.mode == Mode::Play);
            round("stop", "Stop", x += gap, 150.f, 33.f, [this] { stopBot(); refresh(); });
            round("save", "Save", x += gap, 150.f, 33.f, [] { saveMacro(state().layer[0], state().layer[1]); });
            round("load", "Load", x += gap, 150.f, 33.f, [this] {
                auto name = currentName();
                loadAsync(macroDir() / (name + ".gdr"), state().layer[0], state().layer[1], [name](bool ok) {
                    auto& s = state();
                    if (ok && !s.simple && s.twoPlayer && s.layer[0] && s.layer[1]) s.full = true;
                    notify(ok ? "Loaded " + name : std::string("No saved macro with this name"));
                });
            });
            round("combine", "Combine", x += gap, 150.f, 33.f, [this] {
                if (best(0).in.empty() || best(1).in.empty()) return notify("Record or load both players first");
                auto& s = state();
                s.name = s.fullName;
                s.simple = false;
                bool ok = saveMacro(true, true);
                s.full = ok;
                s.combineOk = ok;
                s.status = ok ? "COMBINED + SAVED: " + macroName(2) : std::string("COMBINED MACRO WAS NOT SAVED");
                // both icons share one X in dual mode: a difference means the two
                // takes ran at different speeds
                auto pl = PlayLayer::get();
                if (ok && pl && pl->m_player1 && !pl->m_player1->m_isPlatformer) {
                    Track one = best(0), two = best(1);
                    for (size_t f = 0; f < std::min(one.pos.size(), two.pos.size()); f++)
                        if (one.pos[f].set && two.pos[f].set && std::abs(one.pos[f].x - two.pos[f].x) > 6.f) {
                            s.combineOk = false;
                            s.status = fmt::format("SAVED, BUT P1 AND P2 DRIFT APART AT FRAME {}: RE-RECORD ONE", f);
                            break;
                        }
                }
                if (ok) s.layer[0] = s.layer[1] = true;
                refresh();
            });

            float const half = 130.f;
            bool left = s.full || !normal;
            if (!normal && !s.full) button(s.simple ? "Use Player 1 / 2" : "Simple macro", MID - 70.f, 103.f, half, [this] {
                auto& s = state();
                stopBot(true);
                s.simple = !s.simple;
                s.status.clear();
                refresh();
            });
            if (s.full) button("UNCOMBINE", MID - 70.f, 103.f, half, [this] {
                auto& s = state();
                stopBot(true);
                s.fullName = s.name;
                // each player gets a file of its own, ready to edit
                s.name.clear();
                s.loadedName.clear();
                s.full = false;
                bool a = saveMacro(true, false, true), b = saveMacro(false, true, true);
                s.layer[0] = true;
                s.layer[1] = false;
                s.status = a && b ? "UNCOMBINED: pick a player, then Record or Play" : "Players unlocked";
                s.combineOk = true;
                refresh();
            }, true);
            if (PlayLayer::get()) button("Show players (2s)", left ? MID + 70.f : MID, 103.f, half, [this] {
                queueInMainThread([self = Ref(this)] { if (self->getParent()) Marker::show(self); });
            });
            if (!s.status.empty()) {
                put(m_page, pill(WIDE, 18.f, s.combineOk ? ccColor3B { 40, 150, 70 } : ccColor3B { 190, 50, 45 }, 235), MID, 77.f);
                put(m_page, fit(text(s.status, .34f), WIDE - 16.f), MID, 77.f);
            }
            speedRow(49.f);
            auto level = PlayLayer::get();
            std::string hint = !level ? "Open a level to record or play"
                : state().twoPlayer ? "2 player level: players are separate"
                : "Normal level: everything goes to Player 1";
            label(hint, MID, 21.f, .34f, GREY, .5f);
        }

        // a closed drop-down: current choice and an arrow
        void picker(std::string const& title, float x, float w, int id) {
            auto face = CCNode::create();
            face->setContentSize({ w, 26.f });
            bool open = m_open == id;
            put(face, pill(w, 26.f, open ? YELLOW : DARK), w / 2, 13.f);
            put(face, fit(text(title, .4f, open ? INK : ccWHITE), w - 36.f), w / 2 - 6.f, 13.f);
            auto arrow = icon("right.png"_spr, 9.f, open ? INK : YELLOW);
            arrow->setRotation(open ? -90.f : 90.f);
            arrow->setID("front"_spr);
            put(face, arrow, w - 15.f, 13.f);
            add(face, x, 235.f, [this, id] { m_open = m_open == id ? 0 : id; refresh(); });
        }

        void filesPage() {
            int count[4] = {};
            for (auto& m : m_macros) if (m.kind >= 0 && m.kind < 4) count[m.kind]++;
            static char const* const kinds[] = { "Player 1", "Player 2", "Full", "Simple" };
            static char const* const sorts[] = { "Newest", "Oldest", "Most frames", "A - Z" };
            float const w = (WIDE - 8.f) / 2;
            float const first = LEFT + w / 2, second = LEFT + WIDE - w / 2;
            picker(fmt::format("{} ({})", kinds[m_kind], count[m_kind]), first, w, 1);
            picker(sorts[m_sort], second, w, 2);
            m_list = nullptr;
            // while a drop-down is open nothing sits under it, so no tap goes through
            if (m_open) {
                float const x = m_open == 1 ? first : second;
                put(m_page, card(w, 118.f, 30), x, 158.f);
                for (int i = 0; i < 4; i++) {
                    auto name = m_open == 1 ? fmt::format("{} ({})", kinds[i], count[i]) : std::string(sorts[i]);
                    button(name, x, 200.f - 28.f * i, w - 8.f, [this, i] {
                        (m_open == 1 ? m_kind : m_sort) = i;
                        m_open = 0;
                        m_scroll = nullptr;
                        m_scrolled = 0;
                        refresh();
                    }, (m_open == 1 ? m_kind : m_sort) == i);
                }
                return;
            }
            auto search = TextInput::create((WIDE - 62.f) / .7f, "Search macros", "ui.fnt"_spr);
            search->setScale(.7f);
            search->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_[]+");
            search->setString(m_search);
            search->setCallback([this](std::string const& v) { m_search = v; m_scroll = nullptr; m_scrolled = 0; fillList(); });
            put(m_page, search, MID - 26.f, 205.f);
            button("Folder", LEFT + WIDE - 25.f, 205.f, 50.f, [] { utils::file::openFolder(paths::native(macroDir())); });
            if (m_loading && m_macros.empty()) return spinner(m_page, MID, 110.f);
            m_list = CCNode::create();
            m_page->addChild(m_list, 3);
            fillList();
        }

        void fillList() {
            if (!m_list) return;
            m_list->removeAllChildren();
            m_scroll = nullptr;
            auto lower = [](std::string v) {
                for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                return v;
            };
            std::vector<MacroInfo> found;
            for (auto& m : m_macros)
                if (m.kind == m_kind && lower(m.name).find(lower(m_search)) != std::string::npos) found.push_back(m);
            std::stable_sort(found.begin(), found.end(), [this, &lower](MacroInfo const& a, MacroInfo const& b) {
                if (m_sort == 0) return a.time > b.time;
                if (m_sort == 1) return a.time < b.time;
                if (m_sort == 2) return a.frames > b.frames;
                return lower(a.name) < lower(b.name);
            });
            if (found.empty()) {
                put(m_list, text("No macros here yet", .45f, GREY), MID, 95.f);
                return;
            }
            // group title for a macro: its age, or its first letter
            auto group = [this](MacroInfo const& m) -> std::string {
                if (m_sort == 2) return "";
                if (m_sort == 3) return m.name.empty() ? std::string("#")
                    : std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(m.name[0]))));
                auto hours = std::chrono::duration_cast<std::chrono::hours>(std::filesystem::file_time_type::clock::now() - m.time).count();
                return hours < 24 ? "TODAY" : hours < 24 * 7 ? "THIS WEEK" : hours < 24 * 30 ? "THIS MONTH" : "OLDER";
            };
            float const view = 176.f, row = 38.f, head = 16.f;
            std::vector<std::string> titles;
            std::string last;
            float total = 0;
            for (auto& m : found) {
                auto name = group(m);
                titles.push_back(name == last ? std::string() : name);
                total += row + (name == last ? 0.f : head);
                last = name;
            }
            float height = std::max(view, total);
            auto scroll = SmoothScroll::create({ WIDE, view });
            m_scroll = scroll;
            scroll->setPosition({ LEFT, 12.f });
            scroll->m_contentLayer->setContentSize({ WIDE, height });
            m_list->addChild(scroll);
            float top = height;
            for (size_t i = 0; i < found.size(); i++) {
                auto const m = found[i];
                auto layer = scroll->m_contentLayer;
                if (!titles[i].empty()) {
                    put(layer, text(titles[i], .34f, YELLOW), 8.f, top - head / 2, 0.f);
                    top -= head;
                }
                float y = top - row / 2;
                top -= row;
                put(layer, card(WIDE, 35.f, 26), WIDE / 2, y);
                put(layer, fit(text(m.name, .42f), WIDE - 110.f), 10.f, y + 6.f, 0.f);
                static char const* const badge[] = { "Player 1", "Player 2", "Full", "Simple" };
                auto info = m.kind == 2 ? fmt::format("P1 {}   P2 {}   frame {}", m.inputs[0], m.inputs[1], m.frames)
                    : fmt::format("{}   {} inputs   frame {}", badge[m.kind], m.inputs[0] + m.inputs[1], m.frames);
                put(layer, text(info, .3f, GREY), 10.f, y - 9.f, 0.f);
                auto menu = CCMenu::create();
                menu->ignoreAnchorPointForPosition(false);
                menu->setAnchorPoint({ 0.f, 0.f });
                menu->setContentSize({ WIDE, 35.f });
                menu->setPosition({ 0.f, y - 17.5f });
                layer->addChild(menu);
                auto add = [&](char const* file, float x, std::function<void()> fn) {
                    auto b = item(roundFace(fmt::format("{}/{}.png", Mod::get()->getID(), file).c_str(), 25.f, DARK, ccWHITE), std::move(fn));
                    b->setPosition({ x, 17.5f });
                    menu->addChild(b);
                };
                add("load", WIDE - 76.f, [this, m] { use(m); });
                add("edit", WIDE - 47.f, [this, m] {
                    RenamePopup::open(m.path, [self = Ref(this)] {
                        self->reload();
                    });
                });
                add("trash", WIDE - 18.f, [this, m] {
                    geode::createQuickPopup("Delete", "Delete <cr>" + m.name + "</c>?", "Keep", "Delete",
                        [self = Ref(this), path = m.path](auto, bool yes) {
                            if (!yes) return;
                            std::error_code ec;
                            std::filesystem::remove(path, ec);
                            self->reload();
                        });
                });
            }
            scroll->m_contentLayer->setPosition({ 0.f, std::min(0.f, view - height + m_scrolled) });
            handleTouchPriority(this);
        }

        // load a macro and select the players it belongs to
        void use(MacroInfo const& m) {
            bool one = m.kind == 0, two = m.kind == 1;
            loadAsync(m.path, !two, !one, [kind = m.kind, name = m.name](bool ok) {
                if (!ok) return notify("Could not read that file");
                auto& s = state();
                s.full = kind == 2;
                s.fullName = kind == 2 ? name : std::string();
                s.status.clear();
                s.layer[0] = kind != 1;
                s.layer[1] = kind == 1 || kind == 2;
                notify("Loaded " + name);
            });
        }

        void framePage() {
            toggle("Frame advance", 232.f, state().advance, [](bool) { toggleAdvance(); });
            choice("Hold speed", 200.f, "hold-rate", 45, { 1, 2, 4, 8, 12, 20, 30, 45, 60, 120, 240 },
                [](int v) { return fmt::format("{}/s", v); });
            choice("Delay before repeat", 170.f, "step-delay", 150, { 0, 100, 150, 200, 300, 500, 800 },
                [](int v) { return fmt::format("{} ms", v); });
            static int const presets[] = { 4, 12, 30, 60, 240 };
            for (int i = 0; i < 5; i++) {
                int v = presets[i];
                button(fmt::format("{}/s", v), LEFT + WIDE / 10 * (2 * i + 1), 136.f, WIDE / 5 - 8.f,
                    [this, v] { setStepRate(v); refresh(); }, stepRate() == v);
            }
            label(fmt::format("Holding Step plays at {:.3g}x of real speed", stepRate() / 240.f), MID, 108.f, .36f, YELLOW, .5f);
            toggle("Round buttons on screen", 80.f, Mod::get()->getSettingValue<bool>("frame-buttons"), [](bool v) {
                Mod::get()->setSettingValue<bool>("frame-buttons", v);
                refreshFrameButtons();
            });
            label("Tap Step for one frame, hold it to keep going", MID, 30.f, .34f, GREY, .5f);
        }

        void renderPage() {
            static char const* res[] = { "Window", "720p", "1080p", "1440p", "4K" };
            static char const* codec[] = { "Auto (fast)", "NVENC", "AMF", "x264 (CPU)", "Intel QSV" };
            choice("Resolution", 238.f, "render-res", 2, { 0, 1, 2, 3, 4 }, [](int v) { return std::string(res[std::clamp(v, 0, 4)]); });
            choice("FPS", 211.f, "render-fps", 60, { 30, 60, 120, 240 }, [](int v) { return fmt::to_string(v); });
            choice("Bitrate", 184.f, "render-bitrate", 25, { 8, 12, 18, 25, 40, 60, 100 }, [](int v) { return fmt::format("{} Mbps", v); });
            choice("Encoder", 157.f, "render-codec", 0, { 0, 1, 2, 3, 4 }, [](int v) { return std::string(codec[std::clamp(v, 0, 4)]); });
            choice("Seconds after the end", 130.f, "render-tail", 4, { 1, 2, 3, 4, 6, 10 }, [](int v) { return fmt::format("{} s", v); });
            choice("Music volume", 103.f, "render-volume", 100, { 25, 50, 75, 100 }, [](int v) { return fmt::format("{}%", v); });
            flag("Level music", 76.f, "render-music", true);
            flag("Hide all UI", 49.f, "render-hide-ui", true);
            bool ready = !render::ffmpegPath().empty();
            button(ready ? "FFmpeg ready" : "Download FFmpeg", LEFT + 60.f, 19.f, 120.f, [ready] {
                if (ready) return notify("FFmpeg is already installed");
                render::downloadFFmpeg();
            });
            button("Videos folder", MID, 19.f, 108.f, [] { utils::file::openFolder(paths::native(render::outputDir())); });
            button("RENDER", LEFT + WIDE - 56.f, 19.f, 112.f, [this] {
                if (!PlayLayer::get()) return notify("Open the level first");
                closeThen([] { render::start(); });
            }, true);
        }

        static bool mobileDefault() {
#ifdef GEODE_IS_MOBILE
            return true;
#else
            return false;
#endif
        }

        void speedPage() {
            static std::vector<int> const values = { 5, 10, 20, 25, 33, 50, 60, 75, 80, 90, 95, 100,
                105, 110, 125, 150, 175, 200, 250, 300, 400, 500, 1000 };
            auto set = [this](std::string const& key, bool v) {
                Mod::get()->setSavedValue<bool>(key, v);
                state().speedHeld[0] = state().speedHeld[1] = false;
                refreshFrameButtons();
            };
            for (int i = 0; i < 2; i++) {
                float const y = 234.f - 90.f * i;
                auto key = fmt::format("speed{}-", i + 1);
                bool on = Mod::get()->getSavedValue<bool>(key + "on", false);
                bool hold = Mod::get()->getSavedValue<bool>(key + "hold", false);
                bool release = Mod::get()->getSavedValue<bool>(key + "release", false);
                toggle(fmt::format("Speed slot {}", i + 1), y, on, [set, key](bool v) { set(key + "on", v); });

                int now = speedPercent(i), index = 0;
                for (int n = 0; n < static_cast<int>(values.size()); n++) if (values[n] <= now) index = n;
                stepper("Speed", y - 28.f, fmt::format("{:g}x", now / 100.f), [key, index](int d) {
                    int next = std::clamp(index + d, 0, static_cast<int>(values.size()) - 1);
                    Mod::get()->setSavedValue<int>(key + "percent", values[next]);
                });

                float const w = (WIDE - 16.f) / 3;
                button("Toggle", LEFT + w / 2, y - 56.f, w, [this, set, key] { set(key + "hold", false); refresh(); }, !hold);
                button("Hold", LEFT + WIDE / 2, y - 56.f, w, [this, set, key] { set(key + "hold", true); refresh(); }, hold);
                if (hold) button(release ? "Hold = OFF" : "Hold = ON", LEFT + WIDE - w / 2, y - 56.f, w,
                    [this, set, key, release] { set(key + "release", !release); refresh(); });
            }
            toggle("On screen S1 / S2 buttons", 52.f, Mod::get()->getSavedValue<bool>("speed-buttons",
                mobileDefault()), [set](bool v) { set("speed-buttons", v); });
            label("Keys are set in the Keys tab. TPS follows the game or Eclipse.", MID, 22.f, .3f, GREY, .5f);
        }

        void assistPage() {
            toggle("Noclip", 232.f, state().noclip, [](bool v) { state().noclip = v; });
            speedRow(200.f);
            backing(MID, 168.f, WIDE, 26.f);
            label("Scarlet Utils", LEFT + 10.f, 168.f);
            bool found = Loader::get()->isModLoaded("scarlet.utils");
            label(found ? "Detected: its clicks are recorded" : "Not installed", LEFT + WIDE - 10.f, 168.f, .32f, found ? YELLOW : GREY, 1.f);
            toggle("Gravity lock (play in normal gravity)", 136.f, Mod::get()->getSavedValue<bool>("grav-lock", false), [](bool v) {
                Mod::get()->setSavedValue<bool>("grav-lock", v);
                if (state().mode == Mode::Record) state().macroLock = v;
            });
            label("Portals, pads and orbs only turn the icon (spiders stay normal)", MID, 106.f, .32f, GREY, .5f);
            label("Silicate .slc files: put them in the macro folder", MID, 86.f, .32f, GREY, .5f);
        }

        void keysPage() {
            static std::pair<char const*, char const*> const binds[] = {
                { "Open menu", "open-menu" }, { "Record", "record" }, { "Play", "play" },
                { "Stop / save render", "stop" }, { "Cancel render", "render-cancel" }, { "Frame advance", "frame-advance" }, { "Step (hold)", "step-frame" },
                { "Speed slot 1", "speed-1" }, { "Speed slot 2", "speed-2" },
            };
            float y = 232.f;
            for (auto [name, key] : binds) {
                backing(MID, y, WIDE, 23.f);
                label(name, LEFT + 10.f, y);
                auto setting = std::static_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(key));
                auto const& value = setting->getValue();
                bool waiting = m_capturing == key;
                std::string shown = waiting ? "Press a key..." : value.empty() ? "None" : value.front().toString();
                button(shown, LEFT + WIDE - 64.f, y, 120.f, [this, key = std::string(key)] {
                    m_capturing = key;
                    state().capturingKey = true;
                    refresh();
                }, waiting);
                y -= 25.f;
            }
            label("Esc cancels, Backspace clears", MID, 11.f, .34f, GREY, .5f);
        }

        void settingsPage() {
            backing(MID, 222.f, WIDE, 44.f);
            label("Installed: " + Mod::get()->getVersion().toVString(), LEFT + 10.f, 230.f, .5f, YELLOW);
            label(update::latest().empty() ? std::string("Latest: not checked yet") : "Latest release: " + update::latest(), LEFT + 10.f, 213.f, .32f, GREY);
            button("Check for update", LEFT + WIDE - 62.f, 222.f, 112.f, [] { update::check(false); });
            toggle("Check for updates on startup", 182.f, Mod::get()->getSettingValue<bool>("auto-update"), [](bool v) {
                Mod::get()->setSettingValue<bool>("auto-update", v);
            });
            button("GitHub page", LEFT + WIDE / 4, 146.f, WIDE / 2 - 8.f, [] {
                utils::web::openLinkInBrowser("https://github.com/VisualC5x/MOZ-UNIT-ALPHA");
            });
            toggle("Matte menu (no glass or glow)", 82.f, Mod::get()->getSavedValue<bool>("matte", false), [this](bool v) {
                Mod::get()->setSavedValue<bool>("matte", v);
                // only the background is swapped, the menu stays open
                if (auto old = m_mainLayer->getChildByID("xmas-sky"_spr)) old->removeFromParent();
                xmas::backdrop(m_mainLayer, { MENU_W, MENU_H }, true);
            });
            button("Releases & downloads", MID, 114.f, 200.f, [] { update::releases(); }, true);
            button("Open mod folder", LEFT + WIDE * .75f, 146.f, WIDE / 2 - 8.f, [] { utils::file::openFolder(paths::native(paths::saveDir())); });
        }

        void build() {
            // keep the list where it was when the page is rebuilt
            keepScroll();
            m_scroll = nullptr;
            m_list = nullptr;
            if (m_page) m_page->removeFromParent();
            m_page = CCNode::create();
            m_mainLayer->addChild(m_page, 2);
            m_menu = CCMenu::create();
            m_menu->setPosition({ 0.f, 0.f });
            m_page->addChild(m_menu, 2);

            m_title->setString(TABS[m_tab]);
            for (int i = 0; i < 8; i++) {
                m_tabLabels[i]->setColor(i == m_tab ? INK : ccWHITE);
                m_tabIcons[i]->setColor(i == m_tab ? INK : YELLOW);
            }
            m_highlight->stopAllActions();
            m_highlight->runAction(CCEaseSineOut::create(CCMoveTo::create(.28f, { 53.f, 232.f - 28.f * m_tab })));

            switch (m_tab) {
                case 0: macroPage(); break;
                case 1: filesPage(); break;
                case 2: framePage(); break;
                case 3: renderPage(); break;
                case 4: assistPage(); break;
                case 5: keysPage(); break;
                case 6: settingsPage(); break;
                default: speedPage(); break;
            }
            // only a new tab slides and fades in, a pressed button just updates
            if (m_lastTab != -1 && m_lastTab != m_tab) {
                m_page->setPosition({ 0.f, -8.f });
                m_page->runAction(CCEaseSineOut::create(CCMoveTo::create(.28f, { 0.f, 0.f })));
                fade(m_page, .28f, true);
            }
            m_lastTab = m_tab;
            if (m_busy) {
                // nothing on the page can be pressed while a macro is being read
                m_menu->setEnabled(false);
                put(m_page, card(WIDE, 70.f, 200), MID, 130.f)->setZOrder(8);
                auto wait = CCNode::create();
                m_page->addChild(wait, 9);
                spinner(wait, MID, 140.f);
            }
        }

        bool onKey(KeyboardInputData& data) {
            if (m_capturing.empty() || data.action != KeyboardInputData::Action::Press) return false;
            // wait for the real key when only a modifier went down
            switch (data.key) {
                case KEY_Shift: case KEY_Control: case KEY_Alt:
                case KEY_LeftShift: case KEY_RightShift:
                case KEY_LeftControl: case KEY_RightContol:
                    return true;
                default: break;
            }
            if (data.key != KEY_Escape) {
                auto setting = std::static_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(m_capturing));
                if (data.key == KEY_Backspace) setting->setValue({});
                else setting->setValue({ Keybind(data.key, data.modifiers) });
            }
            m_capturing.clear();
            // released a tick later so the same press cannot trigger the new bind
            queueInMainThread([] { state().capturingKey = false; });
            refresh();
            return true;
        }

        bool init() {
            if (!Popup::init(MENU_W, MENU_H)) return false;
            // a touch smaller overall, and never wider or taller than the screen
            auto win = CCDirector::get()->getWinSize();
            m_mainLayer->setScale(std::min({ .94f, (win.width - 8.f) / MENU_W, (win.height - 8.f) / MENU_H }));
            m_noElasticity = true;
            m_bgSprite->setVisible(false);
            auto close = roundFace("plus.png"_spr, 26.f, YELLOW, INK);
            // a plus turned by 45 degrees is our close cross
            if (auto cross = static_cast<CCNode*>(close->getChildren()->lastObject())) cross->setRotation(45.f);
            auto closeButton = item(close, [this] { this->onClose(nullptr); });
            closeButton->setPosition({ 2.f, 288.f });
            m_closeBtn->setVisible(false);
            m_closeBtn->setEnabled(false);
            m_buttonMenu->addChild(closeButton);

            auto plate = put(m_mainLayer, CCSprite::create("panel.png"_spr), MENU_W / 2, 145.f);
            plate->setZOrder(-2);
            plate->setVisible(false);
            xmas::backdrop(m_mainLayer, { MENU_W, MENU_H }, true);
            auto logo = CCSprite::create("btn.png"_spr);
            logo->setScale(30.f / logo->getContentSize().height);
            put(m_mainLayer, logo, 24.f, 265.f);
            put(m_mainLayer, text("MOZ Unit", .46f, YELLOW), 40.f, 265.f, 0.f);
            m_title = text("Macro", .72f);
            put(m_mainLayer, m_title, LEFT, 267.f, 0.f);

            m_highlight = pill(96.f, 24.f, YELLOW);
            m_highlight->setPosition({ 53.f, 232.f });
            m_mainLayer->addChild(m_highlight);
            auto tabs = CCMenu::create();
            tabs->setPosition({ 0.f, 0.f });
            m_mainLayer->addChild(tabs, 3);
            for (int i = 0; i < 8; i++) {
                auto face = CCNode::create();
                face->setContentSize({ 96.f, 24.f });
                auto pic = icon(fmt::format("{}/{}.png", Mod::get()->getID(), i < 7 ? TAB_ICONS[i] : "play").c_str(), 12.f, YELLOW);
                put(face, pic, 17.f, 12.f);
                auto name = text(TABS[i], .38f);
                put(face, name, 30.f, 12.f, 0.f);
                m_tabIcons.push_back(pic);
                m_tabLabels.push_back(name);
                auto b = item(face, [this, i] { select(i); });
                b->setPosition({ 53.f, 232.f - 28.f * i });
                tabs->addChild(b);
            }
            // Christmas mode switch, top right
            auto snowButton = item(roundFace("step.png"_spr, 22.f, xmas::on() ? YELLOW : DARK, ccWHITE), [] {
                xmas::set(!xmas::on());
                queueInMainThread([] {
                    auto scene = CCDirector::get()->getRunningScene();
                    if (!scene) return;
                    reopen();
                    xmas::attach(scene->getChildByType<PauseLayer>(0));
                });
            });
            // a six armed snowflake over the button face
            if (auto holder = static_cast<CCNode*>(snowButton->getNormalImage())) {
                auto face = static_cast<CCNode*>(holder->getChildren()->lastObject());
                if (auto pic = static_cast<CCNode*>(face->getChildren()->lastObject())) pic->setVisible(false);
                auto flake = CCDrawNode::create();
                for (int i = 0; i < 3; i++) {
                    float a = i * 1.0472f, c = std::cos(a) * 7.f, s = std::sin(a) * 7.f;
                    flake->drawSegment({ 11.f - c, 11.f - s }, { 11.f + c, 11.f + s }, .9f, { 1, 1, 1, 1 });
                }
                face->addChild(flake, 5);
            }
            snowButton->setPosition({ MENU_W - 18.f, 268.f });
            m_buttonMenu->addChild(snowButton);

            m_tab = s_place.tab;
            m_kind = s_place.kind;
            m_sort = s_place.sort;
            m_search = s_place.search;
            m_scrolled = s_place.scrolled;
            m_highlight->setPosition({ 53.f, 232.f - 28.f * m_tab });
            if (m_tab == 1) reload();
            m_keys = KeyboardInputEvent().listen([this](KeyboardInputData& data) { return this->onKey(data); }, -1000);
            build();
            return true;
        }

        void keyBackClicked() override {
            if (m_capturing.empty()) Popup::keyBackClicked();
        }
        void onExit() override {
            keepScroll();
            s_place = { m_tab, m_kind, m_sort, m_scrolled, m_search };
            state().capturingKey = false;
            Popup::onExit();
        }

        void finishClose() { Popup::onClose(nullptr); }

    public:
        void show() override {
            Popup::show();
            if (!quietShow) fade(m_mainLayer, .32f, true);
        }
        void onClose(CCObject*) override {
            if (m_closing) return;
            m_closing = true;
            fade(m_mainLayer, .2f, false);
            this->runAction(CCSequence::create(CCDelayTime::create(.2f),
                CCCallFunc::create(this, callfunc_selector(MozMenu::finishClose)), nullptr));
        }
        // close right now, without the fade
        void shut() { Popup::onClose(nullptr); }
        static MozMenu* create() {
            auto ret = new MozMenu();
            if (ret->init()) { ret->autorelease(); return ret; }
            delete ret;
            return nullptr;
        }
    };
}

namespace {
    void reopen() {
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene) return;
        if (auto old = static_cast<MozMenu*>(scene->getChildByID("moz-menu"_spr))) {
            old->setID("moz-closing"_spr);
            old->shut();
            quietShow = true;
            moz::openMenu();
            quietShow = false;
        }
    }
}

namespace moz {
    void openMenu() {
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene || render::active() || scene->getChildByID("marker"_spr)) return;
        // the same button closes it again
        if (auto open = static_cast<MozMenu*>(scene->getChildByID("moz-menu"_spr))) return open->onClose(nullptr);
        if (auto pl = PlayLayer::get()) if (!pl->m_isPaused) pl->pauseGame(false);
        xmas::theme();
        auto menu = MozMenu::create();
        menu->setID("moz-menu"_spr);
        menu->show();
    }
}
