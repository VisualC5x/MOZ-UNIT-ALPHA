#include "core.hpp"
#include "process.hpp"
#include "ui.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <thread>

// Offline renderer: the game is advanced by exactly 1/fps per picture, the level
// (without UI) is drawn into our own framebuffer and piped to FFmpeg. The level
// song is added afterwards in a second pass.
namespace moz::render {
    namespace {
        constexpr auto FFMPEG_URL = "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip";

        struct Job {
            Process ffmpeg;
            std::filesystem::path video, output, song;
            int width = 0, height = 0, fps = 60;
            GLuint fbo = 0, texture = 0, depth = 0;
            std::vector<unsigned char> pixels;
            unsigned frames = 0, tail = 0, dead = 0;
            float musicVolume = 1.f, songOffset = 0.f;
            std::vector<Ref<CCNode>> hidden;
        };
        std::unique_ptr<Job> job;
        async::TaskHolder<web::WebResponse> download;
        bool downloading = false;

        int saved(char const* key, int fallback) { return Mod::get()->getSavedValue<int>(key, fallback); }

        std::wstring quote(std::filesystem::path const& p) { return L"\"" + p.wstring() + L"\""; }

        bool makeTarget(Job& j) {
            GLint oldFbo = 0, oldTex = 0, oldRb = 0;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTex);
            glGetIntegerv(GL_RENDERBUFFER_BINDING, &oldRb);
            glGenTextures(1, &j.texture);
            glBindTexture(GL_TEXTURE_2D, j.texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, j.width, j.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glGenRenderbuffers(1, &j.depth);
            glBindRenderbuffer(GL_RENDERBUFFER, j.depth);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, j.width, j.height);
            glGenFramebuffers(1, &j.fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, j.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, j.texture, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, j.depth);
            bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);
            glBindRenderbuffer(GL_RENDERBUFFER, oldRb);
            ccGLBindTexture2D(oldTex);
            j.pixels.resize(static_cast<size_t>(j.width) * j.height * 4);
            return ok;
        }

        void freeTarget(Job& j) {
            if (j.fbo) glDeleteFramebuffers(1, &j.fbo);
            if (j.depth) glDeleteRenderbuffers(1, &j.depth);
            if (j.texture) glDeleteTextures(1, &j.texture);
            j.fbo = j.depth = j.texture = 0;
        }

        void hide(CCNode* node) {
            if (node && node->isVisible()) {
                node->setVisible(false);
                job->hidden.push_back(node);
            }
        }

        void hideUI(PlayLayer* pl) {
            if (!Mod::get()->getSavedValue<bool>("render-hide-ui", true)) return;
            hide(pl->m_uiLayer);
            hide(pl->m_attemptLabel);
            hide(pl->m_percentageLabel);
            hide(pl->m_progressBar);
            if (auto end = pl->getChildByType<EndLevelLayer>(0)) hide(end);
        }

        bool capture(PlayLayer* pl) {
            auto& j = *job;
            GLint oldFbo = 0, view[4];
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &oldFbo);
            glGetIntegerv(GL_VIEWPORT, view);
            glBindFramebuffer(GL_FRAMEBUFFER, j.fbo);
            glViewport(0, 0, j.width, j.height);
            glClearColor(0.f, 0.f, 0.f, 1.f);
            glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            pl->visit();
            glBindFramebuffer(GL_FRAMEBUFFER, j.fbo);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, j.width, j.height, GL_RGBA, GL_UNSIGNED_BYTE, j.pixels.data());
            glBindFramebuffer(GL_FRAMEBUFFER, oldFbo);
            glViewport(view[0], view[1], view[2], view[3]);
            return j.ffmpeg.write(j.pixels.data(), j.pixels.size());
        }

        void progress(std::string const& text) {
            auto scene = CCDirector::get()->getRunningScene();
            if (!scene) return;
            auto label = static_cast<CCLabelBMFont*>(scene->getChildByID("render-status"_spr));
            if (text.empty()) {
                if (label) label->removeFromParent();
                return;
            }
            if (!label) {
                label = ui::text("", .4f, ui::YELLOW);
                label->setID("render-status"_spr);
                label->setPosition({ CCDirector::get()->getWinSize().width / 2, 12.f });
                scene->addChild(label, 1000);
            }
            label->setString(text.c_str());
        }

        // encodes are done; add the song on a worker thread so the game stays responsive
        void mux(std::filesystem::path ffmpeg, std::filesystem::path video, std::filesystem::path song,
            std::filesystem::path output, float offset, int volume) {
            std::thread([=] {
                Process p;
                std::wstring cmd = quote(ffmpeg) + L" -y -loglevel error -i " + quote(video) + L" -ss " + std::to_wstring(offset)
                    + L" -i " + quote(song) + L" -map 0:v -map 1:a -c:v copy -af volume=" + std::to_wstring(volume / 100.f)
                    + L",apad -c:a aac -b:a 192k -shortest " + quote(output);
                auto log = output.parent_path() / "audio.log";
                bool ok = p.start(cmd, log, false) && p.finish() == 0;
                queueInMainThread([=] {
                    std::error_code ec;
                    if (ok) std::filesystem::remove(video, ec);
                    notify(ok ? std::string("Render saved with music") : std::string("Music failed, video kept without it"));
                });
            }).detach();
        }
    }

    bool active() { return job != nullptr; }

    std::filesystem::path outputDir() {
        auto dir = paths::saveDir() / "renders";
        (void) utils::file::createDirectoryAll(paths::native(dir));
        return dir;
    }

    std::filesystem::path ffmpegPath() {
        auto own = paths::saveDir() / "ffmpeg.exe";
        std::error_code ec;
        if (std::filesystem::exists(own, ec)) return own;
        return Process::findInPath(L"ffmpeg.exe");
    }

    void start() {
        if (job) return;
        if (!Process::supported()) return notify("Rendering works on PC only");
        auto pl = PlayLayer::get();
        if (!pl) return notify("Open a level first");
        if (pl->m_isPracticeMode) return notify("Leave practice mode first");
        auto ffmpeg = ffmpegPath();
        if (ffmpeg.empty()) return notify("Download FFmpeg first");
        state().advance = false;
        if (!startPlay()) return;

        auto j = std::make_unique<Job>();
        auto frame = CCEGLView::get()->getFrameSize();
        static int const heights[] = { 0, 720, 1080, 1440, 2160 };
        int choice = std::clamp(saved("render-res", 2), 0, 4);
        j->height = choice ? heights[choice] : static_cast<int>(frame.height);
        // keep the window's shape so nothing is stretched; video sizes must be even
        j->width = static_cast<int>(std::lround(j->height * frame.width / frame.height));
        j->width &= ~1;
        j->height &= ~1;
        j->fps = saved("render-fps", 60);
        auto name = fmt::format("{}_{}", currentName(), std::time(nullptr));
        bool music = Mod::get()->getSavedValue<bool>("render-music", true);
        j->output = outputDir() / (name + ".mp4");
        j->video = music ? outputDir() / (name + ".video.mp4") : j->output;

        auto level = pl->m_level;
        std::string song = level->m_songID != 0
            ? std::string(MusicDownloadManager::sharedState()->pathForSong(level->m_songID))
            : std::string(level->getAudioFileName());
        if (music) {
            std::string full = CCFileUtils::get()->fullPathForFilename(song.c_str(), false);
            std::filesystem::path path(std::u8string(full.begin(), full.end()));
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) j->song = std::filesystem::absolute(path, ec);
            else j->video = j->output;
        }
        j->songOffset = pl->m_levelSettings->m_songOffset;

        static wchar_t const* codecs[] = { L"libx264 -preset veryfast", L"h264_nvenc", L"h264_amf" };
        std::wstring cmd = quote(ffmpeg) + L" -y -loglevel error -f rawvideo -pix_fmt rgba -s "
            + std::to_wstring(j->width) + L"x" + std::to_wstring(j->height)
            + L" -r " + std::to_wstring(j->fps) + L" -i - -an -vf vflip -pix_fmt yuv420p -c:v "
            + codecs[std::clamp(saved("render-codec", 0), 0, 2)]
            + L" -b:v " + std::to_wstring(saved("render-bitrate", 25)) + L"M " + quote(j->video);
        if (!makeTarget(*j) || !j->ffmpeg.start(cmd, outputDir() / "ffmpeg.log", true)) {
            freeTarget(*j);
            stopBot(true);
            return notify("Could not start the render");
        }
        auto audio = FMODAudioEngine::sharedEngine();
        j->musicVolume = audio->getBackgroundMusicVolume();
        audio->setBackgroundMusicVolume(0.f);
        job = std::move(j);
    }

    static void close(bool keep) {
        if (!job) return;
        auto j = std::move(job);
        FMODAudioEngine::sharedEngine()->setBackgroundMusicVolume(j->musicVolume);
        for (auto& node : j->hidden) node->setVisible(true);
        freeTarget(*j);
        progress("");
        if (!keep) {
            j->ffmpeg.kill();
            std::error_code ec;
            std::filesystem::remove(j->video, ec);
            return;
        }
        if (j->ffmpeg.finish() != 0) return notify("FFmpeg failed, see renders/ffmpeg.log");
        if (j->video != j->output)
            mux(ffmpegPath(), j->video, j->song, j->output, j->songOffset, saved("render-volume", 100));
        else notify("Render saved");
    }

    void cancel() {
        if (!job) return;
        close(false);
        notify("Render cancelled");
    }

    void finish() {
        close(true);
        stopBot(true);
    }

    void tick(float, geode::Function<void(float)> step) {
        auto pl = PlayLayer::get();
        if (!pl || !job) return;
        // the game can show the UI again during a step, so hide around it and restore after
        hideUI(pl);
        step(1.f / job->fps);
        if (!job) return;
        hideUI(pl);
        bool ok = capture(pl);
        for (auto& node : job->hidden) node->setVisible(true);
        job->hidden.clear();
        if (!ok) {
            close(false);
            stopBot(true);
            return notify("FFmpeg stopped, see renders/ffmpeg.log");
        }
        job->frames++;
        if (pl->m_hasCompletedLevel) job->tail++;
        if (pl->m_player1 && pl->m_player1->m_isDead) job->dead++;
        progress(fmt::format("Rendering {:.1f}s  (Stop key cancels)", job->frames / static_cast<float>(job->fps)));
        if (job->tail >= static_cast<unsigned>(saved("render-tail", 4) * job->fps)) return finish();
        if (job->dead >= static_cast<unsigned>(job->fps / 2)) {
            notify("The macro died here, saving what we have");
            finish();
        }
    }

    void downloadFFmpeg() {
        if (!Process::supported()) return notify("Rendering works on PC only");
        if (downloading) return notify("Already downloading");
        downloading = true;
        notify("Downloading FFmpeg (large file)...");
        auto request = web::WebRequest();
        request.userAgent("MOZ-Unit");
        download.spawn(request.get(FFMPEG_URL), [](web::WebResponse response) {
            if (!response.ok()) {
                downloading = false;
                return notify(fmt::format("Download failed ({})", response.code()));
            }
            auto zip = paths::saveDir() / "ffmpeg.zip";
            if (!response.into(paths::native(zip))) {
                downloading = false;
                return notify("Could not write the download");
            }
            notify("Unpacking FFmpeg...");
            std::thread([zip] {
                bool ok = false;
                if (auto unzip = utils::file::Unzip::create(paths::native(zip))) {
                    auto file = std::move(unzip).unwrap();
                    for (auto const& entry : file.getEntries()) {
                        if (paths::toStd(entry).filename() != "ffmpeg.exe") continue;
                        ok = file.extractTo(entry, paths::native(paths::saveDir() / "ffmpeg.exe")).isOk();
                        break;
                    }
                }
                std::error_code ec;
                std::filesystem::remove(zip, ec);
                queueInMainThread([ok] {
                    downloading = false;
                    notify(ok ? std::string("FFmpeg is ready") : std::string("Could not unpack FFmpeg"));
                });
            }).detach();
        });
    }
}
