#pragma once

#include <core/base/types.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Account {

    enum class Membership { Unknown, Free, Package, Vip, Svip };

    struct Profile {
        std::int64_t userId = 0;
        std::string nickname;
        std::string avatar;
        std::string detail;
        Membership membership = Membership::Unknown;
        int vipLevel = 0;
        std::int64_t membershipExpire = 0;
    };

    bool signedIn();
    bool restoring();
    const Profile& profile();
    const std::vector<Profile>& savedProfiles();
    void saveCurrentSession();
    bool select(std::int64_t userId);
    void refreshMembership();
    void refreshQualityRights();
    bool canUseQuality(b_music_base_ncm::AudioLevel level);
    void openWeb(const std::string& path);
    void updateProfile(const std::string& nickname, const std::string& avatar);
    void start();
    void stop();
    void signIn(const b_music_base_ncm::LoginProfile& login, bool imported);
    void signOut();
}
