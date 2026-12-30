#include "app/player/SoundEffects.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/player/AudioOutput.h"
#include "app/player/EmotionPresets.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"

#include <core/audio/effects.hpp>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

namespace SoundEffects {

    namespace {
        using Clock = std::chrono::steady_clock;
        using Preset = b_music_base_ncm::audio::EffectPreset;
        using Permit = b_music_base_ncm::SoundEffectPermit;
        using Material = b_music_base_ncm::MasterSoundMaterial;
        constexpr std::int64_t SMART = 200;
        constexpr const char* DEFAULT_STYLE = "通透";
        constexpr std::pair<Preference, const char*> PREFERENCE_KEYS[] = {{Preference::Bass, "bass"},
                                                                         {Preference::Treble, "treble"},
                                                                         {Preference::Vocal, "vocal"},
                                                                         {Preference::Vibe, "vibe"},
                                                                         {Preference::Live, "live"}};
        constexpr const char* EMOTION_NAMES[] = {"默认", "狂欢", "热血", "活力", "欢快", "甜蜜", "自信", "浪漫",
                                                 "放松", "治愈", "平静", "思念", "孤独", "悲伤", "苦情", "抑郁"};
        constexpr int SVIP = 15;
        constexpr std::chrono::seconds RETRY{60};
        constexpr std::chrono::hours RECHECK{6};

        struct Loaded {
            Permit permit;
            Item item;
            std::vector<std::uint8_t> data;
            std::shared_ptr<const Preset> preset;
            Material material;
            std::shared_ptr<const std::string> emotions;
        };

        struct Analysis {
            Tuning tuning;
            std::string parameters;
        };

        List effects;
        bool on = false;
        std::int64_t chosen = 0;
        std::string chosenName;
        std::int64_t applied = 0;
        std::int64_t pending = 0;
        std::uint64_t serial = 0;
        std::uint64_t knownSession = 0;
        std::int64_t knownUser = 0;
        Clock::time_point retryAt;
        Clock::time_point checkAt;
        std::vector<std::uint8_t> smartData;
        std::int64_t followedSong = -1;
        Material material;
        std::shared_ptr<const std::string> emotions;
        Analysis analysis;
        bool analyzed = false;
        bool spatial = false;
        std::vector<Preference> wishes;

        void save() {
            auto keys = nlohmann::json::array();
            for (const auto& [value, key] : PREFERENCE_KEYS) {
                if (std::find(wishes.begin(), wishes.end(), value) != wishes.end()) {
                    keys.push_back(key);
                }
            }
            Config::data()["soundEffect"] = {
                    {"enabled", on}, {"id", chosen}, {"name", chosenName}, {"preferences", keys}};
            Config::save();
        }

        void silence() {
            applied = 0;
            smartData.clear();
            followedSong = -1;
            analysis = {};
            analyzed = false;
            AudioOutput::setEffect(nullptr);
        }

        std::string refusal(int vipType) {
            if (vipType == SVIP) {
                return "开通 SVIP 后可以使用这个音效";
            }
            return vipType > 0 ? "开通 VIP 后可以使用这个音效" : "这个音效现在不能使用";
        }

        void revoke() {
            on = false;
            silence();
            save();
            std::string name = chosenName.empty() ? std::string("这个音效") : "「" + chosenName + "」";
            Notices::add(Notices::Kind::Failed, "当前账号不能使用" + name + "，音效已关闭", 5000);
        }

        MusicApi::Result<Loaded> fetch(MusicApi::Client& client, std::int64_t id, Item item, bool byUser) {
            Loaded out;
            BMN_TRY_ASSIGN(out.permit, client.check_sound_effect(id));
            if (!out.permit.can_use) {
                return out;
            }
            if (id == MASTER || id == EMOTION) {
                out.item.id = id;
                out.item.name = id == MASTER ? MASTER_NAME : EMOTION_NAME;
                if (id == MASTER) {
                    BMN_TRY_ASSIGN(out.material, client.get_master_sound_material());
                } else if (out.emotions = EmotionPresets::load(); !out.emotions) {
                    return out;
                }
                if (byUser) {
                    (void) client.register_sound_effect_use(id);
                }
                return out;
            }
            if (item.link.empty()) {
                BMN_TRY_ASSIGN(const auto all, client.get_sound_effects());
                auto found = std::find_if(all.begin(), all.end(), [&](const Item& entry) { return entry.id == id; });
                if (found == all.end()) {
                    return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "音效已下架");
                }
                item = *found;
            }
            BMN_TRY_ASSIGN(auto data, client.download_sound_effect(item));
            if (id == SMART) {
                out.data = std::move(data);
            } else {
                BMN_TRY_ASSIGN(auto preset, b_music_base_ncm::audio::load_effect_preset(data));
                out.preset = std::make_shared<const Preset>(std::move(preset));
            }
            out.item = std::move(item);
            if (byUser) {
                (void) client.register_sound_effect_use(id);
            }
            return out;
        }

