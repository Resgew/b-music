#include "app/music/MusicApi.h"
#include "app/system/Store.h"

#include <optional>

namespace MusicApi {

    namespace {
        const char* const SESSION = "Session";

        std::shared_ptr<Client> instance;
        std::unique_ptr<AsyncTasks> tasks;
        std::uint64_t generation = 0;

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
        setClient(std::make_shared<Client>());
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

    void setClient(std::shared_ptr<Client> client) {
        instance = std::move(client);
        ++generation;
    }

    std::uint64_t sessionId() {
        return generation;
    }

    void post(Work work, AsyncTasks::Failure fail) {
        if (!instance || !tasks || !work) {
            return;
        }
        tasks->run([target = instance, work = std::move(work)](std::stop_token stop) { return work(*target, stop); },
                   std::move(fail));
    }

    bool hasSession() {
        auto value = instance ? instance->cookies().cookie_value("MUSIC_U") : std::nullopt;
        return value && !value->empty();
    }

    std::string describe(const b_music_base_ncm::Error& error) {
        switch (error.code) {
            case b_music_base_ncm::Errc::NetworkFailure: return "网络连接失败，请检查网络后重试";
            case b_music_base_ncm::Errc::HttpStatusError: return "服务器暂时无法访问，请稍后重试";
            default: return "请求失败，请稍后重试";
        }
    }

    void saveSession() {
        saveSessionAs(SESSION);
    }

    bool saveSessionAs(const std::string& name) {
        if (!hasSession()) {
            return false;
        }
        if (std::optional<std::string> sealed = Store::protect(instance->cookies().export_session_json())) {
            return Store::save(name, *sealed, false);
        }
        return false;
    }

    bool switchSession(const std::string& name) {
        auto sealed = Store::load(name);
        auto json = sealed ? Store::unprotect(*sealed) : std::nullopt;
        auto next = std::make_shared<Client>();
        if (!json || !next->cookies().import_session_json(*json)) {
            return false;
        }
        auto value = next->cookies().cookie_value("MUSIC_U");
        if (!value || value->empty()) {
            return false;
        }
        setClient(std::move(next));
        saveSession();
        return true;
    }

    void endSession(bool logout) {
        Store::remove(SESSION);
        auto previous = instance;
        setClient(std::make_shared<Client>());
        if (logout && previous && tasks) {
            tasks->run(
                    [previous](std::stop_token) -> AsyncTasks::Continuation {
                        (void) previous->logout();
                        return nullptr;
                    },
                    nullptr);
        }
    }
}
