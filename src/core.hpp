#pragma once
#include <Geode/Geode.hpp>
#include "paths.hpp"
using namespace geode::prelude;

// shared state of the bot. Layer 1 is index 0, layer 2 is index 1.
namespace moz {
    struct Input { unsigned frame; int button; bool down; };
    struct Pos { float x = 0, y = 0, rot = 0; bool set = false; };
    struct Track { std::vector<Input> in; std::vector<Pos> pos; size_t next = 0; };
    enum class Mode { Idle, Record, Play };

    struct State {
        Mode mode = Mode::Idle;
        Track t[2], last[2];
        bool layer[2] = { true, false };  // picked in the menu
        bool rec[2] = {}, play[2] = {};   // what the running session does
        bool inject = false;
        bool twoPlayer = false;           // of the level the macro belongs to
        int levelID = -1;
        std::string levelName;
        std::string name;                 // macro name typed by the user
        bool noclip = false;
        bool simple = false;              // plain bot: no player picking
        bool combineOk = false;
        bool full = false;                // a combined macro is loaded, players are locked together
        std::string status;               // result of the last combine
        float speed = 1.f;
        bool advance = false, stepOnce = false, stepHeld = false;
        float heldFor = 0, stepBank = 0;
        bool capturingKey = false;
        bool exactTicks = false;          // frame step or render: no time carried over
    };
    State& state();

    unsigned frameOf(GJBaseGameLayer* l);
    size_t reach(Track const& t);
    Track const& best(int layer);       // longest attempt, survives a restart from 0

    void notify(std::string const& text);

    // macro files (.gdr, json flavour)
    // kind: 0 player 1, 1 player 2, 2 full, 3 simple
    struct MacroInfo {
        std::filesystem::path path; std::string name; size_t inputs[2] = {};
        int kind = 3; unsigned frames = 0; std::filesystem::file_time_type time {};
    };
    std::string macroName(int kind);
    std::filesystem::path macroDir();
    std::string cleanName(std::string const& raw);
    std::string currentName();
    std::vector<MacroInfo> listMacros();
    bool saveMacro(bool l1, bool l2, bool quiet = false);
    bool loadMacro(std::filesystem::path const& path, bool l1, bool l2);
    bool renameMacro(std::filesystem::path const& path, std::string const& to);

    // session control
    bool startRecord();
    bool startPlay();
    void stopBot(bool quiet = false);
    void toggleAdvance();
    void holdStep(bool down);
    void resumeLevel();
    void refreshFrameButtons();

    int stepRate();
    void setStepRate(int v);

    void openMenu();

    namespace render {
        bool active();
        std::filesystem::path ffmpegPath();   // empty when not found
        std::filesystem::path outputDir();
        void start();
        void cancel();
        void finish();
        void tick(float realDt, geode::Function<void(float)> step);
        void downloadFFmpeg();
    }
    namespace update {
        void check(bool silent);
        std::string latest();   // newest release seen, empty until checked
        void releases();   // download counts and dates of every release
    }
}
