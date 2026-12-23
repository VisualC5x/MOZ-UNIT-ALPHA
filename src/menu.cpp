#include "core.hpp"
#include "ui.hpp"
#include "xmas.hpp"
#include <Geode/ui/TextInput.hpp>

using namespace moz;
using namespace moz::ui;

namespace {
    constexpr float LEFT = 116.f, WIDE = 314.f, MID = LEFT + WIDE / 2;
    char const* const TABS[] = { "Macro", "Files", "Frame", "Render", "Assist", "Keys", "Settings" };
    char const* const TAB_ICONS[] = { "t_macro", "t_files", "t_frame", "t_render", "t_assist", "t_keys", "t_settings" };

    class RenamePopup : public geode::Popup {
        bool init(std::filesystem::path path, std::function<void()> done) {
            if (!Popup::init(240.f, 120.f)) return false;
            this->setTitle("Rename macro");
            auto name = std::make_shared<std::string>(paths::text(path.stem()));
            auto input = TextInput::create(200.f, "Name", "ui.fnt"_spr);
            input->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_");
            input->setMaxCharCount(40);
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

    class MozMenu;
    void reopen();

    class MozMenu : public geode::Popup {
        CCNode* m_page = nullptr;
        CCMenu* m_menu = nullptr;
        CCNode* m_highlight = nullptr;
        CCLabelBMFont* m_title = nullptr;
        std::vector<CCLabelBMFont*> m_tabLabels;
        std::vector<CCSprite*> m_tabIcons;
        std::vector<MacroInfo> m_macros;
        int m_tab = 0, m_filePage = 0;
        std::string m_capturing;
        ListenerHandle m_keys;

        // rebuilding inside a button callback would delete the button mid-press
        void refresh() {
            queueInMainThread([self = Ref(this)] { if (!self->getParent()) return; self->build(); });
        }
        void select(int tab) {
            m_tab = tab;
            m_capturing.clear();
            state().capturingKey = false;
            if (tab == 1) m_macros = listMacros();
            refresh();
        }
        // close the menu, unpause, then run
        void closeThen(std::function<void()> fn) {
            queueInMainThread([self = Ref(this), fn] {
                self->onClose(nullptr);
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
            stepper("Game speed", y, fmt::format("{}x", state().speed), [index](int d) {
                state().speed = speeds[std::clamp(index + d, 0, 7)];
            });
        }

        // ---- pages ----
        void macroPage() {
            auto& s = state();
            backing(MID, 232.f, WIDE, 28.f);
            label("Name", LEFT + 10.f, 232.f);
            auto input = TextInput::create(230.f, "Replay name", "ui.fnt"_spr);
            input->hideBG();
            input->setScale(.8f);
            input->setMaxCharCount(40);
            input->setFilter("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_");
            input->setString(s.name);
            input->setCallback([](std::string const& v) { state().name = v; });
            put(m_page, input, LEFT + 175.f, 232.f);

            for (int p = 0; p < 2; p++) {
                bool on = s.layer[p];
                auto face = CCNode::create();
                face->setContentSize({ 153.f, 36.f });
                put(face, pill(153.f, 36.f, on ? YELLOW : DARK), 76.5f, 18.f);
                put(face, text(p ? "PLAYER 2" : "PLAYER 1", .5f, on ? INK : ccWHITE), 76.5f, 23.f);
                put(face, text(fmt::format("{} inputs", best(p).in.size()), .3f, on ? INK : GREY), 76.5f, 10.f);
                add(face, LEFT + 76.5f + 161.f * p, 194.f, [this, p] {
                    auto& s = state();
                    // at least one layer stays picked
                    if (s.layer[p] && !s.layer[1 - p]) return;
                    s.layer[p] = !s.layer[p];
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
            round("record", "Record", x, 145.f, 33.f, [this] { closeThen([] { startRecord(); }); }, s.mode == Mode::Record);
            round("play", "Play", x += gap, 145.f, 33.f, [this] { closeThen([] { startPlay(); }); }, s.mode == Mode::Play);
            round("stop", "Stop", x += gap, 145.f, 33.f, [this] { stopBot(); refresh(); });
            round("save", "Save", x += gap, 145.f, 33.f, [] { saveMacro(state().layer[0], state().layer[1]); });
            round("load", "Load", x += gap, 145.f, 33.f, [this] {
                auto ok = loadMacro(macroDir() / (currentName() + ".gdr"), state().layer[0], state().layer[1]);
                notify(ok ? "Loaded " + currentName() : std::string("No saved macro with this name"));
                refresh();
            });
            round("combine", "Combine", x += gap, 145.f, 33.f, [this] {
                if (best(0).in.empty() || best(1).in.empty()) return notify("Record or load both players first");
                auto& name = state().name;
                if (!name.ends_with(" combo")) name = currentName().substr(0, 34) + " combo";
                saveMacro(true, true);
                state().layer[0] = state().layer[1] = true;
                refresh();
            });

            speedRow(60.f);
            auto level = PlayLayer::get();
            std::string hint = !level ? "Open a level to record or play"
                : state().twoPlayer ? "2 player level: players are separate"
                : "Normal level: everything goes to Player 1";
            label(hint, MID, 26.f, .34f, GREY, .5f);
        }

        void filesPage() {
            constexpr int PER = 5;
            int pages = std::max(1, (static_cast<int>(m_macros.size()) + PER - 1) / PER);
            m_filePage = std::clamp(m_filePage, 0, pages - 1);
            if (m_macros.empty()) label("No saved .gdr macros yet", MID, 150.f, .45f, GREY, .5f);
            for (int i = 0; i < PER; i++) {
                int index = m_filePage * PER + i;
                if (index >= static_cast<int>(m_macros.size())) break;
                auto const m = m_macros[index];
                float y = 228.f - 39.f * i;
                backing(MID, y, WIDE, 35.f);
                put(m_page, fit(text(m.name, .44f), 190.f), LEFT + 10.f, y + 6.f, 0.f);
                label(fmt::format("L1 {}   L2 {}", m.inputs[0], m.inputs[1]), LEFT + 10.f, y - 9.f, .3f, GREY);
                round("load", "", LEFT + WIDE - 78.f, y, 25.f, [this, m] {
                    bool ok = loadMacro(m.path, state().layer[0], state().layer[1]);
                    notify(ok ? "Loaded " + m.name : std::string("Could not read that file"));
                });
                round("edit", "", LEFT + WIDE - 48.f, y, 25.f, [this, m] {
                    RenamePopup::open(m.path, [self = Ref(this)] {
                        self->m_macros = listMacros();
                        self->refresh();
                    });
                });
                round("trash", "", LEFT + WIDE - 18.f, y, 25.f, [this, m] {
                    geode::createQuickPopup("Delete", "Delete <cr>" + m.name + "</c>?", "Keep", "Delete",
                        [self = Ref(this), path = m.path](auto, bool yes) {
                            if (!yes) return;
                            std::error_code ec;
                            std::filesystem::remove(path, ec);
                            self->m_macros = listMacros();
                            self->refresh();
                        });
                });
            }
            round("left", "", LEFT + 14.f, 24.f, 22.f, [this] { m_filePage--; refresh(); });
            label(fmt::format("{} / {}", m_filePage + 1, pages), LEFT + 52.f, 24.f, .38f, GREY, .5f);
            round("right", "", LEFT + 90.f, 24.f, 22.f, [this] { m_filePage++; refresh(); });
            button("Open folder", LEFT + WIDE - 55.f, 24.f, 110.f, [] { utils::file::openFolder(paths::native(macroDir())); });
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
                button(fmt::format("{}/s", v), LEFT + 29.f + 64.f * i, 136.f, 56.f,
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
            static char const* codec[] = { "x264 (CPU)", "NVENC", "AMF" };
            choice("Resolution", 238.f, "render-res", 2, { 0, 1, 2, 3, 4 }, [](int v) { return std::string(res[std::clamp(v, 0, 4)]); });
            choice("FPS", 211.f, "render-fps", 60, { 30, 60, 120, 240 }, [](int v) { return fmt::to_string(v); });
            choice("Bitrate", 184.f, "render-bitrate", 25, { 8, 12, 18, 25, 40, 60, 100 }, [](int v) { return fmt::format("{} Mbps", v); });
            choice("Encoder", 157.f, "render-codec", 0, { 0, 1, 2 }, [](int v) { return std::string(codec[std::clamp(v, 0, 2)]); });
            choice("Seconds after the end", 130.f, "render-tail", 4, { 1, 2, 3, 4, 6, 10 }, [](int v) { return fmt::format("{} s", v); });
            choice("Music volume", 103.f, "render-volume", 100, { 25, 50, 75, 100 }, [](int v) { return fmt::format("{}%", v); });
            flag("Level music", 76.f, "render-music", true);
            flag("Hide all UI", 49.f, "render-hide-ui", true);
            bool ready = !render::ffmpegPath().empty();
            button(ready ? "FFmpeg ready" : "Download FFmpeg", LEFT + 52.f, 19.f, 104.f, [ready] {
                if (ready) return notify("FFmpeg is already installed");
                render::downloadFFmpeg();
            });
            button("Videos folder", LEFT + 162.f, 19.f, 96.f, [] { utils::file::openFolder(paths::native(render::outputDir())); });
            button("RENDER", LEFT + WIDE - 46.f, 19.f, 92.f, [this] {
                if (!PlayLayer::get()) return notify("Open the level first");
                closeThen([] { render::start(); });
            }, true);
        }

        void assistPage() {
            toggle("Noclip", 232.f, state().noclip, [](bool v) { state().noclip = v; });
            speedRow(200.f);
        }

        void keysPage() {
            static std::pair<char const*, char const*> const binds[] = {
                { "Open menu", "open-menu" }, { "Record", "record" }, { "Play", "play" },
                { "Stop", "stop" }, { "Frame advance", "frame-advance" }, { "Step (hold)", "step-frame" },
            };
            float y = 232.f;
            for (auto [name, key] : binds) {
                backing(MID, y, WIDE, 27.f);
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
                y -= 32.f;
            }
            label("Esc cancels, Backspace clears", MID, 30.f, .34f, GREY, .5f);
        }

        void settingsPage() {
            backing(MID, 222.f, WIDE, 44.f);
            label("Installed: " + Mod::get()->getVersion().toVString(), LEFT + 10.f, 230.f, .5f, YELLOW);
            label(update::latest().empty() ? std::string("Latest: not checked yet") : "Latest release: " + update::latest(), LEFT + 10.f, 213.f, .32f, GREY);
            button("Check for update", LEFT + WIDE - 62.f, 222.f, 112.f, [] { update::check(false); });
            toggle("Check for updates on startup", 182.f, Mod::get()->getSettingValue<bool>("auto-update"), [](bool v) {
                Mod::get()->setSettingValue<bool>("auto-update", v);
            });
            button("GitHub page", LEFT + 77.f, 146.f, 150.f, [] {
                utils::web::openLinkInBrowser("https://github.com/VisualC5x/MOZ-UNIT-ALPHA");
            });
            toggle("Modern gradient style", 82.f, Mod::get()->getSavedValue<bool>("modern", false), [](bool v) {
                Mod::get()->setSavedValue<bool>("modern", v);
                queueInMainThread([] { reopen(); });
            });
            button("Releases & downloads", MID, 114.f, 200.f, [] { update::releases(); }, true);
            button("Open mod folder", LEFT + WIDE - 77.f, 146.f, 150.f, [] { utils::file::openFolder(paths::native(paths::saveDir())); });
        }

        void build() {
            if (m_page) m_page->removeFromParent();
            m_page = CCNode::create();
            m_mainLayer->addChild(m_page, 2);
            m_menu = CCMenu::create();
            m_menu->setPosition({ 0.f, 0.f });
            m_page->addChild(m_menu, 2);

            m_title->setString(TABS[m_tab]);
            for (int i = 0; i < 7; i++) {
                m_tabLabels[i]->setColor(i == m_tab ? INK : ccWHITE);
                m_tabIcons[i]->setColor(i == m_tab ? INK : YELLOW);
            }
            m_highlight->stopAllActions();
            m_highlight->runAction(CCEaseSineOut::create(CCMoveTo::create(.15f, { 53.f, 232.f - 31.f * m_tab })));

            switch (m_tab) {
                case 0: macroPage(); break;
                case 1: filesPage(); break;
                case 2: framePage(); break;
                case 3: renderPage(); break;
                case 4: assistPage(); break;
                case 5: keysPage(); break;
                default: settingsPage(); break;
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
            if (!Popup::init(440.f, 290.f)) return false;
            m_bgSprite->setVisible(false);
            auto close = roundFace("plus.png"_spr, 26.f, YELLOW, INK);
            // a plus turned by 45 degrees is our close cross
            if (auto cross = static_cast<CCNode*>(close->getChildren()->lastObject())) cross->setRotation(45.f);
            auto closeButton = item(close, [this] { this->onClose(nullptr); });
            closeButton->setPosition({ 2.f, 288.f });
            m_closeBtn->setVisible(false);
            m_closeBtn->setEnabled(false);
            m_buttonMenu->addChild(closeButton);

            put(m_mainLayer, CCSprite::create("panel.png"_spr), 220.f, 145.f)->setZOrder(-1);
            xmas::backdrop(m_mainLayer, { 440.f, 290.f }, true);
            auto logo = CCSprite::create("btn.png"_spr);
            logo->setScale(30.f / logo->getContentSize().height);
            put(m_mainLayer, logo, 24.f, 265.f);
            put(m_mainLayer, text("MOZ Unit", .46f, YELLOW), 40.f, 265.f, 0.f);
            m_title = text("Macro", .72f);
            put(m_mainLayer, m_title, LEFT, 267.f, 0.f);

            m_highlight = pill(96.f, 27.f, YELLOW);
            m_highlight->setPosition({ 53.f, 232.f });
            m_mainLayer->addChild(m_highlight);
            auto tabs = CCMenu::create();
            tabs->setPosition({ 0.f, 0.f });
            m_mainLayer->addChild(tabs, 3);
            for (int i = 0; i < 7; i++) {
                auto face = CCNode::create();
                face->setContentSize({ 96.f, 27.f });
                auto pic = icon(fmt::format("{}/{}.png", Mod::get()->getID(), TAB_ICONS[i]).c_str(), 13.f, YELLOW);
                put(face, pic, 17.f, 13.5f);
                auto name = text(TABS[i], .4f);
                put(face, name, 30.f, 13.5f, 0.f);
                m_tabIcons.push_back(pic);
                m_tabLabels.push_back(name);
                auto b = item(face, [this, i] { select(i); });
                b->setPosition({ 53.f, 232.f - 31.f * i });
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
            if (auto face = snowButton->getNormalImage()) {
                if (auto pic = static_cast<CCNode*>(face->getChildren()->lastObject())) pic->setVisible(false);
                auto flake = CCDrawNode::create();
                for (int i = 0; i < 3; i++) {
                    float a = i * 1.0472f, c = std::cos(a) * 7.f, s = std::sin(a) * 7.f;
                    flake->drawSegment({ 11.f - c, 11.f - s }, { 11.f + c, 11.f + s }, .9f, { 1, 1, 1, 1 });
                }
                face->addChild(flake, 5);
            }
            snowButton->setPosition({ 422.f, 268.f });
            m_buttonMenu->addChild(snowButton);

            m_keys = KeyboardInputEvent().listen([this](KeyboardInputData& data) { return this->onKey(data); }, -1000);
            build();
            return true;
        }

        void keyBackClicked() override {
            if (m_capturing.empty()) Popup::keyBackClicked();
        }
        void onExit() override {
            state().capturingKey = false;
            Popup::onExit();
        }

    public:
        void shut() { this->onClose(nullptr); }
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
            moz::openMenu();
        }
    }
}

namespace moz {
    void openMenu() {
        auto scene = CCDirector::get()->getRunningScene();
        if (!scene || scene->getChildByID("moz-menu"_spr) || render::active()) return;
        if (auto pl = PlayLayer::get()) if (!pl->m_isPaused) pl->pauseGame(false);
        xmas::theme();
        auto menu = MozMenu::create();
        menu->setID("moz-menu"_spr);
        menu->show();
    }
}
