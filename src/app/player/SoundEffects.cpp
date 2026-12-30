#include "app/player/SoundEffects.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/player/AudioOutput.h"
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
        constexpr std::int64_t SMART = 200;
        constexpr int SVIP = 15;
        constexpr std::chrono::seconds RETRY{60};
        constexpr std::chrono::hours RECHECK{6};

        struct Loaded {
            Permit permit;
            Item item;
            std::vector<std::uint8_t> data;
            std::shared_ptr<const Preset> preset;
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
        std::int64_t smartSong = 0;

        void save() {
            Config::data()["soundEffect"] = {{"enabled", on}, {"id", chosen}, {"name", chosenName}};
            Config::save();
        }

        void silence() {
            applied = 0;
            smartData.clear();
            smartSong = 0;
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
                        silence();
                        applied = id;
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

        void followSong() {
            const MusicSearch::Song* song = Player::current();
            std::int64_t id = song != nullptr && song->id > 0 ? song->id : 0;
            if (id == smartSong) {
                return;
            }
            smartSong = id;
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
                        if (ticket != serial || applied != SMART || id != smartSong) {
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
        }
    }
}
