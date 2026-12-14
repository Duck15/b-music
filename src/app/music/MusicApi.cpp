#include "app/music/MusicApi.h"
#include "app/music/Account.h"
#include "app/system/Store.h"

#include <optional>

namespace MusicApi {

    namespace {
        const char* const SESSION = "Session";

        std::unique_ptr<Client> instance;
        std::unique_ptr<AsyncTasks> tasks;
        thread_local std::int64_t requestUser = -1;

        struct RequestScope {
            std::int64_t previous;

            explicit RequestScope(std::int64_t user) : previous(std::exchange(requestUser, user)) {}

            ~RequestScope() {
                requestUser = previous;
            }
        };

        void restoreSession() {
            std::optional<std::string> sealed = Store::load(SESSION);
            if (!sealed) {
                return;
            }
            std::optional<std::string> json = Store::unprotect(*sealed);
            if (!json || !instance->cookies().import_session_json(*json)) {
                Store::remove(SESSION);
            }
        }
    }

    void start() {
        if (instance) {
            return;
        }
        instance = std::make_unique<Client>(b_music_base_ncm::ClientConfig{});
        tasks = std::make_unique<AsyncTasks>();
        restoreSession();
    }

    void poll() {
        if (tasks) {
            tasks->poll();
        }
    }

    void stop() {
        if (tasks) {
            tasks->stop();
            tasks.reset();
        }
        instance.reset();
    }

    bool ready() {
        return instance != nullptr;
    }

    Client& client() {
        return *instance;
    }

    std::int64_t requestUserId() {
        return requestUser;
    }

    void post(Work work, AsyncTasks::Failure fail) {
        if (!instance || !tasks || !work) {
            return;
        }
        Client* target = instance.get();
        std::int64_t user = Account::restoring() ? -1 : Account::profile().userId;
        tasks->run(
                [target, user, work = std::move(work)](std::stop_token stop) -> AsyncTasks::Continuation {
                    RequestScope scope(user);
                    auto next = work(*target, stop);
                    if (!next) {
                        return nullptr;
                    }
                    return [user, next = std::move(next)] {
                        RequestScope scope(user);
                        next();
                    };
                },
                std::move(fail));
    }

    bool hasSession() {
        return instance && instance->cookies().cookie_value("MUSIC_U").has_value();
    }

    std::string describe(const b_music_base_ncm::Error& error) {
        switch (error.code) {
            case b_music_base_ncm::Errc::NetworkFailure: return "网络连接失败，请检查网络后重试";
            case b_music_base_ncm::Errc::HttpStatusError: return "服务器暂时无法访问，请稍后重试";
            default: return "请求失败，请稍后重试";
        }
    }

    void saveSession() {
        if (!hasSession()) {
            return;
        }
        if (std::optional<std::string> sealed = Store::protect(instance->cookies().export_session_json())) {
            Store::save(SESSION, *sealed, false);
        }
    }

    void endSession(bool logout) {
        Store::remove(SESSION);
        post(
                [logout](Client& client, std::stop_token) -> AsyncTasks::Continuation {
                    if (logout) {
                        (void) client.logout();
                    }
                    client.cookies().clear();
                    client.cookies().init_defaults();
                    return nullptr;
                },
                nullptr);
    }
}
