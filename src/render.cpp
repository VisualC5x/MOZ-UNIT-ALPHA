#include "core.hpp"
#include "process.hpp"
#include "ui.hpp"
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <thread>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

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
            unsigned frames = 0, tail = 0, dead = 0, waited = 0;
            float musicVolume = 1.f, songOffset = 0.f;
            double startTime = 0;   // level time when the render began
            bool moving = false;    // the level has started to run
            std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
            std::vector<Ref<CCNode>> hidden;

            // a second thread feeds FFmpeg, so the game never waits for the encoder
            std::thread writer;
            std::mutex lock;
            std::condition_variable wake;
            std::deque<std::vector<unsigned char>> queue, spare;
            size_t limit = 4;
            bool closing = false, broken = false;

            void startWriter() {
                writer = std::thread([this] {
                    std::unique_lock<std::mutex> l(lock);
                    while (true) {
                        wake.wait(l, [this] { return closing || !queue.empty(); });
                        if (queue.empty()) return;
                        auto frame = std::move(queue.front());
                        queue.pop_front();
                        l.unlock();
                        bool ok = ffmpeg.write(frame.data(), frame.size());
                        l.lock();
                        spare.push_back(std::move(frame));
                        if (!ok) { broken = true; queue.clear(); }
                        wake.notify_all();
                        if (!ok) return;
                    }
                });
            }
            // hands the current picture over and takes back an empty buffer
            bool push() {
                std::unique_lock<std::mutex> l(lock);
                wake.wait(l, [this] { return broken || queue.size() < limit; });
                if (broken) return false;
                size_t size = pixels.size();
                queue.push_back(std::move(pixels));
                if (spare.empty()) pixels = std::vector<unsigned char>(size);
                else { pixels = std::move(spare.front()); spare.pop_front(); }
                wake.notify_all();
                return true;
            }
            void stopWriter(bool drop) {
                {
                    std::lock_guard<std::mutex> l(lock);
                    closing = true;
                    if (drop) queue.clear();
                }
                // unblocks a write that is waiting on the pipe
                if (drop) ffmpeg.abort();
                wake.notify_all();
                if (writer.joinable()) writer.join();
            }
            ~Job() { stopWriter(true); }
        };
        std::unique_ptr<Job> job;
        async::TaskHolder<web::WebResponse> download;
        bool downloading = false;
        int pending = 0;   // 1 save and stop, 2 cancel: handled between two pictures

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
            return j.push();
        }

        std::string keyName(char const* key) {
            auto setting = std::static_pointer_cast<KeybindSettingV3>(Mod::get()->getSetting(key));
            auto const& value = setting->getValue();
            return value.empty() ? std::string("no key") : value.front().toString();
        }

        void showCursor(bool show) {
#ifdef GEODE_IS_WINDOWS
            // the player may have chosen to always see the cursor
            if (!show && GameManager::sharedState()->getGameVariable("0024")) return;
            CCEGLView::get()->showCursor(show);
#endif
        }

        CCMenuItem* barButton(std::string const& caption, ccColor3B color, ccColor3B ink, bool keep) {
            auto face = CCNode::create();
            face->setContentSize({ 150.f, 26.f });
            auto back = ui::pill(150.f, 26.f, color);
            back->setPosition({ 75.f, 13.f });
            face->addChild(back);
            auto name = ui::text(caption, .36f, ink);
            name->setPosition({ 75.f, 13.f });
            name->limitLabelWidth(140.f, .36f, .1f);
            face->addChild(name);
            return ui::item(face, [keep] { request(keep); });
        }

        // status line with two buttons. It sits on the scene, so it is never in the video.
        void progress(std::string const& text) {
            auto scene = CCDirector::get()->getRunningScene();
            if (!scene) return;
            auto bar = scene->getChildByID("render-status"_spr);
            if (text.empty()) {
                if (bar) bar->removeFromParent();
                return;
            }
            if (!bar) {
                float const mid = CCDirector::get()->getWinSize().width / 2;
                bar = CCNode::create();
                bar->setID("render-status"_spr);
                auto label = ui::text("", .4f, ui::YELLOW);
                label->setID("label"_spr);
                label->setPosition({ mid, 12.f });
                bar->addChild(label);
                auto menu = CCMenu::create();
                menu->setPosition({ 0.f, 0.f });
                // above the game's own touch layers
                menu->setTouchPriority(-600);
                auto save = barButton(fmt::format("SAVE & STOP  [{}]", keyName("stop")), ui::YELLOW, ui::INK, true);
                save->setPosition({ mid - 80.f, 38.f });
                menu->addChild(save);
                auto drop = barButton(fmt::format("CANCEL  [{}]", keyName("render-cancel")), ui::DARK, ccWHITE, false);
                drop->setPosition({ mid + 80.f, 38.f });
                menu->addChild(drop);
                bar->addChild(menu);
                scene->addChild(bar, 1000);
                showCursor(true);
            }
            if (auto label = static_cast<CCLabelBMFont*>(bar->getChildByID("label"_spr)))
                label->setString(text.c_str());
        }

        // encodes are done; add the song on a worker thread so the game stays responsive
        void mux(std::filesystem::path ffmpeg, std::filesystem::path video, std::filesystem::path song,
            std::filesystem::path output, float offset, int volume) {
            std::thread([=] {
                Process p;
                std::wstring cmd = quote(ffmpeg) + L" -y -loglevel error -i " + quote(video)
                    // trimmed after decoding: seeking inside an mp3 (-ss) is only approximate
                    + L" -i " + quote(song) + L" -map 0:v -map 1:a -c:v copy -af atrim=start=" + std::to_wstring(std::max(0.f, offset))
                    + L",asetpts=PTS-STARTPTS,volume=" + std::to_wstring(volume / 100.f)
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
        j->startTime = pl->m_gameState.m_levelTime;

        // 0 auto, 1 NVENC, 2 AMF, 3 x264, 4 Intel QSV
        static wchar_t const* codecs[] = { nullptr, L"h264_nvenc -preset p1", L"h264_amf -quality speed",
            L"libx264 -preset ultrafast", L"h264_qsv -preset veryfast" };
        // Test with the real size, FPS and bitrate: GPU encoders accept a 4K picture
        // and still refuse 4K at 240 FPS.
        int bitrate = saved("render-bitrate", 25);
        auto works = [&](int c) {
            Process test;
            auto check = quote(ffmpeg) + L" -y -loglevel error -f lavfi -i color=s=" + std::to_wstring(j->width) + L"x"
                + std::to_wstring(j->height) + L":r=" + std::to_wstring(j->fps) + L":d=0.1 -pix_fmt yuv420p -c:v " + codecs[c]
                + L" -b:v " + std::to_wstring(bitrate) + L"M -f null -";
            return test.start(check, outputDir() / "encoder-test.log", false) && test.finish() == 0;
        };
        int wanted = std::clamp(saved("render-codec", 0), 0, 4);
        auto pick = [&]() -> int {
            if (wanted == 0) { for (int c : { 1, 2, 4 }) if (works(c)) return c; }
            else if (works(wanted)) return wanted;
            return works(3) ? 3 : 0;
        };
        int codec = pick();
        // nothing can do it: go down in FPS, then in size
        while (!codec && (j->fps > 60 || j->height > 1080)) {
            if (j->fps > 60) j->fps /= 2;
            else {
                int height = j->height > 1440 ? 1440 : 1080;
                j->width = static_cast<int>(std::lround(height * frame.width / frame.height)) & ~1;
                j->height = height;
            }
            codec = pick();
        }
        if (!codec) {
            stopBot(true);
            return notify("No encoder works, see renders/encoder-test.log");
        }
        if (wanted && codec != wanted) notify("This encoder cannot do these settings, using another one");
        if (j->fps != saved("render-fps", 60) || (choice && j->height != heights[choice]))
            notify(fmt::format("Settings too high for this PC, rendering {}p {} FPS", j->height, j->fps));
        std::error_code cleanup;
        std::filesystem::remove(outputDir() / "encoder.log", cleanup);
        std::wstring cmd = quote(ffmpeg) + L" -y -loglevel error -f rawvideo -pix_fmt rgba -s "
            + std::to_wstring(j->width) + L"x" + std::to_wstring(j->height)
            + L" -r " + std::to_wstring(j->fps) + L" -i - -an -vf vflip -pix_fmt yuv420p -c:v "
            + codecs[codec]
            + L" -b:v " + std::to_wstring(bitrate) + L"M " + quote(j->video);
        if (!makeTarget(*j) || !j->ffmpeg.start(cmd, outputDir() / "ffmpeg.log", true)) {
            freeTarget(*j);
            stopBot(true);
            return notify("Could not start the render");
        }
        auto audio = FMODAudioEngine::sharedEngine();
        j->musicVolume = audio->getBackgroundMusicVolume();
        audio->setBackgroundMusicVolume(0.f);
        j->limit = std::clamp<size_t>((192u << 20) / j->pixels.size(), 2, 16);
        j->startWriter();
        pending = 0;
        job = std::move(j);
    }

    static void close(bool keep) {
        if (!job) return;
        auto j = std::move(job);
        FMODAudioEngine::sharedEngine()->setBackgroundMusicVolume(j->musicVolume);
        for (auto& node : j->hidden) node->setVisible(true);
        freeTarget(*j);
        progress("");
        auto pl = PlayLayer::get();
        if (pl && !pl->m_isPaused) showCursor(false);
        j->stopWriter(!keep);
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

    static void apply() {
        int what = std::exchange(pending, 0);
        if (!job || !what) return;
        // nothing filmed yet, so there is nothing to save
        if (what == 2 || !job->frames) {
            cancel();
            stopBot(true);
        } else finish();
    }

    void request(bool keep) {
        if (!job) return;
        pending = keep ? 1 : 2;
        auto pl = PlayLayer::get();
        // no pictures are made while paused, so act right away
        if (pl && pl->m_isPaused) queueInMainThread([] { apply(); });
    }

    // one video picture; false when the render is over
    static bool renderFrame(PlayLayer* pl, geode::Function<void(float)>& step) {
        // the game can show the UI again during a step, so hide around it and restore after
        hideUI(pl);
        // the tiny extra keeps every picture on the same number of physics steps
        step(1.f / job->fps + 0.000001f);
        if (!job) return false;
        // pictures before the level moves would push the video behind the song
        if (!job->moving) {
            double now = pl->m_gameState.m_levelTime;
            if (now <= job->startTime && ++job->waited < static_cast<unsigned>(job->fps * 3)) {
                for (auto& node : job->hidden) node->setVisible(true);
                job->hidden.clear();
                return true;
            }
            job->moving = true;
            // the first picture shows the level one video frame after song time 0
            job->songOffset += static_cast<float>(std::max(0.0, now - job->startTime - 1.0 / job->fps));
        }
        hideUI(pl);
        bool ok = capture(pl);
        for (auto& node : job->hidden) node->setVisible(true);
        job->hidden.clear();
        if (!ok) {
            close(false);
            stopBot(true);
            notify("FFmpeg stopped, see renders/ffmpeg.log");
            return false;
        }
        job->frames++;
        if (pl->m_hasCompletedLevel) job->tail++;
        if (pl->m_player1 && pl->m_player1->m_isDead) job->dead++;
        if (job->tail >= static_cast<unsigned>(saved("render-tail", 4) * job->fps)) { finish(); return false; }
        if (job->dead >= static_cast<unsigned>(job->fps / 2)) {
            notify("The macro died here, saving what we have");
            finish();
            return false;
        }
        return true;
    }

    void tick(float, geode::Function<void(float)> step) {
        // as many pictures as fit in one screen refresh slice, not just one
        auto start = std::chrono::steady_clock::now();
        do {
            if (pending) return apply();
            auto pl = PlayLayer::get();
            if (!pl || !job || pl->m_isPaused || !renderFrame(pl, step)) return;
        } while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(50));
        if (!job) return;
        float video = job->frames / static_cast<float>(job->fps);
        float spent = std::chrono::duration<float>(std::chrono::steady_clock::now() - job->began).count();
        progress(fmt::format("Rendering {:.1f}s  {:.2f}x speed", video, video / std::max(spent, .001f)));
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
