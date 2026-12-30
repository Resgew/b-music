#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "app/media/VideoWriter.h"

#if defined(_WIN32)

#include "app/music/Lyrics.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/music/SongBeats.h"
#include "app/player/AudioPitch.h"
#include "app/player/AudioPulse.h"
#include "app/player/MediaSession.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsBackdrop.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace LyricsExport {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::PlayUrlInfo;

        constexpr const char* DIALOG = "lyricsExport";
        constexpr int RATE = 48000;
        constexpr int CHUNK = 4096;
        constexpr int BLOCK = 1024;
        constexpr double MAX_SECONDS = 1200.0;
        constexpr double STALL_SECONDS = 30.0;
        constexpr double BUDGET_MS = 12.0;
        constexpr float ASSET_WAIT = 8.0f;
        constexpr float CLOCK_START = 40.0f;
        constexpr size_t QUEUE = 4;
        constexpr int SIZES = 3;
        constexpr int SHORT_SIDES[SIZES] = {720, 1080, 1440};
        constexpr int LONG_SIDES[SIZES] = {1280, 1920, 2560};
        constexpr int BITRATES[SIZES] = {6000000, 12000000, 20000000};
        constexpr float LANDSCAPE_H = 720.0f;
        constexpr float PORTRAIT_W = 600.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float MARGIN = 48.0f;
        constexpr float WIDTH = 400.0f;
        constexpr float ROW = 38.0f;
        constexpr int ROWS = 8;
        constexpr float HEIGHT = Dialog::HEADER + ROW * ROWS + Dialog::GAP + Dialog::FOOTER;
        constexpr size_t NAME_LIMIT = 120;
        constexpr GLenum FRAMEBUFFER_BINDING = 0x8CA6;

        struct Options {
            bool motion = false;
            bool portrait = false;
            int size = 1;
            int fps = 60;
            bool translation = true;
            bool romanization = false;
            bool ruby = true;
        };

        enum class Stage { Resolving, Audio, Assets, Render, Finishing };

        struct Job {
            MusicSearch::Song song;
            std::vector<Lyrics::Line> lines;
            Options options;
            int width = 0;
            int height = 0;
            float scale = 1.0f;
            std::filesystem::path target;
            Stage stage = Stage::Resolving;
            std::shared_ptr<MediaSession> session;
            std::thread decoder;
            std::vector<std::int16_t> pcm;
            std::atomic<bool> stop{false};
            std::atomic<bool> audioDone{false};
            std::atomic<bool> audioFailed{false};
            std::atomic<bool> tooLong{false};
            std::atomic<double> decoded{0.0};
            AudioPitch::Tracker tracker;
            AudioPulse::Meter meter;
            LyricsFeed::Offline feed;
            LyricsAppearance::Options look;
            LyricsBackdrop::Scene backdrop;
            std::vector<SongBeats::Beat> beats;
            bool netease = false;
            std::vector<float> scratch;
            std::int64_t next = 0;
            std::int64_t total = 0;
            size_t fed = 0;
            float waited = 0.0f;
            std::thread encoder;
            std::mutex lock;
            std::condition_variable wake;
            std::deque<std::vector<std::uint8_t>> queue;
            std::vector<std::vector<std::uint8_t>> spare;
            bool closed = false;
            std::atomic<bool> encodeDone{false};
            std::atomic<bool> encodeFailed{false};
            std::atomic<std::int64_t> written{0};
        };

        std::unique_ptr<Job> job;
        int serial = 0;
        unsigned revisions = 0;
        Options options;
        bool restored = false;
        ImDrawList* list = nullptr;
        ImVector<ImTextureData*> textures;
        GLuint framebuffer = 0;
        GLuint texture = 0;
        int targetW = 0;
        int targetH = 0;

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        std::string utf8(const std::filesystem::path& path) {
            std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        std::filesystem::path pathOf(const std::string& text) {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        void restore() {
            if (restored) {
                return;
            }
            restored = true;
            const nlohmann::json& data = Config::data();
            auto found = data.find("lyricExport");
            if (found == data.end() || !found->is_object()) {
                return;
            }
            auto flag = [&](const char* key, bool fallback) {
                auto item = found->find(key);
                return item != found->end() && item->is_boolean() ? item->get<bool>() : fallback;
            };
            auto number = [&](const char* key, int fallback) {
                auto item = found->find(key);
                return item != found->end() && item->is_number_integer() ? item->get<int>() : fallback;
            };
            options.motion = flag("motion", options.motion);
            options.portrait = flag("portrait", options.portrait);
            options.translation = flag("translation", options.translation);
            options.romanization = flag("romanization", options.romanization);
            options.ruby = flag("ruby", options.ruby);
            options.size = std::clamp(number("size", options.size), 0, SIZES - 1);
            options.fps = number("fps", options.fps) == 30 ? 30 : 60;
        }

        void remember() {
            Config::data()["lyricExport"] = {{"motion", options.motion},
                                             {"portrait", options.portrait},
                                             {"translation", options.translation},
                                             {"romanization", options.romanization},
                                             {"ruby", options.ruby},
                                             {"size", options.size},
                                             {"fps", options.fps}};
            Config::save();
        }

        std::filesystem::path folder() {
            const nlohmann::json& data = Config::data();
            auto found = data.find("videoExportFolder");
            if (found != data.end() && found->is_string() && !found->get<std::string>().empty()) {
                return pathOf(found->get<std::string>());
            }
            return Platform::videosFolder() / "B Music";
        }

        size_t sequence(const std::string& text, size_t at) {
            unsigned char lead = (unsigned char) text[at];
            size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 0;
            if (length == 0 || at + length > text.size()) {
                return 0;
            }
            for (size_t i = 1; i < length; i++) {
                if (((unsigned char) text[at + i] & 0xC0) != 0x80) {
                    return 0;
                }
            }
            return length;
        }

        std::string clean(const std::string& text) {
            std::string out;
            size_t at = 0;
            while (at < text.size()) {
                size_t length = sequence(text, at);
                char c = text[at];
                bool bad = length == 0 || (unsigned char) c < 0x20 || c == '\\' || c == '/' || c == ':' || c == '*' ||
                        c == '?' || c == '"' || c == '<' || c == '>' || c == '|';
                if (bad || c == ' ') {
                    if (!out.empty() && out.back() != ' ') {
                        out.push_back(' ');
                    }
                    at += std::max<size_t>(1, length);
                    continue;
                }
                out.append(text, at, length);
                at += length;
            }
            if (out.size() > NAME_LIMIT) {
                size_t cut = NAME_LIMIT;
                while (cut > 0 && ((unsigned char) out[cut] & 0xC0) == 0x80) {
                    cut--;
                }
                out.resize(cut);
            }
            while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
                out.pop_back();
            }
            size_t lead = 0;
            while (lead < out.size() && out[lead] == ' ') {
                lead++;
            }
            return out.substr(lead);
        }

        std::filesystem::path targetFor(const MusicSearch::Song& song) {
            std::string artists = song.artists;
            for (size_t at = artists.find(" / "); at != std::string::npos; at = artists.find(" / ", at)) {
                artists.replace(at, 3, ", ");
            }
            std::string name = clean(artists.empty() ? song.name : artists + " - " + song.name);
            if (name.empty()) {
                name = "歌词视频";
            }
            std::filesystem::path directory = folder();
            std::error_code error;
            std::filesystem::create_directories(directory, error);
            for (int attempt = 1; attempt < 1000; attempt++) {
                std::string file = attempt == 1 ? name + ".mp4" : name + " (" + std::to_string(attempt) + ").mp4";
                std::filesystem::path candidate = directory / pathOf(file);
                if (!std::filesystem::exists(candidate, error)) {
                    return candidate;
                }
            }
            return directory / pathOf(name + ".mp4");
        }

        void decode(Job* work) {
            std::vector<float> chunk((size_t) CHUNK * 2);
            std::vector<float> held;
            std::int64_t heard = 0;
            std::int64_t frames = 0;
            auto listen = [&](bool all) {
                size_t ready = held.size() / 2;
                size_t taken = 0;
                while (ready - taken >= (size_t) BLOCK || (all && ready > taken)) {
                    size_t count = std::min<size_t>(ready - taken, (size_t) BLOCK);
                    work->tracker.feed(held.data() + taken * 2, (int) count, RATE, (double) heard / RATE);
                    heard += (std::int64_t) count;
                    taken += count;
                }
                held.erase(held.begin(), held.begin() + (std::ptrdiff_t) (taken * 2));
            };
            auto last = std::chrono::steady_clock::now();
            bool failed = false;
            while (!work->stop) {
                int got = work->session->pull(chunk.data(), CHUNK);
                if (got > 0) {
                    held.insert(held.end(), chunk.begin(), chunk.begin() + (std::ptrdiff_t) got * 2);
                    listen(false);
                    size_t at = work->pcm.size();
                    work->pcm.resize(at + (size_t) got * 2);
                    for (int i = 0; i < got * 2; i++) {
                        float sample = std::clamp(chunk[(size_t) i], -1.0f, 1.0f);
                        work->pcm[at + (size_t) i] = (std::int16_t) std::lround(sample * 32767.0f);
                    }
                    frames += got;
                    work->decoded = (double) frames / RATE;
                    last = std::chrono::steady_clock::now();
                    if ((double) frames / RATE > MAX_SECONDS) {
                        work->tooLong = true;
                        failed = true;
                        break;
                    }
                    continue;
                }
                if (work->session->failed()) {
                    failed = true;
                    break;
                }
                if (work->session->ended()) {
                    break;
                }
                std::chrono::duration<double> idle = std::chrono::steady_clock::now() - last;
                if (idle.count() > STALL_SECONDS) {
                    failed = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            listen(true);
            if (failed) {
                work->audioFailed = true;
            }
            work->audioDone = true;
        }

        void encode(Job* work) {
            VideoWriter writer;
            VideoWriter::Format format;
            format.width = work->width;
            format.height = work->height;
            format.fps = work->options.fps;
            format.videoBitrate = BITRATES[work->options.size] * (work->options.fps == 30 ? 2 : 3) / 3;
            format.audioRate = RATE;
            bool good = writer.open(work->target, format);
            size_t frames = work->pcm.size() / 2;
            size_t sent = 0;
            std::int64_t index = 0;
            auto audio = [&](size_t upto) {
                while (good && sent < upto) {
                    size_t count = std::min<size_t>(upto - sent, (size_t) RATE);
                    good = writer.audio(work->pcm.data() + sent * 2, (int) count);
                    sent += count;
                }
            };
            while (good) {
                std::vector<std::uint8_t> image;
                {
                    std::unique_lock<std::mutex> guard(work->lock);
                    work->wake.wait(guard, [&] { return work->stop || work->closed || !work->queue.empty(); });
                    if (work->stop || work->queue.empty()) {
                        break;
                    }
                    image = std::move(work->queue.front());
                    work->queue.pop_front();
                }
                good = writer.video(image.data(), index);
                index++;
                audio(std::min(frames, (size_t) (index * RATE / work->options.fps)));
                {
                    std::lock_guard<std::mutex> guard(work->lock);
                    work->spare.push_back(std::move(image));
                }
                work->written = index;
            }
            if (good && !work->stop) {
                audio(frames);
                good = good && writer.finish();
            } else {
                writer.abort();
            }
            if (!good) {
                work->encodeFailed = true;
            }
            work->encodeDone = true;
        }

        void release(bool keepFile) {
            if (!job) {
                return;
            }
            serial++;
            job->stop = true;
            job->wake.notify_all();
            if (job->decoder.joinable()) {
                job->decoder.join();
            }
            if (job->encoder.joinable()) {
                job->encoder.join();
            }
            MediaSession::retire(std::move(job->session));
            if (!keepFile && !job->target.empty()) {
                std::error_code error;
                std::filesystem::remove(job->target, error);
            }
            job.reset();
        }

        void fail(const std::string& message) {
            release(false);
            Notices::add(Notices::Kind::Failed, message, 4000);
        }

        void listen(const std::string& url, std::int64_t size) {
            job->session = std::make_shared<MediaSession>(url, size, RATE, false, 0.0, false);
            job->stage = Stage::Audio;
            job->decoder = std::thread(decode, job.get());
        }

        void prepare(const MusicSearch::Song& song, const std::vector<Lyrics::Line>& lines) {
            job = std::make_unique<Job>();
            job->song = song;
            job->lines = lines;
            std::erase_if(job->lines, [](const Lyrics::Line& line) { return line.credit; });
            job->options = options;
            int longSide = LONG_SIDES[options.size];
            int shortSide = SHORT_SIDES[options.size];
            job->width = options.portrait ? shortSide : longSide;
            job->height = options.portrait ? longSide : shortSide;
            job->scale = options.portrait ? (float) job->width / PORTRAIT_W : (float) job->height / LANDSCAPE_H;
            job->target = targetFor(song);
            job->feed.lines = &job->lines;
            job->feed.revision = 0x80000000u | ++revisions;
            job->feed.song = song.id;
            job->feed.synced = true;
            job->feed.translation = options.translation;
            job->feed.romanization = options.romanization;
            job->feed.ruby = options.ruby;
            job->feed.swapSubLyrics = Config::data().value("lyricSwapTranslationRoman", false);
            job->feed.title = song.name;
            job->feed.pulse = &job->meter;
            job->feed.pitch = &job->tracker;
            job->look = LyricsAppearance::options();
            job->backdrop.clock = CLOCK_START;
            job->backdrop.fluid.video = true;
            job->netease = song.id > 0 && (song.file.empty() || Player::neteaseAudio());
        }

        const std::vector<SongBeats::Beat>* grid(const Job& work) {
            return work.look.pulse && work.netease ? SongBeats::grid(work.song.id) : nullptr;
        }

        void start() {
            const MusicSearch::Song* song = Player::current();
            if (job || song == nullptr || !available()) {
                return;
            }
            prepare(*song, Lyrics::lines());
            grid(*job);
            int ticket = ++serial;
            if (!song->file.empty()) {
                std::error_code error;
                if (!std::filesystem::exists(pathOf(song->file), error)) {
                    fail("找不到这首歌的本地文件");
                    return;
                }
                listen(MediaSession::local(song->file), 0);
                return;
            }
            std::int64_t id = song->id;
            MusicApi::request<std::vector<PlayUrlInfo>>(
                    [id](MusicApi::Client& client) {
                        std::int64_t ids[] = {id};
                        return client.get_songs_play_url(ids, (AudioLevel) Player::Quality::Exhigh, "flac");
                    },
                    [ticket](MusicApi::Result<std::vector<PlayUrlInfo>> result) {
                        if (!job || ticket != serial) {
                            return;
                        }
                        if (!result || result->empty() || result->front().url.empty()) {
                            fail("无法获取这首歌的音频");
                            return;
                        }
                        if (result->front().free_trial) {
                            fail("这首歌只能试听片段，无法导出");
                            return;
                        }
                        listen(result->front().url, result->front().size);
                    });
        }

        bool ensureTarget(int w, int h) {
            if (framebuffer != 0 && targetW == w && targetH == h) {
                return true;
            }
            if (texture == 0) {
                UiGL::GenTextures(1, &texture);
            }
            if (framebuffer == 0) {
                UiGL::GenFramebuffers(1, &framebuffer);
            }
            GLint bound = 0;
            UiGL::GetIntegerv(UGL_TEXTURE_BINDING_2D, &bound);
            UiGL::BindTexture(UGL_TEXTURE_2D, texture);
            UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_LINEAR);
            UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
            UiGL::TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, w, h, 0, UGL_RGBA, UGL_UNSIGNED_BYTE, nullptr);
            UiGL::BindTexture(UGL_TEXTURE_2D, (GLuint) bound);
            GLint previous = 0;
            UiGL::GetIntegerv(FRAMEBUFFER_BINDING, &previous);
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, framebuffer);
            UiGL::FramebufferTexture2D(UGL_FRAMEBUFFER, UGL_COLOR_ATTACHMENT0, UGL_TEXTURE_2D, texture, 0);
            bool complete = UiGL::CheckFramebufferStatus(UGL_FRAMEBUFFER) == UGL_FRAMEBUFFER_COMPLETE;
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, (GLuint) previous);
            targetW = complete ? w : 0;
            targetH = complete ? h : 0;
            return complete;
        }

        void dropTarget() {
            if (framebuffer != 0) {
                UiGL::DeleteFramebuffers(1, &framebuffer);
                framebuffer = 0;
            }
            if (texture != 0) {
                UiGL::DeleteTextures(1, &texture);
                texture = 0;
            }
            targetW = 0;
            targetH = 0;
        }

        float coverSize(const Job& work, float w) {
            if (work.options.portrait) {
                return 92.0f;
            }
            float leftW = std::clamp(w * 0.42f, 320.0f, 600.0f);
            return (leftW - MARGIN) * 0.8f;
        }

        int coverPixels(const Job& work) {
            float w = (float) work.width / work.scale;
            return std::max(1, (int) std::lround(coverSize(work, w) * work.scale));
        }

        void cover(const Job& work, float x, float y, float size) {
            UiRender::shadow(x, y + size * 0.03f, size, size, COVER_RADIUS, size * 0.09f, size * 0.04f,
                             UiRender::color(0, 0, 0, 90));
            uint32_t image = work.song.cover.empty() ? 0 : Covers::texture(work.song.cover, coverPixels(work));
            if (image == 0) {
                UiRender::roundRect(x, y, size, size, COVER_RADIUS, white(0.08f));
                SvgIcon::draw(SvgIcon::Shape::ListMusic, x + size * 0.5f, y + size * 0.5f, size * 0.22f, white(0.35f));
                return;
            }
            UiRender::roundTexture(image, x, y, size, size, COVER_RADIUS, 0.0f, 0u, size, size);
        }

        void credit(const Job& work, float x, float y, float room, float titleSize, float artistSize) {
            float titleH = titleSize + 8.0f;
            std::string title = UiFont::fitEnd(work.song.name, UiFont::STRONG, titleSize, room);
            UiRender::textLine(title, x, y, titleH, white(0.96f), UiFont::STRONG, titleSize);
            std::string artist = UiFont::fitEnd(work.song.artists, UiFont::MEDIUM, artistSize, room);
            UiRender::textLine(artist, x, y + titleH, artistSize + 7.0f, white(0.6f), UiFont::MEDIUM, artistSize);
        }

        void compose(Job& work, double time, bool fresh) {
            float w = (float) work.width / work.scale;
            float h = (float) work.height / work.scale;
            bool portrait = work.options.portrait;
            LyricsBackdrop::Source source;
            source.cover = work.song.cover;
            source.song = work.song.id;
            source.beats = work.beats.empty() ? nullptr : &work.beats;
            source.position = time;
            source.heard = work.meter.read();
            source.delta = work.feed.delta;
            LyricsBackdrop::draw(work.backdrop, source, work.look, w, h, 0.0f, 0);
            if (work.options.motion) {
                float side = portrait ? 28.0f : MARGIN;
                float top = portrait ? 72.0f : 36.0f;
                float foot = portrait ? 108.0f : 84.0f;
                LyricsView::drawOffline(side, top, w - side * 2.0f, h - top - foot - 12.0f, true, fresh);
                credit(work, side, h - foot + 14.0f, w - side * 2.0f, 16.0f, 13.0f);
                return;
            }
            float size = coverSize(work, w);
            if (portrait) {
                float side = 36.0f;
                float top = 72.0f;
                cover(work, side, top, size);
                float textX = side + size + 18.0f;
                credit(work, textX, top + (size - 53.0f) * 0.5f, w - textX - side, 20.0f, 15.0f);
                float viewY = top + size + 30.0f;
                LyricsView::drawOffline(20.0f, viewY, w - 40.0f, h - viewY - 72.0f, false, fresh);
                return;
            }
            float leftW = std::clamp(w * 0.42f, 320.0f, 600.0f);
            float cx = (MARGIN + leftW) * 0.5f;
            float groupH = size + 26.0f + 27.0f + 22.0f;
            float top = (h - groupH) * 0.5f;
            float left = cx - size * 0.5f;
            cover(work, left, top, size);
            credit(work, left, top + size + 26.0f, size, 19.0f, 15.0f);
            float viewX = leftW + 28.0f;
            float viewY = 40.0f;
            LyricsView::drawOffline(viewX, viewY, w - viewX - MARGIN, h - viewY - 40.0f, false, fresh);
        }

        void pulse(Job& work, double time) {
            size_t frames = work.pcm.size() / 2;
            size_t upto = std::min(frames, (size_t) std::llround(time * RATE));
            while (work.fed < upto) {
                size_t count = std::min<size_t>(upto - work.fed, (size_t) CHUNK);
                work.scratch.resize(count * 2);
                const std::int16_t* from = work.pcm.data() + work.fed * 2;
                for (size_t i = 0; i < count * 2; i++) {
                    work.scratch[i] = (float) from[i] / 32768.0f;
                }
                work.meter.feed(work.scratch.data(), (int) count, RATE);
                work.fed += count;
            }
        }

        bool paint(Job& work, std::vector<std::uint8_t>& out) {
            int w = work.width;
            int h = work.height;
            if (!ensureTarget(w, h)) {
                return false;
            }
            double time = (double) work.next / work.options.fps;
            pulse(work, time);
            work.feed.position = time;
            work.feed.delta = work.next == 0 ? 0.0f : 1.0f / (float) work.options.fps;

            ImGuiIO& io = ImGui::GetIO();
            ImVec2 savedSize = io.DisplaySize;
            ImVec2 savedFramebuffer = io.DisplayFramebufferScale;
            float savedUi = UiRender::uiScale;
            float savedAlpha = UiRender::alphaMul;
            float savedX = UiRender::offsetX;
            float savedY = UiRender::offsetY;
            float savedFactor = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            io.DisplaySize = ImVec2((float) w, (float) h);
            io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
            if (list == nullptr) {
                list = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
            }
            list->_ResetForNewFrame();
            list->Flags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedLinesUseTex |
                    ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AllowVtxOffset;
            list->PushClipRect(ImVec2(0.0f, 0.0f), ImVec2((float) w, (float) h));
            list->PushTexture(io.Fonts->TexRef);
            ShaderUtil::invalidateCapture();
            UiRender::reset();
            UiRender::uiScale = work.scale / (float) UiRender::guiScale();
            UiFont::setFlat(true);
            LyricsFeed::attach(&work.feed);
            UiRender::begin(list);
            UiFont::setShift(0.0f);
            compose(work, time, work.next == 0);
            UiRender::end();
            UiFont::setShift(0.0f);
            LyricsFeed::attach(nullptr);
            UiFont::setFlat(false);

            ImDrawData data;
            data.Valid = true;
            data.DisplayPos = ImVec2(0.0f, 0.0f);
            data.DisplaySize = ImVec2((float) w, (float) h);
            data.FramebufferScale = ImVec2(1.0f, 1.0f);
            textures.resize(0);
            for (ImTextureData* item : ImGui::GetPlatformIO().Textures) {
                textures.push_back(item);
            }
            for (ImTextureData* item : io.Fonts->TexList) {
                if (!textures.contains(item)) {
                    textures.push_back(item);
                }
            }
            data.Textures = &textures;
            data.AddDrawList(list);
            GLint previous = 0;
            GLint viewport[4] = {0, 0, 0, 0};
            UiGL::GetIntegerv(FRAMEBUFFER_BINDING, &previous);
            UiGL::GetIntegerv(UGL_VIEWPORT, viewport);
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, framebuffer);
            UiGL::Viewport(0, 0, w, h);
            UiGL::Disable(UGL_SCISSOR_TEST);
            UiGL::ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            UiGL::Clear(UGL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(&data);
            out.resize((size_t) w * (size_t) h * 4);
            UiGL::PixelStorei(UGL_PACK_ALIGNMENT, 4);
            UiGL::ReadPixels(0, 0, w, h, UGL_RGBA, UGL_UNSIGNED_BYTE, out.data());
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, (GLuint) previous);
            UiGL::Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            ShaderUtil::invalidateCapture();

            io.DisplaySize = savedSize;
            io.DisplayFramebufferScale = savedFramebuffer;
            UiRender::uiScale = savedUi;
            UiRender::alphaMul = savedAlpha;
            UiRender::offsetX = savedX;
            UiRender::offsetY = savedY;
            UiRender::scaleFactor = savedFactor;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;
            return true;
        }

        bool ready(const Job& work) {
            if (grid(work) == nullptr && SongBeats::pending(work.song.id)) {
                return false;
            }
            if (work.song.cover.empty()) {
                return true;
            }
            bool art = Covers::ambient(work.song.cover).base != 0;
            bool image = work.options.motion || Covers::ready(work.song.cover, coverPixels(work));
            return art && image;
        }

        bool render() {
            auto started = std::chrono::steady_clock::now();
            while (job->next < job->total) {
                std::vector<std::uint8_t> image;
                {
                    std::lock_guard<std::mutex> guard(job->lock);
                    if (job->queue.size() >= QUEUE) {
                        break;
                    }
                    if (!job->spare.empty()) {
                        image = std::move(job->spare.back());
                        job->spare.pop_back();
                    }
                }
                if (!paint(*job, image)) {
                    return false;
                }
                {
                    std::lock_guard<std::mutex> guard(job->lock);
                    job->queue.push_back(std::move(image));
                }
                job->wake.notify_all();
                job->next++;
                std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - started;
                if (spent.count() >= BUDGET_MS) {
                    break;
                }
            }
            return true;
        }

        float progress() {
            if (!job) {
                return 0.0f;
            }
            if (job->stage == Stage::Render || job->stage == Stage::Finishing) {
                return job->total > 0 ? std::clamp((float) job->written / (float) job->total, 0.0f, 1.0f) : 0.0f;
            }
            if (job->stage == Stage::Audio) {
                double length = job->session ? job->session->duration() : 0.0;
                if (length <= 0.0) {
                    length = (double) job->song.durationMs / 1000.0;
                }
                return length > 0.0 ? std::clamp((float) (job->decoded / length), 0.0f, 1.0f) : 0.0f;
            }
            return job->stage == Stage::Assets ? 1.0f : 0.0f;
        }

        std::string status() {
            if (!job) {
                return std::string();
            }
            int percent = (int) std::lround(progress() * 100.0f);
            switch (job->stage) {
                case Stage::Render: return "正在生成画面 " + std::to_string(percent) + "%";
                case Stage::Finishing: return "正在写入文件";
                default: return "正在读取音频 " + std::to_string(percent) + "%";
            }
        }

        int segment(const std::string& id, const std::string& label, int current,
                    const std::vector<Segments::Item>& items, float left, float right, float y) {
            UiRender::textLine(label, left, y, ROW, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float w = Segments::width(items);
            return Segments::draw(id, current, items, right - w, y + (ROW - Segments::HEIGHT) * 0.5f, false);
        }

        float choices(float left, float right, float y) {
            Options before = options;
            options.motion = segment("export#style", "歌词样式", options.motion ? 1 : 0, {{0, "滚动"}, {1, "动态"}}, left,
                                     right, y) == 1;
            y += ROW;
            options.portrait = segment("export#shape", "画面方向", options.portrait ? 1 : 0, {{0, "横屏"}, {1, "竖屏"}},
                                       left, right, y) == 1;
            y += ROW;
            options.size = std::clamp(segment("export#size", "分辨率", options.size,
                                              {{0, "720p"}, {1, "1080p"}, {2, "2K"}}, left, right, y),
                                      0, SIZES - 1);
            y += ROW;
            options.fps = segment("export#fps", "帧率", options.fps, {{30, "30"}, {60, "60"}}, left, right, y) == 30
                    ? 30
                    : 60;
            y += ROW;
            options.translation = segment("export#translation", "歌词翻译", options.translation ? 1 : 0,
                                          {{1, "显示"}, {0, "隐藏"}}, left, right, y) == 1;
            y += ROW;
            options.romanization = segment("export#romanization", "歌词罗马音", options.romanization ? 1 : 0,
                                           {{1, "显示"}, {0, "隐藏"}}, left, right, y) == 1;
            y += ROW;
            options.ruby = segment("export#ruby", "歌词振假名", options.ruby ? 1 : 0,
                                   {{1, "显示"}, {0, "隐藏"}}, left, right, y) == 1;
            y += ROW;
            UiRender::textLine("保存位置", left, y, ROW, UiTheme::textSecondary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            const std::string change = "更改";
            float changeW = Dialog::buttonWidth(change, Icon::FOLDER_OPEN);
            float buttonY = y + (ROW - Dialog::BUTTON_H) * 0.5f;
            if (Dialog::button("export#folder", change, right - changeW, buttonY, changeW, false, false, false,
                               Icon::FOLDER_OPEN)) {
                FileDialog::openFolder("选择保存位置", [](const std::vector<std::filesystem::path>& folders) {
                    if (!folders.empty()) {
                        Config::data()["videoExportFolder"] = utf8(folders.front());
                        Config::save();
                    }
                });
            }
            float room = right - changeW - 12.0f - (left + 84.0f);
            std::string where = UiFont::fitStart(utf8(folder()), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            float whereW = UiFont::width(where, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(where, right - changeW - 12.0f - whereW, y, ROW, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (before.motion != options.motion || before.portrait != options.portrait ||
                before.size != options.size || before.fps != options.fps ||
                before.translation != options.translation || before.romanization != options.romanization ||
                before.ruby != options.ruby) {
                remember();
            }
            return y + ROW;
        }

        float working(float left, float width, float y) {
            UiState::keepAnimating();
            std::string name = job->song.artists.empty() ? job->song.name : job->song.artists + " - " + job->song.name;
            UiRender::textLine(UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width), left, y, 22.0f,
                               UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float barY = y + 22.0f + Dialog::SPACE;
            UiRender::roundRect(left, barY, width, 6.0f, 3.0f, UiTheme::surfaceRaised());
            float filled = width * progress();
            if (filled > 0.5f) {
                UiRender::roundRect(left, barY, std::max(6.0f, filled), 6.0f, 3.0f, UiTheme::accent());
            }
            float textY = barY + 6.0f + 8.0f;
            UiRender::textLine(status(), left, textY, Dialog::NOTE_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            Dialog::note("关闭这个窗口后会继续导出", left, textY + Dialog::NOTE_H, width, false);
            return textY + Dialog::NOTE_H * 2.0f;
        }

        void body(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "导出歌词视频", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float right = left + width;
            if (job) {
                Dialog::fit(working(left, width, y + Dialog::HEADER));
                int pressed =
                        Dialog::footer(x, y, w, h, {{"export#stop", "取消导出"}, {"export#hide", "后台继续", true}});
                if (pressed == 1) {
                    Dialog::close();
                    return;
                }
                if (pressed == 0) {
                    release(false);
                    Notices::add(Notices::Kind::Info, "已取消导出", 2500);
                }
                return;
            }
            float bottom = choices(left, right, y + Dialog::HEADER);
            bool usable = available();
            if (!usable) {
                Dialog::note("当前歌曲没有带时间的歌词", left, bottom + 4.0f, width, false);
                bottom += 4.0f + Dialog::NOTE_H;
            }
            Dialog::fit(bottom);
            int pressed = Dialog::footer(x, y, w, h,
                                         {{"export#cancel", "取消"}, {"export#begin", "开始导出", true, !usable}});
            if (pressed == 1) {
                start();
                return;
            }
            if (pressed == 0) {
                Dialog::close();
            }
        }

        void finish() {
            std::filesystem::path target = job->target;
            release(true);
            if (Dialog::isOpen(DIALOG)) {
                Dialog::close();
            }
            Notices::offer(
                    Notices::Kind::Done, "歌词视频已导出", "打开位置", "已打开文件位置",
                    [target] { Platform::reveal(target); }, 8000);
        }
    }

    bool supported() {
        return VideoWriter::supported();
    }

    bool available() {
        const MusicSearch::Song* song = Player::current();
        return supported() && song != nullptr && Lyrics::state() == Lyrics::State::Ready && Lyrics::synced() &&
                Lyrics::song() == song->id && !Lyrics::lines().empty();
    }

    bool running() {
        return job != nullptr;
    }

    void open() {
        if (!supported()) {
            return;
        }
        restore();
        Dialog::open(DIALOG, WIDTH, HEIGHT, body);
    }

    void frame(bool light) {
        if (!job) {
            return;
        }
        UiState::keepAnimating();
        if (job->stage == Stage::Resolving) {
            return;
        }
        if (job->stage == Stage::Audio) {
            if (!job->audioDone) {
                return;
            }
            if (job->audioFailed) {
                fail(job->tooLong ? "歌曲超过 20 分钟，无法导出" : "读取音频失败");
                return;
            }
            job->decoder.join();
            MediaSession::retire(std::move(job->session));
            size_t frames = job->pcm.size() / 2;
            if (frames < (size_t) RATE) {
                fail("读取音频失败");
                return;
            }
            job->total = (std::int64_t) std::ceil((double) frames / RATE * job->options.fps);
            job->stage = Stage::Assets;
        }
        if (job->stage == Stage::Assets) {
            if (light) {
                Covers::poll();
            }
            job->waited += ImGui::GetIO().DeltaTime;
            if (!ready(*job) && job->waited < ASSET_WAIT) {
                return;
            }
            if (const std::vector<SongBeats::Beat>* beats = grid(*job)) {
                job->beats = *beats;
            }
            job->encoder = std::thread(encode, job.get());
            job->stage = Stage::Render;
        }
        if (job->stage == Stage::Render) {
            if (job->encodeFailed) {
                fail("无法写入视频文件");
                return;
            }
            if (!render()) {
                fail("无法生成画面");
                return;
            }
            if (job->next >= job->total) {
                {
                    std::lock_guard<std::mutex> guard(job->lock);
                    job->closed = true;
                }
                job->wake.notify_all();
                job->stage = Stage::Finishing;
            }
            return;
        }
        if (job->stage == Stage::Finishing && job->encodeDone) {
            if (job->encodeFailed) {
                fail("无法写入视频文件");
            } else {
                finish();
            }
        }
    }

    void shutdown() {
        release(false);
        if (list != nullptr) {
            IM_DELETE(list);
            list = nullptr;
        }
        dropTarget();
    }
}

#else

namespace LyricsExport {

    bool supported() {
        return false;
    }

    bool available() {
        return false;
    }

    bool running() {
        return false;
    }

    void open() {
    }

    void frame(bool) {
    }

    void shutdown() {
    }
}

#endif
