#include "app/music/MusicApi.h"
#include "app/system/Config.h"
#include "app/system/ProxyHttp.h"
#include "app/system/Store.h"

#include <core/network/device_info.hpp>
#include <nlohmann/json.hpp>

#include <optional>
#include <string_view>

namespace MusicApi {

    namespace {
        const char* const SESSION = "Session";
        const char* const DEVICE = "Device";

        std::shared_ptr<Client> instance;
        std::unique_ptr<AsyncTasks> tasks;
        std::uint64_t generation = 0;

        b_music_base_ncm::EncryptionMode encryptionOf(Channel value) {
            switch (value) {
                case Channel::Eapi: return b_music_base_ncm::EncryptionMode::Eapi;
                case Channel::Weapi: return b_music_base_ncm::EncryptionMode::Weapi;
                case Channel::Xeapi:
                default: return b_music_base_ncm::EncryptionMode::Xeapi;
            }
        }

        const char* channelKey(Channel value) {
            switch (value) {
                case Channel::Eapi: return "eapi";
                case Channel::Weapi: return "weapi";
                case Channel::Xeapi:
                default: return "xeapi";
            }
        }

        Channel parseChannel(std::string_view key) {
            if (key == "eapi") {
                return Channel::Eapi;
            }
            if (key == "weapi") {
                return Channel::Weapi;
            }
            return Channel::Xeapi;
        }

        void applyClientOptions(Client& client) {
            client.set_default_crypto(encryptionOf(channel()));
            ProxyHttp::OverrideMode mode = ProxyHttp::overrideMode();
            if (mode == ProxyHttp::OverrideMode::None) {
                return;
            }
            auto cfg = client.http().config();
            if (mode == ProxyHttp::OverrideMode::Direct) {
                cfg.disable_proxy = true;
                cfg.proxy_url.clear();
            } else if (mode == ProxyHttp::OverrideMode::Custom) {
                cfg.disable_proxy = false;
                cfg.proxy_url = ProxyHttp::overrideUrl();
            }
            client.http().set_config(std::move(cfg));
        }

        void restoreDevice() {
            std::optional<std::string> sealed = Store::load(DEVICE);
            std::optional<std::string> text = sealed ? Store::unprotect(*sealed) : std::nullopt;
            if (text) {
                nlohmann::json saved = nlohmann::json::parse(*text, nullptr, false);
                auto read = [&saved](const char* key) {
                    auto found = saved.find(key);
                    return found != saved.end() && found->is_string() ? found->get<std::string>() : std::string();
                };
                std::string id = read("deviceId");
                std::string sign = read("clientSign");
                if (!id.empty() && !sign.empty()) {
                    b_music_base_ncm::set_local_device_identity(std::move(id), std::move(sign));
                    return;
                }
            }
            const b_music_base_ncm::LocalDeviceInfo& info = b_music_base_ncm::local_device_info();
            nlohmann::json fresh = {{"deviceId", info.device_id}, {"clientSign", info.client_sign}};
            if (std::optional<std::string> next = Store::protect(fresh.dump())) {
                Store::save(DEVICE, *next, false);
            }
        }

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
        restoreDevice();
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
        if (client != nullptr) {
            applyClientOptions(*client);
        }
        instance = std::move(client);
        ++generation;
    }

    Channel channel() {
        return parseChannel(Config::data().value("apiChannel", std::string("xeapi")));
    }

    void setChannel(Channel value) {
        Config::data()["apiChannel"] = channelKey(value);
        Config::save();
        if (instance != nullptr) {
            instance->set_default_crypto(encryptionOf(value));
            instance->http().clear_xeapi_session();
        }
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

    std::shared_ptr<Client> loadSession(const std::string& name) {
        auto sealed = Store::load(name);
        auto json = sealed ? Store::unprotect(*sealed) : std::nullopt;
        auto next = std::make_shared<Client>();
        applyClientOptions(*next);
        if (!json || !next->cookies().import_session_json(*json)) {
            return nullptr;
        }
        auto value = next->cookies().cookie_value("MUSIC_U");
        if (!value || value->empty()) {
            return nullptr;
        }
        return next;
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
