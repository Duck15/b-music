#include "app/music/Account.h"
#include "app/music/Checkin.h"
#include "app/music/Profile.h"
#include "app/music/Library.h"
#include "app/music/MusicApi.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Platform.h"

#include <core/crypto/crypto.hpp>

#include <algorithm>
#include <chrono>

namespace Account {

    namespace {
        using Clock = std::chrono::steady_clock;
        const char* const IMPORTED = "sessionImported";

        Profile current;
        bool checking = false;
        Clock::time_point refreshAt;

        Profile profileOf(const b_music_base_ncm::LoginProfile& login) {
            Profile out;
            out.userId = login.user_id();
            out.nickname = login.nickname();
            out.avatar = login.avatar_url();
            return out;
        }

        Membership membershipOf(const b_music_base_ncm::VipInfoResult& info) {
            if (info.now <= 0 || !info.redplus.expire_time) {
                return Membership::Unknown;
            }
            if (*info.redplus.expire_time > info.now) {
                return Membership::Svip;
            }
            if (!info.associator.expire_time) {
                return Membership::Unknown;
            }
            if (*info.associator.expire_time > info.now) {
                return Membership::Vip;
            }
            bool package = info.music_package.expire_time && *info.music_package.expire_time > info.now;
            return package ? Membership::Package : Membership::Free;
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
                    } else if (result) {
                        MusicApi::setClient(std::make_shared<MusicApi::Client>());
                    }
                });
    }

    void stop() {
        if (signedIn()) {
            MusicApi::saveSession();
        }
    }

    void signIn(const b_music_base_ncm::LoginProfile& login, bool imported) {
        checking = false;
        Config::data()[IMPORTED] = imported;
        Config::save();
        MusicApi::saveSession();
        loadProfile(login);
    }

    void signOut() {
        if (!signedIn()) {
            return;
        }
        bool imported = Json::boolean(Config::data(), IMPORTED);
        current = {};
        Checkin::clear();
        ::Profile::clear();
        Library::clear();
        Config::data().erase(IMPORTED);
        Config::save();
        MusicApi::endSession(!imported);
    }
}
