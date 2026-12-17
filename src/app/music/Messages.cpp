#include "app/music/Messages.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <unordered_map>
#include <utility>

namespace Messages {

    namespace {
        constexpr int INBOX_PAGE = 30;
        constexpr int THREAD_PAGE = 30;
        constexpr long long COUNT_EVERY_MS = 15000;
        constexpr long long INBOX_EVERY_MS = 10000;
        constexpr long long THREAD_EVERY_MS = 4000;

        Inbox inboxState;
        std::unordered_map<std::int64_t, Thread> threads;
        int unreadCount = 0;
        bool counting = false;
        long long countedAt = 0;
        long long inboxAt = 0;
        long long threadAt = 0;
        std::int64_t watched = 0;
        int generation = 0;

        long long now() {
            using namespace std::chrono;
            return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        }

        Content contentOf(const b_music_base_ncm::PrivateMsgContent& raw) {
            Content content;
            content.type = raw.type;
            content.text = raw.text;
            content.title = raw.title;
            content.kind = raw.resource_type;
            content.resource = raw.resource_id;
            content.name = raw.resource_name;
            content.detail = raw.resource_detail;
            content.cover = raw.resource_cover;
            content.link = raw.native_url;
            content.web = raw.web_url;
            return content;
        }

        Thread* find(std::int64_t user) {
            auto found = threads.find(user);
            return found == threads.end() ? nullptr : &found->second;
        }

        Conversation* conversation(std::int64_t user) {
            auto found = std::find_if(inboxState.items.begin(), inboxState.items.end(),
                                      [user](const Conversation& item) { return item.user == user; });
            return found == inboxState.items.end() ? nullptr : &*found;
        }

        void markRead(std::int64_t user) {
            Conversation* item = conversation(user);
            if (item != nullptr && item->unread > 0) {
                unreadCount = std::max(0, unreadCount - item->unread);
                item->unread = 0;
            }
        }

        void absorb(Thread& thread, const b_music_base_ncm::PrivateMsgHistoryResult& page) {
            std::int64_t self = Account::profile().userId;
            int added = 0;
            for (const b_music_base_ncm::PrivateMsgItem& item : page.messages) {
                bool seen = std::any_of(thread.messages.begin(), thread.messages.end(),
                                        [&item](const Message& message) { return message.id == item.id; });
                if (seen || item.id == 0) {
                    continue;
                }
                bool mine = item.from_user.user_id == self;
                Message message;
                message.id = item.id;
                message.time = item.time;
                message.mine = mine;
                message.content = contentOf(item.content);
                thread.messages.push_back(std::move(message));
                ++added;
                if (thread.nickname.empty() || thread.avatar.empty()) {
                    const b_music_base_ncm::UserInfo& other = mine ? item.to_user : item.from_user;
                    if (other.user_id == thread.user) {
                        thread.nickname = other.nickname;
                        thread.avatar = other.avatar_url;
                    }
                }
            }
            std::sort(thread.messages.begin(), thread.messages.end(), [](const Message& a, const Message& b) {
                return a.time != b.time ? a.time < b.time : a.id < b.id;
            });
            if (added > 0) {
                ++thread.revision;
            }
        }

