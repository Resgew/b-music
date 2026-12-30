#include "app/music/Podcasts.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace Podcasts {

    namespace {
        constexpr int PAGE = 30;
        constexpr int HOT_LIMIT = 30;
        constexpr const char* HOT_TITLE = "热门播客";

        Discover discoverState;
        std::vector<Radio> hotRadios;
        Listing subscribedState;
        Voices voiceState;
        constexpr int VOICES = 6;
        std::unordered_map<std::int64_t, Listing> categories;
        std::unordered_map<std::int64_t, Detail> details;
        int generation = 0;

        Radio radioFrom(const b_music_base_ncm::DjRadioInfo& info) {
            Radio radio;
            radio.id = info.id;
            radio.name = info.name;
            radio.cover = info.pic_url;
            radio.host = info.dj.nickname;
            radio.hostId = info.dj.user_id > 0 ? info.dj.user_id : 0;
            radio.category = info.category;
            radio.description = info.desc;
            radio.hint = info.rcmd_text;
            radio.programs = info.program_count;
            radio.subscribers = info.sub_count;
            radio.plays = info.play_count;
            radio.subscribed = info.subed;
            return radio;
        }

        Program programFrom(const b_music_base_ncm::DjProgramInfo& info, const Radio& radio) {
            Program program;
            program.id = info.id;
            program.name = info.name;
            program.cover = info.cover_url.empty() ? radio.cover : info.cover_url;
            program.description = info.description;
            program.created = info.create_time;
            program.durationMs = info.duration_ms;
            program.listeners = info.listener_count;
            program.serial = info.serial_num;
            program.radio = radio.name.empty() ? info.radio.name : radio.name;
            program.radioId = radio.id > 0 ? radio.id : info.radio.id;
            MusicSearch::Song song;
            if (info.main_song.song_id > 0) {
                song = MusicSearch::songFrom(info.main_song);
            }
            if (song.id <= 0) {
                song.id = info.main_song_id;
            }
            std::string owner = radio.name.empty() ? info.radio.name : radio.name;
            song.name = info.name.empty() ? song.name : info.name;
            song.artists = owner;
            song.artistNames = owner.empty() ? std::vector<std::string>() : std::vector<std::string>{owner};
            song.artistIds = owner.empty() ? std::vector<std::int64_t>() : std::vector<std::int64_t>{0};
            song.album = owner;
            song.albumId = 0;
            song.mvId = 0;
            song.translation.clear();
            song.cover = program.cover;
            if (info.duration_ms > 0) {
                song.durationMs = info.duration_ms;
            }
            song.copyright = MusicSearch::Copyright::Exempt;
            song.copyrightSession = 0;
            song.sourceId = program.radioId;
            song.sourceType = "djradio";
            program.song = std::move(song);
            return program;
        }

        void mergeHot() {
            auto found = std::find_if(discoverState.sections.begin(), discoverState.sections.end(),
                                      [](const Section& section) { return section.title == HOT_TITLE; });
            if (found != discoverState.sections.end() || hotRadios.empty() || !discoverState.loaded) {
                return;
            }
            discoverState.sections.push_back({HOT_TITLE, hotRadios});
        }

        void loadDiscover() {
            if (discoverState.loading || !MusicApi::ready()) {
                return;
            }
            discoverState.loading = true;
            discoverState.problem.clear();
            int serial = generation;
            MusicApi::request<std::vector<b_music_base_ncm::PodcastBlock>>(
                    [](MusicApi::Client& client) { return client.get_podcast_home(); },
                    [serial](MusicApi::Result<std::vector<b_music_base_ncm::PodcastBlock>> result) {
                        if (serial != generation) {
                            return;
                        }
                        discoverState.loading = false;
                        if (!result) {
                            discoverState.problem = MusicApi::describe(result.error());
                            return;
                        }
                        discoverState.sections.clear();
                        for (const b_music_base_ncm::PodcastBlock& block : *result) {
                            Section section;
                            section.title = block.title;
                            for (const b_music_base_ncm::DjRadioInfo& info : block.radios) {
                                section.radios.push_back(radioFrom(info));
                            }
                            if (!section.radios.empty()) {
                                discoverState.sections.push_back(std::move(section));
                            }
                        }
                        discoverState.loaded = true;
                        mergeHot();
                    });
            MusicApi::request<std::vector<b_music_base_ncm::DjRadioInfo>>(
                    [](MusicApi::Client& client) { return client.get_hot_dj_radios(HOT_LIMIT, 0); },
                    [serial](MusicApi::Result<std::vector<b_music_base_ncm::DjRadioInfo>> result) {
                        if (serial != generation || !result) {
                            return;
                        }
                        hotRadios.clear();
                        for (const b_music_base_ncm::DjRadioInfo& info : *result) {
                            hotRadios.push_back(radioFrom(info));
                        }
                        mergeHot();
                    });
            if (discoverState.categories.empty()) {
                MusicApi::request<std::vector<b_music_base_ncm::DjCategory>>(
                        [](MusicApi::Client& client) { return client.get_dj_categories(); },
                        [serial](MusicApi::Result<std::vector<b_music_base_ncm::DjCategory>> result) {
                            if (serial != generation || !result) {
                                return;
                            }
                            discoverState.categories.clear();
                            for (const b_music_base_ncm::DjCategory& category : *result) {
                                discoverState.categories.push_back({category.id, category.name});
                            }
                        });
            }
        }

        void absorb(Listing& state, const b_music_base_ncm::DjRadioListResult& page, int offset) {
            for (const b_music_base_ncm::DjRadioInfo& info : page.radios) {
                bool seen = std::any_of(state.radios.begin(), state.radios.end(),
                                        [&info](const Radio& radio) { return radio.id == info.id; });
                if (!seen) {
                    state.radios.push_back(radioFrom(info));
                }
            }
            state.offset = offset + (int) page.radios.size();
            state.more = page.more && !page.radios.empty();
        }

        Detail* find(std::int64_t id) {
            auto found = details.find(id);
            return found == details.end() ? nullptr : &found->second;
        }

        void loadPrograms(std::int64_t id) {
            Detail* entry = find(id);
            if (entry == nullptr || entry->listing || !entry->more || !MusicApi::ready()) {
                return;
            }
            entry->listing = true;
            entry->listProblem.clear();
            int offset = entry->offset;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::DjProgramListResult>(
                    [id, offset](MusicApi::Client& client) { return client.get_dj_programs(id, PAGE, offset, false); },
                    [id, offset, serial](MusicApi::Result<b_music_base_ncm::DjProgramListResult> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr || entry->offset != offset) {
                            return;
                        }
                        entry->listing = false;
                        if (!result || result->code != 200) {
                            entry->listProblem = !result ? MusicApi::describe(result.error())
                                                         : std::string("节目加载失败，请稍后重试");
                            return;
                        }
                        for (const b_music_base_ncm::DjProgramInfo& info : result->programs) {
                            entry->programs.push_back(programFrom(info, entry->radio));
                        }
                        entry->total = std::max(result->count, (int) entry->programs.size());
                        entry->offset = offset + (int) result->programs.size();
                        entry->more = result->more && !result->programs.empty();
                    });
        }

        void load(std::int64_t id) {
            Detail* entry = find(id);
            if (entry == nullptr || entry->loading || !MusicApi::ready()) {
                return;
            }
            entry->loading = true;
            entry->problem.clear();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::DjRadioInfo>(
                    [id](MusicApi::Client& client) { return client.get_dj_radio_detail(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::DjRadioInfo> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr) {
                            return;
                        }
                        entry->loading = false;
                        if (!result || result->id == 0) {
                            entry->problem = !result ? MusicApi::describe(result.error())
                                                     : std::string("播客加载失败，请稍后重试");
                            return;
                        }
                        entry->radio = radioFrom(*result);
                        entry->total = std::max(entry->total, entry->radio.programs);
                        entry->loaded = true;
                        for (Program& program : entry->programs) {
                            program.song.artists = entry->radio.name;
                            program.song.album = entry->radio.name;
                            program.song.artistNames = {entry->radio.name};
                            program.song.artistIds = {0};
                        }
                        loadPrograms(id);
                    });
        }

        void loadSubscribed() {
            if (subscribedState.loading || !subscribedState.more || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            subscribedState.loading = true;
            subscribedState.problem.clear();
            int offset = subscribedState.offset;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::DjRadioListResult>(
                    [offset](MusicApi::Client& client) { return client.get_subscribed_dj_radios(PAGE, offset); },
                    [offset, serial](MusicApi::Result<b_music_base_ncm::DjRadioListResult> result) {
                        if (serial != generation || subscribedState.offset != offset) {
                            return;
                        }
                        subscribedState.loading = false;
                        if (!result || result->code != 200) {
                            subscribedState.problem = !result ? MusicApi::describe(result.error())
                                                              : std::string("订阅加载失败，请稍后重试");
                            return;
                        }
                        absorb(subscribedState, *result, offset);
                    });
        }

        void loadCategory(std::int64_t id) {
            Listing& state = categories[id];
            if (state.loading || !state.more || !MusicApi::ready()) {
                return;
            }
            state.loading = true;
            state.problem.clear();
            int offset = state.offset;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::DjRadioListResult>(
                    [id, offset](MusicApi::Client& client) { return client.get_dj_category_radios(id, PAGE, offset); },
                    [id, offset, serial](MusicApi::Result<b_music_base_ncm::DjRadioListResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        Listing& state = categories[id];
                        if (state.offset != offset) {
                            return;
                        }
                        state.loading = false;
                        if (!result || result->code != 200) {
                            state.problem = !result ? MusicApi::describe(result.error())
                                                    : std::string("播客加载失败，请稍后重试");
                            return;
                        }
                        absorb(state, *result, offset);
                    });
        }

        void mark(std::int64_t id, bool on) {
            Detail* entry = find(id);
            if (entry != nullptr && entry->radio.subscribed != on) {
                entry->radio.subscribed = on;
                entry->radio.subscribers = std::max<std::int64_t>(0, entry->radio.subscribers + (on ? 1 : -1));
            }
        }
    }

    const Discover& discover() {
        if (!discoverState.loaded && !discoverState.loading && discoverState.problem.empty()) {
            loadDiscover();
        }
        return discoverState;
    }

    const Voices& voices() {
        if (!voiceState.loaded && !voiceState.loading && voiceState.problem.empty() && MusicApi::ready()) {
            voiceState.loading = true;
            MusicApi::request<std::vector<b_music_base_ncm::DjProgramInfo>>(
                    [](MusicApi::Client& client) { return client.get_recommended_voices(VOICES); },
                    [](MusicApi::Result<std::vector<b_music_base_ncm::DjProgramInfo>> result) {
                        voiceState.loading = false;
                        if (!result) {
                            voiceState.problem = MusicApi::describe(result.error());
                            return;
                        }
                        voiceState.items.clear();
                        for (const b_music_base_ncm::DjProgramInfo& info : *result) {
                            voiceState.items.push_back(programFrom(info, radioFrom(info.radio)));
                        }
                        voiceState.loaded = true;
                    });
        }
        return voiceState;
    }

    void playVoice(size_t index) {
        if (index >= voiceState.items.size()) {
            return;
        }
        if (voiceState.items[index].song.id <= 0) {
            playProgram(voiceState.items[index].id);
            return;
        }
        std::vector<MusicSearch::Song> songs;
        size_t start = 0;
        for (size_t i = 0; i < voiceState.items.size(); i++) {
            if (voiceState.items[i].song.id <= 0) {
                continue;
            }
            if (i == index) {
                start = songs.size();
            }
            songs.push_back(voiceState.items[i].song);
        }
        Player::play(songs, start);
    }

    void refreshDiscover() {
        discoverState.problem.clear();
        loadDiscover();
    }

    const Listing& category(std::int64_t id) {
        Listing& state = categories[id];
        if (state.radios.empty() && state.more && !state.loading && state.problem.empty()) {
            loadCategory(id);
        }
        return state;
    }

    void moreCategory(std::int64_t id) {
        loadCategory(id);
    }

    const Listing& subscribed() {
        if (subscribedState.radios.empty() && subscribedState.more && !subscribedState.loading &&
            subscribedState.problem.empty()) {
            loadSubscribed();
        }
        return subscribedState;
    }

    void moreSubscribed() {
        loadSubscribed();
    }

    void refreshSubscribed() {
        if (subscribedState.loading) {
            return;
        }
        subscribedState = Listing();
        loadSubscribed();
    }

    const Detail& get(std::int64_t id) {
        static const Detail empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = details.try_emplace(id);
        if (inserted) {
            found->second.radio.id = id;
        }
        if (!found->second.loaded && !found->second.loading && found->second.problem.empty()) {
            load(id);
        }
        return found->second;
    }

    void open(std::int64_t id) {
        if (id <= 0) {
            return;
        }
        Detail* entry = find(id);
        if (entry == nullptr || entry->loading || entry->listing) {
            get(id);
            return;
        }
        *entry = Detail();
        entry->radio.id = id;
        load(id);
    }

    void morePrograms(std::int64_t id) {
        loadPrograms(id);
    }

    void subscribe(std::int64_t id, bool on) {
        if (find(id) == nullptr) {
            return;
        }
        mark(id, on);
        int serial = generation;
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.subscribe_dj_radio(id, on); },
                                [id, on, serial](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        Notices::add(Notices::Kind::Done, on ? "已订阅播客" : "已取消订阅", 2000);
                                        if (serial == generation) {
                                            subscribedState = Listing();
                                        }
                                        return;
                                    }
                                    if (serial == generation) {
                                        mark(id, !on);
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    void play(std::int64_t id, size_t index) {
        Detail* entry = find(id);
        if (entry == nullptr || index >= entry->programs.size()) {
            return;
        }
        std::vector<MusicSearch::Song> songs;
        size_t start = 0;
        for (size_t i = 0; i < entry->programs.size(); i++) {
            if (entry->programs[i].song.id <= 0) {
                continue;
            }
            if (i == index) {
                start = songs.size();
            }
            songs.push_back(entry->programs[i].song);
        }
        if (!songs.empty()) {
            Player::play(songs, start);
        }
    }

    void playProgram(std::int64_t program) {
        if (program <= 0 || !MusicApi::ready()) {
            return;
        }
        MusicApi::request<b_music_base_ncm::DjProgramInfo>(
                [program](MusicApi::Client& client) { return client.get_dj_program_detail(program); },
                [](MusicApi::Result<b_music_base_ncm::DjProgramInfo> result) {
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, "节目暂时无法播放", 3000);
                        return;
                    }
                    Program item = programFrom(*result, radioFrom(result->radio));
                    if (item.song.id <= 0) {
                        Notices::add(Notices::Kind::Failed, "节目暂时无法播放", 3000);
                        return;
                    }
                    Player::playNow(item.song);
                });
    }

    void clear() {
        ++generation;
        subscribedState = Listing();
        details.clear();
    }
}
