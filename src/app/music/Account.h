#pragma once

#include <core/base/types.hpp>

#include <cstdint>
#include <string>

namespace Account {

    enum class Membership { Unknown, Free, Package, Vip, Svip };

    struct Profile {
        std::int64_t userId = 0;
        std::string nickname;
        std::string avatar;
        std::string detail;
        Membership membership = Membership::Unknown;
    };

    bool signedIn();
    bool restoring();
    const Profile& profile();
    void refreshMembership();
    void start();
    void stop();
    void signIn(const b_music_base_ncm::LoginProfile& login, bool imported);
    void signOut();
}