        void activate(std::int64_t id, bool byUser) {
            Item item;
            auto found = std::find_if(effects.items.begin(), effects.items.end(),
                                      [&](const Item& entry) { return entry.id == id; });
            if (found != effects.items.end()) {
                item = *found;
            }
            pending = id;
            MusicApi::request<Loaded>(
                    [id, item, byUser](MusicApi::Client& client) { return fetch(client, id, item, byUser); },
                    [id, byUser, ticket = ++serial](MusicApi::Result<Loaded> result) {
                        if (ticket != serial) {
                            return;
                        }
                        pending = 0;
                        if (!result) {
                            retryAt = Clock::now() + RETRY;
                            if (byUser) {
                                Notices::add(Notices::Kind::Failed,
                                             "音效加载失败：" + MusicApi::describe(result.error()), 4000);
                            }
                            return;
                        }
                        if (!result->permit.can_use) {
                            if (byUser) {
                                Notices::add(Notices::Kind::Failed, refusal(result->permit.vip_type), 4000);
                            } else {
                                revoke();
                            }
                            return;
                        }
                        if (id == EMOTION && !result->emotions) {
                            std::string text = EmotionPresets::installed()
                                    ? "网易云音乐客户端里没有情绪调音师的数据，请更新客户端"
                                    : "使用情绪调音师需要先安装网易云音乐客户端";
                            if (!byUser) {
                                on = false;
                                silence();
                                save();
                                text += "，音效已关闭";
                            }
                            Notices::add(Notices::Kind::Failed, text, 5000);
                            return;
                        }
                        silence();
                        applied = id;
                        material = std::move(result->material);
                        emotions = std::move(result->emotions);
                        checkAt = Clock::now() + RECHECK;
                        smartData = std::move(result->data);
                        if (result->preset) {
                            AudioOutput::setEffect(result->preset);
                        }
                        on = true;
                        chosen = id;
                        chosenName = result->item.name;
                        save();
                    });
        }

        void recheck() {
            checkAt = Clock::now() + RECHECK;
            MusicApi::request<Permit>(
                    [id = applied](MusicApi::Client& client) { return client.check_sound_effect(id); },
                    [ticket = serial](MusicApi::Result<Permit> result) {
                        if (ticket == serial && result && !result->can_use) {
                            ++serial;
                            revoke();
                        }
                    });
        }

        MusicApi::Result<Analysis> analyze(MusicApi::Client& client, std::int64_t kind, std::int64_t id) {
            Analysis out;
            if (kind == EMOTION) {
                BMN_TRY_ASSIGN(out.parameters, client.get_emotion_features(id));
                return out;
            }
            BMN_TRY_ASSIGN(const auto effect, client.get_master_sound_effect(id));
            if (effect.link.empty()) {
                return out;
            }
            BMN_TRY_ASSIGN(const auto data, client.download_sound_effect(effect));
            BMN_TRY_ASSIGN(const auto file, b_music_base_ncm::audio::decode_effect_file(data));
            if (file.kind != b_music_base_ncm::audio::EffectFileKind::Parameters) {
                return out;
            }
            out.tuning.style = effect.name;
            out.tuning.brief = effect.brief;
            out.parameters.assign(file.data.begin(), file.data.end());
            return out;
        }

        void install(const std::string& parameters) {
            if (auto preset = b_music_base_ncm::audio::parse_effect_parameters(parameters)) {
                AudioOutput::setEffect(std::make_shared<const Preset>(std::move(*preset)));
            } else {
                AudioOutput::setEffect(nullptr);
            }
        }

        void applyEmotion() {
            analysis.tuning.emotion = -1;
            analysis.tuning.style.clear();
            if (analysis.parameters.empty() || !emotions) {
                AudioOutput::setEffect(nullptr);
                return;
            }
            auto effect =
                    b_music_base_ncm::audio::compose_emotion_effect(analysis.parameters, *emotions, spatial);
            if (!effect) {
                AudioOutput::setEffect(nullptr);
                return;
            }
            analysis.tuning.emotion = effect->emotion;
            analysis.tuning.style = EMOTION_NAMES[effect->emotion];
            install(effect->parameters);
        }

        void applyMaster() {
            namespace audio = b_music_base_ncm::audio;
            auto compose = [] {
                return audio::compose_master_effect(analysis.parameters, material.base, material.options, wishes,
                                                    spatial);
            };
            auto merged = compose();
            if (!merged) {
                analysis.parameters.clear();
                analysis.tuning.style = DEFAULT_STYLE;
                analysis.tuning.brief.clear();
                merged = compose();
            }
            if (merged) {
                install(*merged);
            }
        }

        void applyAnalysis() {
            if (applied == EMOTION) {
                applyEmotion();
            } else {
                applyMaster();
            }
        }

        void analysisReady(std::int64_t id, Analysis value) {
            analysis = std::move(value);
            analysis.tuning.song = id;
            if (applied == MASTER && analysis.parameters.empty()) {
                analysis.tuning.style = DEFAULT_STYLE;
            }
            analyzed = true;
            applyAnalysis();
        }