        void fetch(std::int64_t user, bool older) {
            Thread* thread = find(user);
            if (thread == nullptr || thread->loading || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            if (older && (!thread->more || thread->messages.empty())) {
                return;
            }
            std::int64_t before = older ? thread->messages.front().time : 0;
            thread->loading = true;
            thread->problem.clear();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PrivateMsgHistoryResult>(
                    [user, before](MusicApi::Client& client) {
                        return client.get_private_message_history(user, THREAD_PAGE, before);
                    },
                    [user, older, serial](MusicApi::Result<b_music_base_ncm::PrivateMsgHistoryResult> result) {
                        Thread* thread = serial == generation ? find(user) : nullptr;
                        if (thread == nullptr) {
                            return;
                        }
                        thread->loading = false;
                        if (!result || result->code != 200) {
                            if (!thread->loaded || older) {
                                thread->problem = !result ? MusicApi::describe(result.error())
                                                          : std::string("消息加载失败，请稍后重试");
                            }
                            return;
                        }
                        bool first = !thread->loaded;
                        absorb(*thread, *result);
                        if (older || first) {
                            thread->more = result->more;
                        }
                        thread->loaded = true;
                        markRead(user);
                    });
        }

        void loadInbox(bool reset) {
            if (inboxState.loading || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            if (!reset && !inboxState.more) {
                return;
            }
            int offset = reset ? 0 : inboxState.offset;
            inboxState.loading = true;
            inboxState.problem.clear();
            inboxAt = now();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PrivateMsgListResult>(
                    [offset](MusicApi::Client& client) { return client.get_private_messages(INBOX_PAGE, offset); },
                    [offset, reset, serial](MusicApi::Result<b_music_base_ncm::PrivateMsgListResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        inboxState.loading = false;
                        if (!result || result->code != 200) {
                            if (!inboxState.loaded || !reset) {
                                inboxState.problem = !result ? MusicApi::describe(result.error())
                                                             : std::string("私信加载失败，请稍后重试");
                            }
                            return;
                        }
                        std::vector<Conversation> page;
                        for (const b_music_base_ncm::PrivateMsgConversation& item : result->conversations) {
                            Conversation entry;
                            entry.user = item.from_user.user_id;
                            entry.nickname = item.from_user.nickname;
                            entry.avatar = item.from_user.avatar_url;
                            entry.time = item.last_msg_time;
                            entry.preview = preview(contentOf(item.last));
                            entry.unread = item.new_msg_count;
                            if (entry.user > 0) {
                                page.push_back(std::move(entry));
                            }
                        }
                        if (reset) {
                            std::vector<Conversation> kept;
                            if (inboxState.items.size() > page.size()) {
                                for (size_t i = page.size(); i < inboxState.items.size(); i++) {
                                    const Conversation& old = inboxState.items[i];
                                    bool listed = std::any_of(page.begin(), page.end(), [&old](const Conversation& c) {
                                        return c.user == old.user;
                                    });
                                    if (!listed) {
                                        kept.push_back(old);
                                    }
                                }
                            }
                            inboxState.items = std::move(page);
                            inboxState.items.insert(inboxState.items.end(), kept.begin(), kept.end());
                            if (!inboxState.loaded) {
                                inboxState.offset = (int) inboxState.items.size();
                                inboxState.more = result->more;
                            }
                        } else {
                            for (Conversation& entry : page) {
                                if (conversation(entry.user) == nullptr) {
                                    inboxState.items.push_back(std::move(entry));
                                }
                            }
                            inboxState.offset = offset + (int) result->conversations.size();
                            inboxState.more = result->more && !result->conversations.empty();
                        }
                        inboxState.loaded = true;
                        int total = 0;
                        for (const Conversation& entry : inboxState.items) {
                            total += entry.unread;
                        }
                        unreadCount = std::max(total, result->unread_count);
                    });
        }

        void count() {
            if (counting || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            counting = true;
            countedAt = now();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::MsgUnreadCountResult>(
                    [](MusicApi::Client& client) { return client.get_msg_unread_count(); },
                    [serial](MusicApi::Result<b_music_base_ncm::MsgUnreadCountResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        counting = false;
                        if (result && result->code == 200) {
                            if (result->msg > unreadCount && inboxState.loaded) {
                                loadInbox(true);
                            }
                            if (result->msg > unreadCount && watched > 0 && find(watched) != nullptr) {
                                threadAt = now();
                                fetch(watched, false);
                            }
                            unreadCount = std::max(0, result->msg);
                        }
                    });
        }
    }

    const Inbox& inbox() {
        if (!inboxState.loaded && !inboxState.loading && inboxState.problem.empty()) {
            loadInbox(true);
        }
        return inboxState;
    }

    void refreshInbox() {
        inboxState.problem.clear();
        loadInbox(true);
    }

    void moreInbox() {
        loadInbox(false);
    }

    const Thread& thread(std::int64_t user) {
        static const Thread empty;
        Thread* entry = find(user);
        if (entry == nullptr) {
            return empty;
        }
        if (!entry->loaded && !entry->loading && entry->problem.empty()) {
            fetch(user, false);
        }
        return *entry;
    }

    void open(std::int64_t user, const std::string& nickname, const std::string& avatar) {
        if (user <= 0) {
            return;
        }
        auto [found, inserted] = threads.try_emplace(user);
        Thread& entry = found->second;
        entry.user = user;
        if (!nickname.empty()) {
            entry.nickname = nickname;
        }
        if (!avatar.empty()) {
            entry.avatar = avatar;
        }
        entry.problem.clear();
        threadAt = now();
        fetch(user, false);
    }

    void older(std::int64_t user) {
        fetch(user, true);
    }

    void send(std::int64_t user, const std::string& text, std::function<void(bool)> done) {
        Thread* entry = find(user);
        if (entry == nullptr || entry->sending || text.empty() || !MusicApi::ready()) {
            return;
        }
        entry->sending = true;
        int serial = generation;
        MusicApi::request<bool>(
                [user, text](MusicApi::Client& client) {
                    std::array<std::int64_t, 1> ids{user};
                    return client.send_private_text(std::span<const std::int64_t>(ids), text);
                },
                [user, serial, done = std::move(done)](MusicApi::Result<bool> result) {
                    Thread* entry = serial == generation ? find(user) : nullptr;
                    if (entry != nullptr) {
                        entry->sending = false;
                    }
                    bool ok = result && *result;
                    if (!ok) {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("发送失败，请稍后重试"),
                                     3000);
                    } else if (entry != nullptr) {
                        threadAt = now();
                        fetch(user, false);
                        loadInbox(true);
                    }
                    if (done) {
                        done(ok);
                    }
                });
    }

    std::string preview(const Content& content) {
        std::string label;
        if (content.kind == "song") {
            label = "[歌曲] " + content.name;
        } else if (content.kind == "album") {
            label = "[专辑] " + content.name;
        } else if (content.kind == "playlist") {
            label = "[歌单] " + content.name;
        } else if (content.kind == "program") {
            label = "[节目] " + content.name;
        } else if (content.kind == "mv") {
            label = "[MV] " + content.name;
        }
        if (!content.text.empty()) {
            return label.empty() ? content.text : label + " " + content.text;
        }
        if (!label.empty()) {
            return label;
        }
        if (!content.title.empty()) {
            return content.title;
        }
        return "[消息]";
    }

    int unread() {
        return unreadCount;
    }

    void tick(bool viewing, std::int64_t user) {
        if (!Account::signedIn()) {
            return;
        }
        long long at = now();
        watched = viewing ? user : 0;
        if (countedAt == 0 || at - countedAt >= COUNT_EVERY_MS) {
            count();
        }
        if (!viewing) {
            return;
        }
        if (inboxState.loaded && at - inboxAt >= INBOX_EVERY_MS) {
            loadInbox(true);
        }
        Thread* entry = user > 0 ? find(user) : nullptr;
        if (entry != nullptr && entry->loaded && at - threadAt >= THREAD_EVERY_MS) {
            threadAt = at;
            fetch(user, false);
        }
    }

    void clear() {
        ++generation;
        inboxState = Inbox();
        threads.clear();
        unreadCount = 0;
        counting = false;
        countedAt = 0;
        inboxAt = 0;
        threadAt = 0;
        watched = 0;
    }
}
