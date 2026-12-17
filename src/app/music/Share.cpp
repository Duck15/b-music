#include "app/music/Share.h"
#include "app/music/Account.h"
#include "app/music/Messages.h"
#include "app/music/MusicApi.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace Share {

    namespace {
        constexpr int PAGE = 100;

        Contacts state;
        int generation = 0;

        void mergeRecent() {
            const Messages::Inbox& inbox = Messages::inbox();
            std::vector<Contact> recent;
            for (const Messages::Conversation& item : inbox.items) {
                if (item.user > 0) {
                    recent.push_back({item.user, item.nickname, item.avatar, true});
                }
            }
            std::unordered_set<std::int64_t> seen;
            std::vector<Contact> merged;
            for (Contact& contact : recent) {
                if (seen.insert(contact.id).second) {
                    merged.push_back(std::move(contact));
                }
            }
            for (Contact& contact : state.items) {
                if (!contact.recent && seen.insert(contact.id).second) {
                    merged.push_back(std::move(contact));
                }
            }
            state.items = std::move(merged);
        }

        void load(bool reset) {
            if (state.loading || !MusicApi::ready() || !Account::signedIn() || (!reset && !state.more)) {
                return;
            }
            if (reset) {
                state.offset = 0;
                state.more = true;
            }
            state.loading = true;
            state.problem.clear();
            int serial = generation;
            int offset = state.offset;
            std::int64_t uid = Account::profile().userId;
            MusicApi::request<std::vector<b_music_base_ncm::UserInfo>>(
                    [uid, offset](MusicApi::Client& client) { return client.get_user_follows(uid, PAGE, offset); },
                    [serial, reset](MusicApi::Result<std::vector<b_music_base_ncm::UserInfo>> result) {
                        if (serial != generation) {
                            return;
                        }
                        state.loading = false;
                        if (!result) {
                            state.problem = MusicApi::describe(result.error());
                            return;
                        }
                        if (reset) {
                            state.items.erase(std::remove_if(state.items.begin(), state.items.end(),
                                                             [](const Contact& item) { return !item.recent; }),
                                              state.items.end());
                        }
                        for (const b_music_base_ncm::UserInfo& user : *result) {
                            if (user.user_id <= 0) {
                                continue;
                            }
                            bool known = std::any_of(state.items.begin(), state.items.end(),
                                                     [&user](const Contact& item) { return item.id == user.user_id; });
                            if (!known) {
                                state.items.push_back({user.user_id, user.nickname, user.avatar_url, false});
                            }
                        }
                        state.offset += PAGE;
                        state.more = (int) result->size() >= PAGE;
                        state.loaded = true;
                        mergeRecent();
                    });
        }
    }

    const Contacts& contacts() {
        if (!state.loaded && !state.loading && state.problem.empty()) {
            mergeRecent();
            load(true);
        }
        return state;
    }

    void moreContacts() {
        load(false);
    }

    void refreshContacts() {
        state.problem.clear();
        mergeRecent();
        load(true);
    }

    void send(Kind kind, std::int64_t id, const std::vector<std::int64_t>& users, const std::string& note,
              std::function<void(bool, const std::string&)> done) {
        if (id <= 0 || users.empty() || !MusicApi::ready()) {
            if (done) {
                done(false, "暂时无法发送，请稍后重试");
            }
            return;
        }
        MusicApi::request<bool>(
                [kind, id, users, note](MusicApi::Client& client) -> MusicApi::Result<bool> {
                    switch (kind) {
                        case Kind::Playlist: return client.send_private_playlist(users, id, note);
                        case Kind::Album: return client.send_private_album(users, id, note);
                        default: return client.send_private_song(users, id, note);
                    }
                },
                [done](MusicApi::Result<bool> result) {
                    bool ok = result && *result;
                    if (ok) {
                        Messages::refreshInbox();
                    }
                    if (done) {
                        done(ok,
                             ok                ? std::string()
                                     : !result ? MusicApi::describe(result.error())
                                               : std::string("发送失败，请稍后重试"));
                    }
                });
    }

    void clear() {
        ++generation;
        state = Contacts();
    }
}
