#include "core.hpp"
#include "slc.hpp"
#include <fstream>

namespace moz {
    State& state() {
        static State s;
        return s;
    }

    unsigned frameOf(GJBaseGameLayer* l) { return std::max<int>(0, l->m_gameState.m_currentProgress); }

    size_t reach(Track const& t) {
        return std::max<size_t>(t.pos.size(), t.in.empty() ? 0 : t.in.back().frame + 1);
    }

    Track const& best(int p) {
        auto& s = state();
        return reach(s.t[p]) >= reach(s.last[p]) ? s.t[p] : s.last[p];
    }

    void notify(std::string const& text) { Notification::create(text)->show(); }

    std::filesystem::path macroDir() {
        auto dir = paths::saveDir() / "macros";
        (void) utils::file::createDirectoryAll(paths::native(dir));
        return dir;
    }

    // the bitmap font and Windows file names both want plain ASCII
    std::string cleanName(std::string const& raw) {
        std::string out;
        for (unsigned char c : raw)
            if (c < 128 && (std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '[' || c == ']' || c == '+')) out += static_cast<char>(c);
        while (!out.empty() && out.back() == ' ') out.pop_back();
        while (!out.empty() && out.front() == ' ') out.erase(out.begin());
        return out.substr(0, 64);
    }

    std::string macroName(int kind) {
        auto& s = state();
        if (auto n = cleanName(s.name); !n.empty()) return n;
        static char const* const kinds[] = { "P1", "P2", "Full", "Simple" };
        auto level = cleanName(s.levelName);
        if (level.empty()) level = "Macro";
        return cleanName(fmt::format("{} [ID {}] {} Bot", level, std::max(s.levelID, 0), kinds[std::clamp(kind, 0, 3)]));
    }

    std::string currentName() {
        auto& s = state();
        return macroName(!s.twoPlayer || s.simple ? 3 : s.full || (s.layer[0] && s.layer[1]) ? 2 : s.layer[1] ? 1 : 0);
    }

    struct Parsed { Track t[2]; bool twoPlayer = true; bool simple = false; };

    // Silicate macros carry inputs only, so they always play as a plain bot
    static std::optional<Parsed> parseSilicate(std::filesystem::path const& path) {
        std::ifstream file(path, std::ios::binary);
        slc::Macro macro;
        if (!file || !slc::read(file, macro)) return std::nullopt;
        Parsed out;
        out.simple = true;
        double scale = 240.0 / macro.tps;
        for (auto& e : macro.events)
            out.t[e.second ? 1 : 0].in.push_back({ static_cast<unsigned>(e.frame * scale + .5), e.button, e.down });
        return out;
    }

    static std::optional<Parsed> parse(std::filesystem::path const& path) {
        if (path.extension() == ".slc") return parseSilicate(path);
        auto text = utils::file::readString(paths::native(path));
        if (!text) return std::nullopt;
        auto json = matjson::parse(text.unwrap());
        if (!json) return std::nullopt;
        auto root = json.unwrap();
        Parsed out;
        out.twoPlayer = root["moz2p"].asBool().unwrapOr(true);
        out.simple = root["mozSimple"].asBool().unwrapOr(false);
        // other bots may save at another TPS; the game here counts 240 per second
        double rate = root["framerate"].asDouble().unwrapOr(240.0);
        double scale = rate > 0 ? 240.0 / rate : 1.0;
        for (auto& v : root["inputs"]) {
            int p = v["2p"].asBool().unwrapOr(false) ? 1 : 0;
            out.t[p].in.push_back({ static_cast<unsigned>(v["frame"].asInt().unwrapOr(0) * scale + .5),
                static_cast<int>(v["btn"].asInt().unwrapOr(1)), v["down"].asBool().unwrapOr(false) });
        }
        for (auto& v : root["mozFixes"]) {
            int p = v["p"].asInt().unwrapOr(0) ? 1 : 0;
            size_t f = static_cast<size_t>(v["f"].asInt().unwrapOr(0) * scale + .5);
            if (f > 5000000) continue;
            if (f >= out.t[p].pos.size()) out.t[p].pos.resize(f + 1);
            out.t[p].pos[f] = { static_cast<float>(v["x"].asDouble().unwrapOr(0)),
                static_cast<float>(v["y"].asDouble().unwrapOr(0)),
                static_cast<float>(v["r"].asDouble().unwrapOr(0)), true };
        }
        // playback needs them in time order; same frame keeps file order
        for (auto& t : out.t) std::stable_sort(t.in.begin(), t.in.end(),
            [](Input const& a, Input const& b) { return a.frame < b.frame; });
        return out;
    }

