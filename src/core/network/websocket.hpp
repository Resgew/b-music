#pragma once

#include <core/base/error.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace b_music_base_ncm {

struct HttpConfig;

class WebSocket {
public:
  WebSocket() = default;
  ~WebSocket();

  WebSocket(const WebSocket &) = delete;
  WebSocket &operator=(const WebSocket &) = delete;

  Result<void> connect(std::string_view host, int port, std::string_view path,
                       long timeout_ms = 10000,
                       std::string_view user_agent = {},
                       const HttpConfig *http_config = nullptr);
  Result<void> send_text(std::string_view text);
  Result<std::optional<std::string>> receive(long timeout_ms);
  void close();
  [[nodiscard]] bool is_open() const noexcept { return handle_ != nullptr; }

private:
  Result<void> send_raw(std::string_view bytes);
  Result<void> send_frame(std::uint8_t opcode, std::string_view payload);
  Result<bool> wait(bool readable, long timeout_ms);
  Result<std::optional<std::string>> take_frame();
  void release();

  void *handle_ = nullptr;
  std::string inbox_;
  std::string fragments_;
  bool fragmenting_ = false;
};

}
