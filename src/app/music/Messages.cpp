#include "app/music/Messages.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Messages {

    namespace {
        constexpr int INBOX_PAGE = 30;
        constexpr int THREAD_PAGE = 30;
        constexpr long long COUNT_EVERY_MS = 15000;
        constexpr long long INBOX_EVERY_MS = 10000;
        constexpr long long THREAD_EVERY_MS = 4000;

        constexpr int FEED_PAGE = 30;

        struct FeedState {
            Feed feed;
            std::int64_t cursor = -1;
            int offset = 0;
        };

        Inbox inboxState;
        std::unordered_map<std::int64_t, Thread> threads;
        std::array<FeedState, BOX_COUNT> feeds;
        Counts countState;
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
                            countState.messages = unreadCount;
                            countState.comments = std::max(0, result->comment);
                            countState.mentions = std::max(0, result->forward);
                            countState.notices = std::max(0, result->notice);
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
        return unreadCount + countState.comments + countState.mentions + countState.notices;
    }

    const Counts& counts() {
        return countState;
    }

    namespace {
        struct Prefix {
            const char* text;
            Target target;
        };

        constexpr Prefix THREADS[] = {{"R_SO_4_", Target::Song},  {"A_PL_0_", Target::Playlist},
                                      {"R_AL_3_", Target::Album}, {"R_MV_5_", Target::Mv},
                                      {"A_EV_2_", Target::Event}, {"A_DJ_1_", Target::Program}};

        void aim(Notice& notice, const std::string& thread) {
            for (const Prefix& prefix : THREADS) {
                std::string_view head(prefix.text);
                if (thread.size() <= head.size() || thread.compare(0, head.size(), head) != 0) {
                    continue;
                }
                std::int64_t id = 0;
                for (size_t i = head.size(); i < thread.size() && thread[i] >= '0' && thread[i] <= '9'; i++) {
                    id = id * 10 + (thread[i] - '0');
                }
                if (id > 0) {
                    notice.target = prefix.target;
                    notice.resource = id;
                }
                return;
            }
        }

        void person(Notice& notice, const b_music_base_ncm::UserInfo& user) {
            notice.user = user.user_id > 0 ? user.user_id : 0;
            notice.nickname = user.nickname;
            notice.avatar = user.avatar_url;
        }

        Notice fromComment(const b_music_base_ncm::MsgCommentItem& item) {
            Notice notice;
            notice.key = "c" + std::to_string(item.comment_id);
            notice.time = item.time;
            person(notice, item.user);
            bool toMe = item.be_replied_user.user_id > 0 && item.be_replied_user.user_id == Account::profile().userId;
            notice.action = toMe ? "回复了你" : "发表了评论";
            notice.text = item.content;
            notice.quote = item.be_replied_content;
            notice.subject = item.resource_name;
            notice.cover = item.resource_cover;
            aim(notice, item.thread_id);
            return notice;
        }

        Notice fromMention(const b_music_base_ncm::MsgForwardItem& item) {
            Notice notice;
            notice.key = "m" + std::to_string(item.id) + "_" + std::to_string(item.time);
            notice.time = item.time;
            person(notice, item.from_user);
            notice.action = "提到了你";
            notice.text = item.comment_content;
            notice.subject = item.resource_detail.empty() ? item.resource_name
                                                          : item.resource_name + " - " + item.resource_detail;
            notice.cover = item.resource_cover;
            aim(notice, item.thread_id);
            if (notice.target == Target::None && item.resource_type == 4 && item.resource_id > 0) {
                notice.target = Target::Song;
                notice.resource = item.resource_id;
            }
            return notice;
        }

        Notice fromNotice(const b_music_base_ncm::MsgNoticeItem& item) {
            Notice notice;
            notice.key = "n" + std::to_string(item.id);
            notice.time = item.time;
            person(notice, item.actor);
            notice.text = item.target_name;
            notice.cover = item.target_cover;
            switch (item.kind) {
                case 1:
                    notice.action = "赞了你的动态";
                    notice.target = Target::Event;
                    notice.resource = item.target_id;
                    break;
                case 2:
                    notice.action = "收藏了你的歌单";
                    notice.target = Target::Playlist;
                    notice.resource = item.target_id;
                    break;
                case 6:
                    notice.action = "赞了你的评论";
                    aim(notice, item.thread_id);
                    break;
                case 7:
                    notice.action = "赞了你的声音";
                    notice.target = Target::Program;
                    notice.resource = item.target_id;
                    break;
                case 8:
                    notice.action = "订阅了你的播客";
                    notice.target = Target::Radio;
                    notice.resource = item.target_id;
                    break;
                default:
                    notice.action = item.action.empty() ? std::string("发来一条通知") : item.action;
                    notice.target = notice.user > 0 ? Target::User : Target::None;
                    notice.resource = notice.user;
                    break;
            }
            return notice;
        }

        void settle(Box box, int serial, bool reset, std::vector<Notice> items, bool more, std::int64_t cursor,
                    const std::string& problem) {
            if (serial != generation) {
                return;
            }
            FeedState& state = feeds[(size_t) box];
            state.feed.loading = false;
            if (!problem.empty()) {
                state.feed.problem = problem;
                return;
            }
            if (reset) {
                state.feed.items.clear();
                state.offset = 0;
            }
            for (Notice& notice : items) {
                bool known = std::any_of(state.feed.items.begin(), state.feed.items.end(),
                                         [&notice](const Notice& item) { return item.key == notice.key; });
                if (!known) {
                    state.feed.items.push_back(std::move(notice));
                }
            }
            state.offset += FEED_PAGE;
            state.cursor = cursor;
            state.feed.more = more && !items.empty();
            state.feed.loaded = true;
            if (box == Box::Comments) {
                countState.comments = 0;
            } else if (box == Box::Mentions) {
                countState.mentions = 0;
            } else {
                countState.notices = 0;
            }
        }

        void loadFeed(Box box, bool reset) {
            FeedState& state = feeds[(size_t) box];
            if (state.feed.loading || !MusicApi::ready() || !Account::signedIn() || (!reset && !state.feed.more)) {
                return;
            }
            state.feed.loading = true;
            state.feed.problem.clear();
            int serial = generation;
            std::int64_t cursor = reset ? -1 : state.cursor;
            int offset = reset ? 0 : state.offset;
            std::int64_t uid = Account::profile().userId;
            auto failed = [](const auto& result) {
                return !result                ? MusicApi::describe(result.error())
                        : result->code != 200 ? std::string("加载失败，请稍后重试")
                                              : std::string();
            };
            if (box == Box::Comments) {
                MusicApi::request<b_music_base_ncm::MsgCommentListResult>(
                        [uid, cursor](MusicApi::Client& client) {
                            return client.get_msg_comments(uid, FEED_PAGE, cursor);
                        },
                        [serial, reset, failed](MusicApi::Result<b_music_base_ncm::MsgCommentListResult> result) {
                            std::string problem = failed(result);
                            std::vector<Notice> items;
                            std::int64_t next = -1;
                            if (problem.empty()) {
                                for (const b_music_base_ncm::MsgCommentItem& item : result->comments) {
                                    items.push_back(fromComment(item));
                                    next = item.time;
                                }
                            }
                            settle(Box::Comments, serial, reset, std::move(items), problem.empty() && result->more,
                                   next, problem);
                        });
            } else if (box == Box::Mentions) {
                MusicApi::request<b_music_base_ncm::MsgForwardListResult>(
                        [offset](MusicApi::Client& client) { return client.get_msg_forwards(FEED_PAGE, offset); },
                        [serial, reset, failed](MusicApi::Result<b_music_base_ncm::MsgForwardListResult> result) {
                            std::string problem = failed(result);
                            std::vector<Notice> items;
                            if (problem.empty()) {
                                for (const b_music_base_ncm::MsgForwardItem& item : result->forwards) {
                                    items.push_back(fromMention(item));
                                }
                            }
                            settle(Box::Mentions, serial, reset, std::move(items), problem.empty() && result->more, -1,
                                   problem);
                        });
            } else {
                MusicApi::request<b_music_base_ncm::MsgNoticeListResult>(
                        [cursor](MusicApi::Client& client) { return client.get_msg_notices(FEED_PAGE, cursor); },
                        [serial, reset, failed](MusicApi::Result<b_music_base_ncm::MsgNoticeListResult> result) {
                            std::string problem = failed(result);
                            std::vector<Notice> items;
                            std::int64_t next = -1;
                            if (problem.empty()) {
                                for (const b_music_base_ncm::MsgNoticeItem& item : result->notices) {
                                    items.push_back(fromNotice(item));
                                    next = item.time;
                                }
                                if (result->last_time > 0) {
                                    next = result->last_time;
                                }
                            }
                            settle(Box::Notices, serial, reset, std::move(items), problem.empty() && result->more, next,
                                   problem);
                        });
            }
        }
    }

    const Feed& feed(Box box) {
        FeedState& state = feeds[(size_t) box];
        if (!state.feed.loaded && !state.feed.loading && state.feed.problem.empty()) {
            loadFeed(box, true);
        }
        return state.feed;
    }

    void refreshFeed(Box box) {
        feeds[(size_t) box].feed.problem.clear();
        loadFeed(box, true);
    }

    void moreFeed(Box box) {
        loadFeed(box, false);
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
        feeds = {};
        countState = Counts();
        counting = false;
        countedAt = 0;
        inboxAt = 0;
        threadAt = 0;
        watched = 0;
    }
}
