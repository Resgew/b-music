#include "app/music/Account.h"
#include "app/music/Checkin.h"
#include "app/music/Profile.h"
#include "app/music/Library.h"
#include "app/music/MusicApi.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Platform.h"
#include "app/system/Notices.h"
#include "app/system/Store.h"

#include <core/crypto/crypto.hpp>

#include <algorithm>
#include <chrono>

namespace Account {

    namespace {
        using Clock = std::chrono::steady_clock;
        using b_music_base_ncm::AccountQualityRights;
        const char* const IMPORTED = "sessionImported";
        const char* const ACCOUNTS = "savedAccounts";

        Profile current;
        std::vector<Profile> saved;
        bool checking = false;
        Clock::time_point refreshAt;

        struct QualityState {
            AccountQualityRights rights;
            std::uint64_t session = 0;
            bool loaded = false;
            Clock::time_point refreshAt;
        };

        QualityState quality;
        unsigned qualitySerial = 0;

        std::string sessionKey(std::int64_t id) {
            return "Session." + std::to_string(id);
        }

        void persistAccounts() {
            auto entries = nlohmann::json::array();
            for (const auto& profile : saved) {
                entries.push_back({{"id", profile.userId}, {"nickname", profile.nickname}, {"avatar", profile.avatar},
                                   {"imported", profile.detail == "imported"}});
            }
            Config::data()[ACCOUNTS] = std::move(entries);
            Config::save();
        }

        void remember(bool imported) {
            if (current.userId <= 0 || !MusicApi::saveSessionAs(sessionKey(current.userId))) {
                return;
            }
            Profile entry = current;
            entry.detail = imported ? "imported" : "";
            auto it = std::find_if(saved.begin(), saved.end(), [id = entry.userId](const Profile& item) {
                return item.userId == id;
            });
            if (it == saved.end()) {
                saved.push_back(std::move(entry));
            } else {
                *it = std::move(entry);
            }
            persistAccounts();
        }

        Profile profileOf(const b_music_base_ncm::LoginProfile& login) {
            Profile out;
            out.userId = login.user_id();
            out.nickname = login.nickname();
            out.avatar = login.avatar_url();
            return out;
        }

        Membership membershipOf(const b_music_base_ncm::VipInfoResult& info) {
            if (info.now <= 0) {
                return Membership::Unknown;
            }
            auto active = [&info](const b_music_base_ncm::VipPackageInfo& entry) {
                return entry.expire_time && *entry.expire_time > info.now;
            };
            if (active(info.redplus)) {
                return Membership::Svip;
            }
            if (active(info.associator)) {
                return Membership::Vip;
            }
            return active(info.music_package) ? Membership::Package : Membership::Free;
        }

        std::int64_t expireOf(const b_music_base_ncm::VipInfoResult& info, Membership membership) {
            switch (membership) {
                case Membership::Svip: return info.redplus.expire_time.value_or(0);
                case Membership::Vip: return info.associator.expire_time.value_or(0);
                case Membership::Package: return info.music_package.expire_time.value_or(0);
                default: return 0;
            }
        }

        void loadProfile(const b_music_base_ncm::LoginProfile& login) {
            Checkin::clear();
            ::Profile::clear();
            current = profileOf(login);
            refreshAt = {};
            refreshMembership();
            quality = {};
            refreshQualityRights();
            Library::refresh();
        }
    }

    bool signedIn() {
        return current.userId > 0;
    }

    bool restoring() {
        return checking;
    }

    const Profile& profile() {
        return current;
    }

    const std::vector<Profile>& savedProfiles() {
        return saved;
    }

    void saveCurrentSession() {
        if (signedIn() && !checking) {
            remember(Json::boolean(Config::data(), IMPORTED));
        }
    }

