#include "app/music/Checkin.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace Checkin {

    namespace {
        using Clock = std::chrono::steady_clock;
        using Api = MusicApi::Client;
        const char* const AUTO = "autoCheckin";
        const char* const AUTO_DONE = "autoCheckinDone";

        struct Snapshot {
            bool calendar = false;
            std::string signStr;
            std::int64_t now = 0;
            bool lotteries = false;
            std::vector<b_music_base_ncm::SignLottery> lotteryList;
            bool music = false;
            b_music_base_ncm::MusicSignStatus musicStatus;
            bool level = false;
            b_music_base_ncm::UserLevelResult levelResult;
        };

        struct Outcome {
            bool tried = false;
            bool ok = false;
            bool musicTried = false;
            bool musicOk = false;
            bool complete = false;
            int claimed = 0;
            std::string problem;
            std::string song;
            Snapshot snapshot;
        };

        Status current;
        bool fetching = false;
        bool yunbeiBusy = false;
        bool musicBusy = false;
        bool autoBusy = false;
        int generation = 0;
        Clock::time_point refreshAt;
        Clock::time_point pollAt;

        bool localDate(std::time_t seconds, std::tm& out) {
#if defined(_WIN32)
            return localtime_s(&out, &seconds) == 0;
#else
            return localtime_r(&seconds, &out) != nullptr;
#endif
        }

        std::string today() {
            std::tm local{};
            if (!localDate(std::time(nullptr), local)) {
                return std::string();
            }
            char out[16];
            std::snprintf(out, sizeof(out), "%04d-%02d-%02d", local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
            return out;
        }

        bool signedOn(const std::string& signs, std::int64_t now) {
            std::time_t seconds = now > 0 ? (std::time_t) (now / 1000) : std::time(nullptr);
            std::tm local{};
            if (!localDate(seconds, local)) {
                return false;
            }
            size_t index = (size_t) local.tm_mday - 1;
            return index < signs.size() && signs[index] == '1';
        }

        int longestRun(const std::string& signs) {
            int best = 0;
            int run = 0;
            for (char c : signs) {
                run = c == '1' ? run + 1 : 0;
                best = std::max(best, run);
            }
            return best;
        }

        bool musicDone(const b_music_base_ncm::MusicSignStatus& status) {
            for (const b_music_base_ncm::MusicSignDay& day : status.days) {
                if (day.today) {
                    return day.signed_in;
                }
            }
            return true;
        }

        std::string problemOf(const b_music_base_ncm::Error& error) {
            if (error.code != b_music_base_ncm::Errc::ApiError) {
                return std::string();
            }
            for (unsigned char c : error.message) {
                if (c >= 0x80) {
                    return error.message;
                }
            }
            return std::string();
        }

        Snapshot fetch(Api& client) {
            Snapshot out;
            if (auto calendar = client.get_sign_calendar()) {
                out.calendar = true;
                out.signStr = calendar->sign_str;
                out.now = calendar->now;
            }
            if (auto lotteries = client.get_sign_lotteries()) {
                out.lotteries = true;
                out.lotteryList = *lotteries;
            }
            if (auto music = client.get_music_sign_status(0)) {
                out.music = true;
                out.musicStatus = *music;
            }
            if (auto level = client.get_user_level()) {
                out.level = true;
                out.levelResult = *level;
            }
            return out;
        }

        int claimEligible(Api& client) {
            auto calendar = client.get_sign_calendar();
            auto lotteries = client.get_sign_lotteries();
            if (!calendar || !lotteries) {
                return 0;
            }
            int streak = longestRun(calendar->sign_str);
            int claimed = 0;
            for (const b_music_base_ncm::SignLottery& lottery : *lotteries) {
                if (lottery.status == 1 || lottery.lottery_id <= 0 || streak < lottery.sign_day) {
                    continue;
                }
                auto result = client.claim_sign_lottery(lottery.lottery_id);
                if (result && *result) {
                    claimed++;
                }
            }
            return claimed;
        }

        std::int64_t nowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                    .count();
        }

        bool punch(Api& client, std::string& song, std::string& problem) {
            auto done = client.music_sign();
            if (!done) {
                problem = problemOf(done.error());
                return false;
            }
            if (!*done) {
                return false;
            }
            auto record = client.record_music_sign(nowMs());
            if (!record) {
                problem = problemOf(record.error());
                return false;
            }
            song = record->song_name;
            return true;
        }

        bool punched(const Snapshot& snapshot) {
            return !snapshot.music || musicDone(snapshot.musicStatus);
        }

        void apply(const Snapshot& snapshot) {
            current.fetched = true;
            if (snapshot.calendar) {
                current.loaded = true;
                current.signedToday = signedOn(snapshot.signStr, snapshot.now);
                current.streak = longestRun(snapshot.signStr);
            }
            if (snapshot.lotteries) {
                current.milestones.clear();
                for (const b_music_base_ncm::SignLottery& lottery : snapshot.lotteryList) {
                    if (lottery.sign_day > 0) {
                        current.milestones.push_back({lottery.sign_day, lottery.status == 1});
                    }
                }
                std::sort(current.milestones.begin(), current.milestones.end(),
                          [](const Milestone& a, const Milestone& b) { return a.day < b.day; });
            }
            if (snapshot.music) {
                const b_music_base_ncm::MusicSignStatus& music = snapshot.musicStatus;
                current.musicDays.clear();
                for (const b_music_base_ncm::MusicSignDay& day : music.days) {
                    current.musicDays.push_back({day.label, day.signed_in, day.today});
                }
                current.musicLoaded = !current.musicDays.empty();
                current.musicSignedToday = musicDone(music);
                current.musicText = music.subtitle.empty() ? music.title : music.subtitle;
            }
            if (snapshot.level) {
                const b_music_base_ncm::UserLevelResult& level = snapshot.levelResult;
                current.levelLoaded = level.level > 0;
                current.level = level.level;
                current.progress = std::clamp((float) level.progress, 0.0f, 1.0f);
                current.nowPlay = level.now_play_count;
                current.nextPlay = level.next_play_count;
                current.nowLogin = level.now_login_count;
                current.nextLogin = level.next_login_count;
                current.levelFull = level.full;
            }
        }

        void markAutoDone() {
            std::string day = today();
            if (!day.empty()) {
                Config::data()[AUTO_DONE] = std::to_string(Account::profile().userId) + ":" + day;
                Config::save();
            }
        }
    }

    const Status& status() {
        return current;
    }

    bool signing() {
        return yunbeiBusy || autoBusy;
    }

    bool musicSigning() {
        return musicBusy || autoBusy;
    }

    void refresh(bool force) {
        if (force) {
            refreshAt = {};
        }
        if (fetching || !Account::signedIn() || !MusicApi::ready() || Clock::now() < refreshAt) {
            return;
        }
        fetching = true;
        int serial = generation;
        MusicApi::request<Snapshot>([](Api& client) -> MusicApi::Result<Snapshot> { return fetch(client); },
                                    [serial](MusicApi::Result<Snapshot> result) {
                                        if (serial != generation) {
                                            return;
                                        }
                                        fetching = false;
                                        bool ok = result && result->calendar;
                                        refreshAt = Clock::now() +
                                                (ok ? std::chrono::seconds(60) : std::chrono::seconds(10));
                                        if (result) {
                                            apply(*result);
                                        }
                                    });
    }

    void sign() {
        if (yunbeiBusy || autoBusy || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        yunbeiBusy = true;
        int serial = generation;
        MusicApi::request<Outcome>(
                [](Api& client) -> MusicApi::Result<Outcome> {
                    Outcome out;
                    out.tried = true;
                    auto signed_ = client.yunbei_sign();
                    if (signed_) {
                        out.ok = *signed_;
                    } else {
                        out.problem = problemOf(signed_.error());
                    }
                    if (out.ok) {
                        out.claimed = claimEligible(client);
                    }
                    out.snapshot = fetch(client);
                    return out;
                },
                [serial](MusicApi::Result<Outcome> result) {
                    if (serial != generation) {
                        return;
                    }
                    yunbeiBusy = false;
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, "签到失败", 2500);
                        return;
                    }
                    apply(result->snapshot);
                    refreshAt = Clock::now() + std::chrono::seconds(60);
                    if (result->ok) {
                        Notices::add(Notices::Kind::Done, result->claimed > 0 ? "签到成功，奖励已领取" : "签到成功",
                                     2500);
                    } else {
                        Notices::add(Notices::Kind::Failed,
                                     result->problem.empty() ? std::string("签到失败") : "签到失败：" + result->problem,
                                     3000);
                    }
                });
    }

    void musicSign() {
        if (musicBusy || autoBusy || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        musicBusy = true;
        int serial = generation;
        MusicApi::request<Outcome>(
                [](Api& client) -> MusicApi::Result<Outcome> {
                    Outcome out;
                    out.musicTried = true;
                    bool ok = punch(client, out.song, out.problem);
                    out.snapshot = fetch(client);
                    out.musicOk = ok && punched(out.snapshot);
                    return out;
                },
                [serial](MusicApi::Result<Outcome> result) {
                    if (serial != generation) {
                        return;
                    }
                    musicBusy = false;
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, "打卡失败", 2500);
                        return;
                    }
                    apply(result->snapshot);
                    refreshAt = Clock::now() + std::chrono::seconds(60);
                    if (result->musicOk) {
                        Notices::add(Notices::Kind::Done,
                                     result->song.empty() ? std::string("打卡成功")
                                                          : "打卡成功，今日歌曲：" + result->song,
                                     3000);
                    } else {
                        Notices::add(Notices::Kind::Failed,
                                     result->problem.empty() ? std::string("打卡失败") : "打卡失败：" + result->problem,
                                     3000);
                    }
                });
    }

    bool autoEnabled() {
        return Json::boolean(Config::data(), AUTO);
    }

    void setAuto(bool on) {
        Config::data()[AUTO] = on;
        Config::save();
        pollAt = {};
    }

    void poll() {
        Clock::time_point now = Clock::now();
        if (now < pollAt) {
            return;
        }
        pollAt = now + std::chrono::seconds(30);
        if (!autoEnabled() || autoBusy || yunbeiBusy || musicBusy || !Account::signedIn() || !MusicApi::ready()) {
            return;
        }
        std::string day = today();
        if (day.empty() ||
            Json::text(Config::data(), AUTO_DONE) == std::to_string(Account::profile().userId) + ":" + day) {
            return;
        }
        autoBusy = true;
        int serial = generation;
        MusicApi::request<Outcome>(
                [](Api& client) -> MusicApi::Result<Outcome> {
                    Outcome out;
                    auto calendar = client.get_sign_calendar();
                    if (calendar && !signedOn(calendar->sign_str, calendar->now)) {
                        out.tried = true;
                        auto signed_ = client.yunbei_sign();
                        out.ok = signed_ && *signed_;
                    }
                    if (calendar) {
                        out.claimed = claimEligible(client);
                    }
                    auto music = client.get_music_sign_status(0);
                    if (music && !musicDone(*music)) {
                        out.musicTried = true;
                        out.musicOk = punch(client, out.song, out.problem);
                    }
                    out.complete = (bool) calendar && (!out.tried || out.ok);
                    out.snapshot = fetch(client);
                    out.musicOk = out.musicOk && punched(out.snapshot);
                    return out;
                },
                [serial](MusicApi::Result<Outcome> result) {
                    if (serial != generation) {
                        return;
                    }
                    autoBusy = false;
                    if (!result) {
                        pollAt = Clock::now() + std::chrono::minutes(10);
                        return;
                    }
                    apply(result->snapshot);
                    if (result->complete) {
                        markAutoDone();
                    } else {
                        pollAt = Clock::now() + std::chrono::minutes(10);
                    }
                    if (result->ok || result->musicOk) {
                        Notices::add(Notices::Kind::Done, "已自动签到", 2500);
                    }
                });
    }

    void clear() {
        ++generation;
        current = {};
        fetching = false;
        yunbeiBusy = false;
        musicBusy = false;
        autoBusy = false;
        refreshAt = {};
        pollAt = {};
    }
}