    std::vector<MacroInfo> listMacros() {
        std::vector<MacroInfo> out;
        // the save dir itself holds macros made by older versions
        for (auto const& dir : { macroDir(), paths::saveDir() }) {
            std::error_code ec;
            for (auto const& e : std::filesystem::directory_iterator(dir, ec)) {
                if (e.path().extension() != ".gdr" && e.path().extension() != ".slc") continue;
                MacroInfo info { e.path(), paths::text(e.path().stem()) };
                if (auto p = parse(e.path())) {
                    for (int i = 0; i < 2; i++) {
                        info.inputs[i] = p->t[i].in.size();
                        if (!p->t[i].in.empty()) info.frames = std::max(info.frames, p->t[i].in.back().frame);
                    }
                    info.kind = !p->twoPlayer || p->simple ? 3 : info.inputs[0] && info.inputs[1] ? 2 : info.inputs[1] ? 1 : 0;
                }
                info.time = std::filesystem::last_write_time(e.path(), ec);
                out.push_back(std::move(info));
            }
        }
        std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return a.name < b.name; });
        return out;
    }

    bool saveMacro(bool l1, bool l2, bool quiet) {
        auto& s = state();
        bool want[2] = { l1, l2 };
        // normal levels keep everything on layer 1
        if (!s.twoPlayer) { want[0] = true; want[1] = false; }
        else if (s.simple) want[0] = want[1] = true;
        auto inputs = matjson::Value::array();
        auto fixes = matjson::Value::array();
        for (int p = 0; p < 2; p++) {
            auto& t = best(p);
            if (want[p]) for (auto& i : t.in) inputs.push(matjson::makeObject({
                {"frame", i.frame}, {"btn", i.button}, {"2p", p == 1}, {"down", i.down}
            }));
            // outside 2 player levels both icons follow layer 1
            if (want[p] || (p == 1 && !s.twoPlayer && want[0]))
                for (size_t f = 0; f < t.pos.size(); f++) if (t.pos[f].set) fixes.push(matjson::makeObject({
                    {"f", f}, {"p", p}, {"x", t.pos[f].x}, {"y", t.pos[f].y}, {"r", t.pos[f].rot}
                }));
        }
        if (inputs.size() == 0) {
            if (!quiet) notify("Nothing to save yet");
            return false;
        }
        auto root = matjson::makeObject({
            {"gameVersion", 2.2}, {"version", 1.0}, {"author", "MOZ Unit"}, {"framerate", 240.0},
            {"bot", matjson::makeObject({{"name", "MOZ Unit"}, {"version", "2.0.0"}})},
            {"moz2p", s.twoPlayer}, {"mozSimple", s.simple}, {"inputs", inputs}, {"mozFixes", fixes}
        });
        auto name = macroName(!s.twoPlayer || s.simple ? 3 : want[0] && want[1] ? 2 : want[1] ? 1 : 0);
        auto res = utils::file::writeString(paths::native(macroDir() / (name + ".gdr")), root.dump(matjson::NO_INDENTATION));
        notify(res ? "Saved " + name : std::string("Save failed"));
        return res.isOk();
    }

    bool loadMacro(std::filesystem::path const& path, bool l1, bool l2) {
        auto parsed = parse(path);
        if (!parsed) return false;
        auto& s = state();
        stopBot(true);
        bool want[2] = { l1, l2 };
        if (PlayLayer::get() && !s.twoPlayer) want[0] = true;
        if (!parsed->twoPlayer) want[1] = want[0];
        if (parsed->simple) want[0] = want[1] = true;
        s.simple = parsed->simple;
        if (parsed->simple) s.full = false;
        for (int p = 0; p < 2; p++) if (want[p]) {
            s.t[p] = std::move(parsed->t[p]);
            s.last[p] = {};
        }
        if (!PlayLayer::get()) {
            // loaded from the main menu: keep it when a level is opened next
            s.twoPlayer = parsed->twoPlayer;
            s.levelID = -1;
        }
        return true;
    }

    bool renameMacro(std::filesystem::path const& path, std::string const& to) {
        auto name = cleanName(to);
        if (name.empty()) return false;
        auto target = path.parent_path() / (name + paths::text(path.extension()));
        std::error_code ec;
        if (std::filesystem::exists(target, ec)) return false;
        std::filesystem::rename(path, target, ec);
        if (!ec && state().name == paths::text(path.stem())) state().name = name;
        return !ec;
    }
}