    bool select(std::int64_t userId) {
        auto it = std::find_if(saved.begin(), saved.end(), [userId](const Profile& item) {
            return item.userId == userId;
        });
        if (it == saved.end() || checking || userId == current.userId) {
            return false;
        }
        Profile next = *it;
        saveCurrentSession();
        auto candidate = MusicApi::loadSession(sessionKey(userId));
        if (!candidate) {
            Notices::add(Notices::Kind::Failed, "无法切换到这个账号，请重新登录", 3000);
            return false;
        }
        checking = true;
        MusicApi::request<b_music_base_ncm::LoginProfile>(
                [candidate](MusicApi::Client&) { return candidate->get_login_status(); },
                [session = MusicApi::sessionId(), userId, candidate, next](MusicApi::Result<b_music_base_ncm::LoginProfile> result) {
                    if (session != MusicApi::sessionId()) {
                        return;
                    }
                    checking = false;
                    if (result && result->is_login && result->user_id() == userId) {
                        MusicApi::setClient(candidate);
                        MusicApi::saveSession();
                        Library::clear();
                        Config::data()[IMPORTED] = next.detail == "imported";
                        Config::save();
                        loadProfile(*result);
                        remember(Json::boolean(Config::data(), IMPORTED));
                    } else if (result) {
                        saved.erase(std::remove_if(saved.begin(), saved.end(),
                                                   [userId](const Profile& item) { return item.userId == userId; }),
                                    saved.end());
                        Store::remove(sessionKey(userId));
                        persistAccounts();
                        Notices::add(Notices::Kind::Failed, "账号登录状态失效，请重新登录", 3000);
                    } else {
                        Notices::add(Notices::Kind::Failed, "账号验证失败，请检查网络后重试", 3000);
                    }
                });
        return true;
    }

    void refreshMembership() {
        if (!signedIn() || Clock::now() < refreshAt) {
            return;
        }
        refreshAt = Clock::time_point::max();
        MusicApi::request<b_music_base_ncm::VipInfoResult>(
                [](MusicApi::Client& client) { return client.get_vip_info(); },
                [session = MusicApi::sessionId()](MusicApi::Result<b_music_base_ncm::VipInfoResult> result) {
                    if (session != MusicApi::sessionId() || !signedIn()) {
                        return;
                    }
                    current.membership = Membership::Unknown;
                    current.vipLevel = 0;
                    current.membershipExpire = 0;
                    refreshAt = Clock::now() + std::chrono::seconds(5);
                    if (result && result->code == 200 && result->user_id == current.userId) {
                        current.membership = membershipOf(*result);
                        current.vipLevel = std::max(0, result->red_vip_level);
                        current.membershipExpire = expireOf(*result, current.membership);
                        if (current.membership != Membership::Unknown) {
                            refreshAt = Clock::now() + std::chrono::minutes(5);
                        }
                    }
                });
    }

    void refreshQualityRights() {
        if (!signedIn() || restoring() || !MusicApi::ready()) {
            return;
        }
        const auto session = MusicApi::sessionId();
        if (quality.session == session && Clock::now() < quality.refreshAt) {
            return;
        }
        if (quality.session != session) {
            quality = {};
            quality.session = session;
        }
        quality.refreshAt = Clock::time_point::max();
        unsigned serial = ++qualitySerial;
        MusicApi::request<AccountQualityRights>(
                [](MusicApi::Client& client) { return client.get_account_quality_rights(); },
                [session, serial, user = current.userId](MusicApi::Result<AccountQualityRights> result) {
                    if (serial != qualitySerial || session != MusicApi::sessionId() || user != current.userId) {
                        return;
                    }
                    using namespace std::chrono;
                    milliseconds delay = seconds(5);
                    if (result) {
                        quality.rights = *result;
                        quality.loaded = true;
                        if (result->complete) {
                            delay = minutes(5);
                        }
                        if (result->expires_in_ms > 0) {
                            delay = std::min(delay, milliseconds(result->expires_in_ms));
                        }
                    }
                    quality.refreshAt = Clock::now() + delay;
                });
    }