        void followAnalysis() {
            const MusicSearch::Song* song = Player::current();
            std::int64_t id = song != nullptr && song->id > 0 ? song->id : 0;
            bool surround = Player::level() == "sky";
            bool changed = surround != spatial;
            spatial = surround;
            if (id == followedSong) {
                if (changed && analyzed) {
                    applyAnalysis();
                }
                return;
            }
            followedSong = id;
            analysis = {};
            analyzed = false;
            if (id == 0) {
                analysisReady(id, {});
                return;
            }
            MusicApi::request<Analysis>(
                    [id, kind = applied](MusicApi::Client& client) { return analyze(client, kind, id); },
                    [id, kind = applied, ticket = serial](MusicApi::Result<Analysis> result) {
                        if (ticket != serial || applied != kind || id != followedSong) {
                            return;
                        }
                        analysisReady(id, result ? std::move(*result) : Analysis{});
                    });
        }

        void followSong() {
            const MusicSearch::Song* song = Player::current();
            std::int64_t id = song != nullptr && song->id > 0 ? song->id : 0;
            if (id == followedSong) {
                return;
            }
            followedSong = id;
            if (id == 0) {
                AudioOutput::setEffect(nullptr);
                return;
            }
            MusicApi::request<Preset>(
                    [id, data = smartData](MusicApi::Client& client) -> MusicApi::Result<Preset> {
                        BMN_TRY_ASSIGN(const auto key, client.get_smart_sound_key(id));
                        if (key.empty()) {
                            return Preset{};
                        }
                        return b_music_base_ncm::audio::load_effect_preset(data, key);
                    },
                    [id, ticket = serial](MusicApi::Result<Preset> result) {
                        if (ticket != serial || applied != SMART || id != followedSong) {
                            return;
                        }
                        AudioOutput::setEffect(result ? std::make_shared<const Preset>(std::move(*result)) : nullptr);
                    });
        }
    }

    const List& list() {
        return effects;
    }

    bool available() {
        return MusicApi::ready() && Account::signedIn();
    }

    void load() {
        if (!available() || effects.loading) {
            return;
        }
        effects.loading = true;
        effects.problem.clear();
        MusicApi::request<std::vector<Item>>(
                [](MusicApi::Client& client) { return client.get_sound_effects(); },
                [session = MusicApi::sessionId(), user = knownUser](MusicApi::Result<std::vector<Item>> result) {
                    if (session != knownSession || user != knownUser) {
                        return;
                    }
                    effects.loading = false;
                    if (!result) {
                        effects.problem = MusicApi::describe(result.error());
                        return;
                    }
                    effects.items = std::move(*result);
                });
    }

    bool enabled() {
        return on;
    }

    bool busy() {
        return pending != 0;
    }

    std::int64_t selected() {
        return pending != 0 ? pending : chosen;
    }

    std::string selectedName() {
        return chosenName;
    }

    void choose(std::int64_t id) {
        if (!available() || id <= 0 || id == pending || (pending == 0 && on && id == applied)) {
            return;
        }
        activate(id, true);
    }

    const Tuning& tuning() {
        return analysis.tuning;
    }

    const std::vector<Preference>& preferences() {
        return wishes;
    }

    void setPreferences(std::vector<Preference> values) {
        wishes = std::move(values);
        save();
        if (applied == MASTER && analyzed) {
            applyMaster();
        }
    }

    void setEnabled(bool value) {
        if (value) {
            if (!on) {
                choose(chosen);
            }
            return;
        }
        ++serial;
        pending = 0;
        on = false;
        silence();
        save();
    }

    void restore() {
        effects = {};
        on = false;
        chosen = 0;
        chosenName.clear();
        wishes.clear();
        const auto& data = Config::data();
        auto item = data.find("soundEffect");
        if (item == data.end() || !item->is_object()) {
            return;
        }
        auto id = item->find("id");
        auto name = item->find("name");
        auto state = item->find("enabled");
        chosen = id != item->end() && id->is_number_integer() ? id->get<std::int64_t>() : 0;
        chosenName = name != item->end() && name->is_string() ? name->get<std::string>() : std::string();
        on = chosen > 0 && state != item->end() && *state == true;
        auto keys = item->find("preferences");
        if (keys == item->end() || !keys->is_array()) {
            return;
        }
        for (const auto& [value, key] : PREFERENCE_KEYS) {
            if (std::find(keys->begin(), keys->end(), key) != keys->end()) {
                wishes.push_back(value);
            }
        }
    }

    void poll() {
        if (!MusicApi::ready() || Account::restoring()) {
            return;
        }
        std::int64_t user = Account::signedIn() ? Account::profile().userId : 0;
        if (knownSession != MusicApi::sessionId() || knownUser != user) {
            knownSession = MusicApi::sessionId();
            knownUser = user;
            ++serial;
            pending = 0;
            retryAt = {};
            effects = {};
            silence();
        }
        if (user == 0 || !on || pending != 0) {
            return;
        }
        if (applied != chosen) {
            if (Clock::now() >= retryAt) {
                activate(chosen, false);
            }
            return;
        }
        if (Clock::now() >= checkAt) {
            recheck();
        }
        if (applied == SMART) {
            followSong();
        } else if (applied == MASTER || applied == EMOTION) {
            followAnalysis();
        }
    }
}
