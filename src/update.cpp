#include "core.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

// pulls new builds from the GitHub releases the CI workflow publishes
namespace moz::update {
    namespace {
        constexpr auto LATEST = "https://api.github.com/repos/VisualC5x/MOZ-UNIT-ALPHA/releases/latest";
        async::TaskHolder<web::WebResponse> task;
        bool busy = false;

        web::WebRequest request() {
            auto r = web::WebRequest();
            r.userAgent("MOZ-Unit");
            return r;
        }

        void install(std::string url) {
            busy = true;
            notify("Downloading update...");
            auto r = request();
            task.spawn(r.get(url), [](web::WebResponse res) {
                busy = false;
                if (!res.ok()) return notify(fmt::format("Download failed ({})", res.code()));
                auto target = paths::packagePath();
                auto temp = target;
                temp += ".new";
                if (!res.into(paths::native(temp))) return notify("Could not write the update");
                std::error_code ec;
                std::filesystem::rename(temp, target, ec);
                if (ec) return notify("Could not replace the old version");
                geode::createQuickPopup("MOZ Unit", "Update installed. Restart the game now?", "Later", "Restart",
                    [](auto, bool yes) { if (yes) utils::game::restart(true); });
            });
        }
    }

    void check(bool silent) {
        if (busy) return;
        busy = true;
        auto r = request();
        task.spawn(r.get(LATEST), [silent](web::WebResponse res) {
            busy = false;
            auto fail = [silent](std::string const& why) { if (!silent) notify(why); };
            if (!res.ok()) return fail(fmt::format("Could not reach GitHub ({})", res.code()));
            auto parsed = res.json();
            if (!parsed) return fail("Bad answer from GitHub");
            auto json = parsed.unwrap();
            auto tag = json["tag_name"].asString().unwrapOr("");
            auto latest = VersionInfo::parse(tag);
            if (!latest) return fail("No release found");
            if (!(latest.unwrap() > Mod::get()->getVersion())) return fail("You have the latest version");
            std::string url;
            for (auto& asset : json["assets"]) {
                auto name = asset["name"].asString().unwrapOr("");
                if (name.ends_with("GD" GEODE_GD_VERSION_STRING ".geode"))
                    url = asset["browser_download_url"].asString().unwrapOr("");
            }
            if (url.empty()) return fail(tag + " has no build for this game version");
            geode::createQuickPopup("Update", "New version <cy>" + tag + "</c> is out.", "Later", "Download",
                [url](auto, bool yes) { if (yes) install(url); });
        });
    }
}
