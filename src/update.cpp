#include "core.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/ui/MDPopup.hpp>
#include <Geode/ui/GeodeUI.hpp>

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

    void releases() {
        static async::TaskHolder<web::WebResponse> list;
        notify("Loading releases...");
        auto r = request();
        list.spawn(r.get("https://api.github.com/repos/VisualC5x/MOZ-UNIT-ALPHA/releases?per_page=100"), [](web::WebResponse res) {
            if (!res.ok()) return notify(fmt::format("Could not reach GitHub ({})", res.code()));
            auto parsed = res.json();
            if (!parsed) return notify("Bad answer from GitHub");
            auto json = parsed.unwrap();
            std::string body, first, latest;
            int total = 0, count = 0;
            // GitHub lists the newest release first
            for (auto& rel : json) {
                auto tag = rel["tag_name"].asString().unwrapOr("?");
                auto date = rel["published_at"].asString().unwrapOr("").substr(0, 10);
                if (latest.empty()) latest = fmt::format("{}  ({})", tag, date);
                first = fmt::format("{}  ({})", tag, date);
                count++;
                int sum = 0;
                std::string files;
                for (auto& asset : rel["assets"]) {
                    int n = static_cast<int>(asset["download_count"].asInt().unwrapOr(0));
                    sum += n;
                    files += fmt::format("- [{}]({})  -  {} downloads\n", asset["name"].asString().unwrapOr("file"),
                        asset["browser_download_url"].asString().unwrapOr(""), n);
                }
                total += sum;
                body += fmt::format("## {}\n{}  -  <cy>{}</c> downloads\n\n{}\n", tag, date, sum, files);
            }
            if (!count) return notify("No releases yet");
            auto head = fmt::format("**Total downloads:** <cg>{}</c>\n\n**Latest update:** {}\n\n**First release:** {}\n\n"
                "**Releases:** {}\n\n---\n\n", total, latest, first, count);
            MDPopup::create("Releases", head + body, "OK")->show();
        });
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

// Geode only knows stats of mods in its index, so fill our own popup from GitHub
namespace {
    struct Stats { std::string downloads, released, updated; };
    std::optional<Stats> cached;
    geode::Ref<FLAlertLayer> waiting;
    geode::async::TaskHolder<geode::utils::web::WebResponse> statsTask;

    void fillStats() {
        if (!waiting || !waiting->getParent() || !cached) return;
        auto stats = waiting->getChildByIDRecursive("mod-stats-container");
        if (!stats) return;
        std::pair<char const*, std::string> const rows[] = {
            { "downloads", cached->downloads }, { "release-date", cached->released }, { "update-date", cached->updated }
        };
        for (auto const& [id, value] : rows) {
            auto row = stats->getChildByID(id);
            auto labels = row ? row->getChildByID("labels") : nullptr;
            if (!labels) continue;
            if (auto label = static_cast<CCLabelBMFont*>(labels->getChildByID("value-label"))) {
                label->setString(value.c_str());
                label->setVisible(true);
            }
            if (auto spinner = labels->getChildByID("loading-spinner")) spinner->setVisible(false);
            labels->updateLayout();
        }
    }
}

$execute {
    geode::ModPopupUIEvent().listen([](FLAlertLayer* popup, std::string_view id, std::optional<Mod*>) {
        if (id != Mod::get()->getID()) return;
        waiting = popup;
        if (cached) return fillStats();
        if (statsTask.isPending()) return;
        auto r = geode::utils::web::WebRequest();
        r.userAgent("MOZ-Unit");
        statsTask.spawn(r.get("https://api.github.com/repos/VisualC5x/MOZ-UNIT-ALPHA/releases?per_page=100"),
            [](geode::utils::web::WebResponse res) {
                if (!res.ok()) return;
                auto parsed = res.json();
                if (!parsed) return;
                auto json = parsed.unwrap();
                Stats out;
                long long total = 0;
                for (auto& rel : json) {
                    auto date = rel["published_at"].asString().unwrapOr("").substr(0, 10);
                    if (date.empty()) continue;
                    if (out.updated.empty() || date > out.updated) out.updated = date;
                    if (out.released.empty() || date < out.released) out.released = date;
                    for (auto& asset : rel["assets"]) total += asset["download_count"].asInt().unwrapOr(0);
                }
                if (out.updated.empty()) return;
                out.downloads = fmt::to_string(total);
                cached = out;
                fillStats();
            });
    }).leak();
}