    bool canUseQuality(b_music_base_ncm::AudioLevel level) {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::QualityAccess;
        if (!signedIn() || restoring()) {
            return true;
        }
        auto index = (size_t) level;
        if (level > AudioLevel::Hires && quality.loaded && quality.session == MusicApi::sessionId() &&
            index < quality.rights.levels.size() && quality.rights.levels[index] != QualityAccess::Unknown) {
            return quality.rights.levels[index] == QualityAccess::Allowed;
        }
        switch (current.membership) {
            case Membership::Free: return level <= AudioLevel::Exhigh;
            case Membership::Package: return level <= AudioLevel::Lossless;
            case Membership::Vip: return level <= AudioLevel::Jyeffect;
            default: return true;
        }
    }

    void openWeb(const std::string& path) {
        const std::string plain = "https://music.163.com" + path;
        if (!signedIn() || !MusicApi::ready()) {
            Platform::openUrl(plain);
            return;
        }
        MusicApi::request<std::string>(
                [](MusicApi::Client& client) { return client.get_sso_login_token(); },
                [path, plain, session = MusicApi::sessionId()](MusicApi::Result<std::string> result) {
                    if (!result || session != MusicApi::sessionId() || !signedIn()) {
                        Platform::openUrl(plain);
                        return;
                    }
                    using b_music_base_ncm::crypto::url_encode;
                    Platform::openUrl("https://music.163.com/sso/login?token=" + url_encode(*result) +
                                      "&uid=" + std::to_string(current.userId) + "&url=" + url_encode(path) +
                                      "&forceReplaceLogin=true");
                });
    }

    void updateProfile(const std::string& nickname, const std::string& avatar) {
        if (!nickname.empty()) {
            current.nickname = nickname;
        }
        if (!avatar.empty()) {
            current.avatar = avatar;
        }
    }

    void start() {
        saved.clear();
        auto entries = Config::data().find(ACCOUNTS);
        if (entries != Config::data().end() && entries->is_array()) {
            for (const auto& entry : *entries) {
                if (!entry.is_object()) continue;
                auto id = entry.find("id");
                if (id == entry.end() || !id->is_number_integer() || id->get<std::int64_t>() <= 0) continue;
                Profile profile;
                profile.userId = id->get<std::int64_t>();
                profile.nickname = Json::text(entry, "nickname");
                profile.avatar = Json::text(entry, "avatar");
                profile.detail = Json::boolean(entry, "imported") ? "imported" : "";
                saved.push_back(std::move(profile));
            }
        }
        if (!MusicApi::ready() || !MusicApi::hasSession()) {
            return;
        }
        checking = true;
        MusicApi::request<b_music_base_ncm::LoginProfile>(
                [](MusicApi::Client& client) { return client.get_login_status(); },
                [session = MusicApi::sessionId()](MusicApi::Result<b_music_base_ncm::LoginProfile> result) {
                    if (session != MusicApi::sessionId()) {
                        return;
                    }
                    checking = false;
                    if (result && result->is_login && result->user_id() > 0) {
                        loadProfile(*result);
                        remember(Json::boolean(Config::data(), IMPORTED));
                    } else if (result) {
                        MusicApi::setClient(std::make_shared<MusicApi::Client>());
                    }
                });
    }

    void stop() {
        if (signedIn()) {
            MusicApi::saveSession();
            saveCurrentSession();
        }
    }

    void signIn(const b_music_base_ncm::LoginProfile& login, bool imported) {
        checking = false;
        if (signedIn() && current.userId != login.user_id()) {
            Library::clear();
        }
        Config::data()[IMPORTED] = imported;
        Config::save();
        MusicApi::saveSession();
        loadProfile(login);
        remember(imported);
    }

    void signOut() {
        if (!signedIn()) {
            return;
        }
        checking = false;
        bool imported = Json::boolean(Config::data(), IMPORTED);
        auto id = current.userId;
        saved.erase(std::remove_if(saved.begin(), saved.end(), [id](const Profile& item) { return item.userId == id; }),
                    saved.end());
        Store::remove(sessionKey(id));
        persistAccounts();
        current = {};
        quality = {};
        Checkin::clear();
        ::Profile::clear();
        Library::clear();
        Config::data().erase(IMPORTED);
        Config::save();
        MusicApi::endSession(!imported);
    }
}
