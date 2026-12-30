#pragma once

#include "app/system/AsyncTasks.h"

#include <core/base/error.hpp>
#include <core/client/client.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <utility>

namespace MusicApi {

    enum class Channel { Xeapi, Eapi, Weapi };

    using Client = b_music_base_ncm::CloudMusicClient;
    template <class T>
    using Result = b_music_base_ncm::Result<T>;
    using Work = std::function<AsyncTasks::Continuation(Client&, std::stop_token)>;

    void start();
    void poll();
    void stop();
    bool ready();
    Client& client();
    void setClient(std::shared_ptr<Client> client);
    Channel channel();
    void setChannel(Channel value);
    std::uint64_t sessionId();
    void post(Work work, AsyncTasks::Failure fail);
    bool hasSession();
    std::string describe(const b_music_base_ncm::Error& error);
    void saveSession();
    bool saveSessionAs(const std::string& name);
    std::shared_ptr<Client> loadSession(const std::string& name);
    void endSession(bool logout);

    template <class T>
    void request(std::function<Result<T>(Client&)> call, std::function<void(Result<T>)> done) {
        auto finish = std::make_shared<std::function<void(Result<T>)>>(std::move(done));
        post(
                [call = std::move(call), finish](Client& client, std::stop_token stop) -> AsyncTasks::Continuation {
                    auto result = std::make_shared<Result<T>>(call(client));
                    if (stop.stop_requested()) {
                        return nullptr;
                    }
                    return [finish, result]() { (*finish)(std::move(*result)); };
                },
                [finish](const std::string& message) -> AsyncTasks::Continuation {
                    return [finish, message]() {
                        (*finish)(Result<T>(
                                b_music_base_ncm::make_error(b_music_base_ncm::Errc::ApiError, message, "MusicApi")));
                    };
                });
    }
}
