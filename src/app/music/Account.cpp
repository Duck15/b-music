#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/music/MusicApi.h"
#include "app/system/Config.h"
#include "app/system/Json.h"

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

        void loadProfile(const b_music_base_ncm::LoginProfile& login) {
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
                    refreshAt = Clock::now() + std::chrono::seconds(5);
                    if (result && result->code == 200 && result->user_id == current.userId) {
                        current.membership = membershipOf(*result);
                        if (current.membership != Membership::Unknown) {
                            refreshAt = Clock::now() + std::chrono::minutes(5);
                        }
                    }
                });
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
        Library::clear();
        Config::data().erase(IMPORTED);
        Config::save();
        MusicApi::endSession(!imported);
    }
}
