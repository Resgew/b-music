#include <core/crypto/crypto.hpp>
#include <core/network/ca_bundle.hpp>
#include <core/network/http.hpp>
#include <core/network/websocket.hpp>

#include <curl/curl.h>

#ifndef _WIN32
#include <sys/select.h>
#endif

#include <array>
#include <chrono>
#include <cstddef>
#include <utility>

namespace b_music_base_ncm {

namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t MAX_FRAME = 16u * 1024u * 1024u;

CURL *easy(void *handle) { return static_cast<CURL *>(handle); }

long remaining(Clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                        deadline - Clock::now())
                        .count();
  return left > 0 ? static_cast<long>(left) : 0;
}

Error failure(std::string message) {
  return make_error(Errc::NetworkFailure, std::move(message), "websocket");
}

std::uint8_t byte_at(const std::string &data, std::size_t index) {
  return static_cast<std::uint8_t>(data[index]);
}

}

WebSocket::~WebSocket() { release(); }

Result<void> WebSocket::connect(std::string_view host, int port,
                                std::string_view path, long timeout_ms,
                                std::string_view user_agent,
                                const HttpConfig *http_config) {
  release();
  CURL *curl = curl_easy_init();
  if (curl == nullptr) {
    return failure("curl init failed");
  }
  handle_ = curl;
  apply_system_ca(curl);
  const std::string authority = std::string(host) + ":" + std::to_string(port);
  const std::string url = "https://" + authority + "/";
  if (http_config != nullptr) {
    apply_http_config_to_curl(curl, *http_config, url);
  } else {
    apply_global_proxy_to_curl(curl);
  }
  const long effective_timeout =
      timeout_ms > 0
          ? timeout_ms
          : (http_config != nullptr && http_config->connect_timeout_ms > 0
                 ? http_config->connect_timeout_ms
                 : 10000L);
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 1L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, effective_timeout);
  const CURLcode performed = curl_easy_perform(curl);
  if (performed != CURLE_OK) {
    release();
    return failure(curl_easy_strerror(performed));
  }

  const std::string resolved_ua =
      user_agent.empty() ? HttpClient::choose_user_agent(
                               UserAgentType::Pc,
                               http_config != nullptr
                                   ? std::string_view(http_config->app_ver_full)
                                   : kDefaultAppVerFull)
                         : std::string(user_agent);
  const auto key = crypto::base64_encode(crypto::random_bytes(16));
  std::string request = "GET " + std::string(path) + " HTTP/1.1\r\n";
  request += "Host: " + authority + "\r\n";
  request += "Upgrade: websocket\r\n";
  request += "Connection: Upgrade\r\n";
  request += "Sec-WebSocket-Key: " + key + "\r\n";
  request += "Sec-WebSocket-Version: 13\r\n";
  request += "Origin: https://music.163.com\r\n";
  request += "User-Agent: " + resolved_ua + "\r\n\r\n";
  auto sent = send_raw(request);
  if (!sent) {
    release();
    return sent.error();
  }

  const auto deadline =
      Clock::now() + std::chrono::milliseconds(effective_timeout);
  std::string head;
  for (;;) {
    const auto end = head.find("\r\n\r\n");
    if (end != std::string::npos) {
      inbox_ = head.substr(end + 4);
      head.resize(end);
      break;
    }
    if (head.size() > 16384) {
      release();
      return failure("handshake too large");
    }
    std::array<char, 4096> chunk{};
    std::size_t got = 0;
    const CURLcode received =
        curl_easy_recv(curl, chunk.data(), chunk.size(), &got);
    if (received == CURLE_AGAIN) {
      const long left = remaining(deadline);
      if (left == 0) {
        release();
        return failure("handshake timeout");
      }
      auto ready = wait(true, left);
      if (!ready) {
        release();
        return ready.error();
      }
      continue;
    }
    if (received != CURLE_OK || got == 0) {
      release();
      return failure("handshake failed");
    }
    head.append(chunk.data(), got);
  }
  if (head.rfind("HTTP/1.1 101", 0) != 0) {
    release();
    return failure("upgrade rejected");
  }
  return {};
}

Result<void> WebSocket::send_text(std::string_view text) {
  return send_frame(0x1, text);
}

Result<std::optional<std::string>> WebSocket::receive(long timeout_ms) {
  if (handle_ == nullptr) {
    return failure("not connected");
  }
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  for (;;) {
    auto frame = take_frame();
    if (!frame) {
      return frame.error();
    }
    if (frame->has_value()) {
      return std::move(*frame);
    }
    std::array<char, 16384> chunk{};
    std::size_t got = 0;
    const CURLcode received =
        curl_easy_recv(easy(handle_), chunk.data(), chunk.size(), &got);
    if (received == CURLE_OK) {
      if (got == 0) {
        return failure("connection closed");
      }
      inbox_.append(chunk.data(), got);
      continue;
    }
    if (received != CURLE_AGAIN) {
      return failure(curl_easy_strerror(received));
    }
    const long left = remaining(deadline);
    if (left == 0) {
      return std::optional<std::string>{};
    }
    auto ready = wait(true, left);
    if (!ready) {
      return ready.error();
    }
  }
}

void WebSocket::close() {
  if (handle_ != nullptr) {
    const std::string reason{"\x03\xe8", 2};
    (void)send_frame(0x8, reason);
  }
  release();
}

void WebSocket::release() {
  if (handle_ != nullptr) {
    curl_easy_cleanup(easy(handle_));
    handle_ = nullptr;
  }
  inbox_.clear();
  fragments_.clear();
  fragmenting_ = false;
}

Result<void> WebSocket::send_raw(std::string_view bytes) {
  if (handle_ == nullptr) {
    return failure("not connected");
  }
  const auto deadline = Clock::now() + std::chrono::seconds(10);
  std::size_t offset = 0;
  while (offset < bytes.size()) {
    std::size_t sent = 0;
    const CURLcode result = curl_easy_send(easy(handle_), bytes.data() + offset,
                                           bytes.size() - offset, &sent);
    if (result == CURLE_AGAIN) {
      const long left = remaining(deadline);
      if (left == 0) {
        return failure("send timeout");
      }
      auto ready = wait(false, left);
      if (!ready) {
        return ready.error();
      }
      continue;
    }
    if (result != CURLE_OK) {
      return failure(curl_easy_strerror(result));
    }
    offset += sent;
  }
  return {};
}

Result<void> WebSocket::send_frame(std::uint8_t opcode,
                                   std::string_view payload) {
  const std::size_t size = payload.size();
  std::string frame;
  frame.reserve(size + 14);
  frame.push_back(static_cast<char>(0x80 | opcode));
  if (size < 126) {
    frame.push_back(static_cast<char>(0x80 | size));
  } else if (size <= 0xFFFF) {
    frame.push_back(static_cast<char>(0x80 | 126));
    frame.push_back(static_cast<char>((size >> 8) & 0xFF));
    frame.push_back(static_cast<char>(size & 0xFF));
  } else {
    frame.push_back(static_cast<char>(0x80 | 127));
    const auto wide = static_cast<std::uint64_t>(size);
    for (int shift = 56; shift >= 0; shift -= 8) {
      frame.push_back(static_cast<char>((wide >> shift) & 0xFF));
    }
  }
  auto mask = crypto::random_bytes(4);
  mask.resize(4, 0);
  for (std::uint8_t value : mask) {
    frame.push_back(static_cast<char>(value));
  }
  for (std::size_t i = 0; i < size; ++i) {
    frame.push_back(
        static_cast<char>(static_cast<std::uint8_t>(payload[i]) ^ mask[i % 4]));
  }
  return send_raw(frame);
}

Result<bool> WebSocket::wait(bool readable, long timeout_ms) {
  curl_socket_t sock = CURL_SOCKET_BAD;
  if (curl_easy_getinfo(easy(handle_), CURLINFO_ACTIVESOCKET, &sock) !=
          CURLE_OK ||
      sock == CURL_SOCKET_BAD) {
    return failure("socket lost");
  }
  fd_set ready;
  fd_set broken;
  FD_ZERO(&ready);
  FD_ZERO(&broken);
  FD_SET(sock, &ready);
  FD_SET(sock, &broken);
  timeval limit{};
  limit.tv_sec = static_cast<decltype(limit.tv_sec)>(timeout_ms / 1000);
  limit.tv_usec =
      static_cast<decltype(limit.tv_usec)>((timeout_ms % 1000) * 1000);
  const int count =
      select(static_cast<int>(sock) + 1, readable ? &ready : nullptr,
             readable ? nullptr : &ready, &broken, &limit);
  if (count < 0) {
    return failure("select failed");
  }
  return count > 0;
}

Result<std::optional<std::string>> WebSocket::take_frame() {
  for (;;) {
    if (inbox_.size() < 2) {
      return std::optional<std::string>{};
    }
    const std::uint8_t first = byte_at(inbox_, 0);
    const std::uint8_t second = byte_at(inbox_, 1);
    const bool fin = (first & 0x80) != 0;
    const std::uint8_t opcode = first & 0x0F;
    const bool masked = (second & 0x80) != 0;
    std::uint64_t length = second & 0x7F;
    std::size_t offset = 2;
    if (length == 126) {
      if (inbox_.size() < 4) {
        return std::optional<std::string>{};
      }
      length = (static_cast<std::uint64_t>(byte_at(inbox_, 2)) << 8) |
               byte_at(inbox_, 3);
      offset = 4;
    } else if (length == 127) {
      if (inbox_.size() < 10) {
        return std::optional<std::string>{};
      }
      length = 0;
      for (std::size_t i = 0; i < 8; ++i) {
        length = (length << 8) | byte_at(inbox_, 2 + i);
      }
      offset = 10;
    }
    std::array<std::uint8_t, 4> key{};
    if (masked) {
      if (inbox_.size() < offset + 4) {
        return std::optional<std::string>{};
      }
      for (std::size_t i = 0; i < 4; ++i) {
        key[i] = byte_at(inbox_, offset + i);
      }
      offset += 4;
    }
    if (length > MAX_FRAME) {
      return failure("frame too large");
    }
    const auto size = static_cast<std::size_t>(length);
    if (inbox_.size() < offset + size) {
      return std::optional<std::string>{};
    }
    std::string payload = inbox_.substr(offset, size);
    inbox_.erase(0, offset + size);
    if (masked) {
      for (std::size_t i = 0; i < payload.size(); ++i) {
        payload[i] = static_cast<char>(static_cast<std::uint8_t>(payload[i]) ^
                                       key[i % 4]);
      }
    }
    switch (opcode) {
    case 0x0:
      if (!fragmenting_) {
        continue;
      }
      fragments_ += payload;
      if (fin) {
        fragmenting_ = false;
        std::string whole = std::move(fragments_);
        fragments_.clear();
        return std::optional<std::string>{std::move(whole)};
      }
      continue;
    case 0x1:
    case 0x2:
      if (fin) {
        return std::optional<std::string>{std::move(payload)};
      }
      fragmenting_ = true;
      fragments_ = std::move(payload);
      continue;
    case 0x8:
      (void)send_frame(0x8, payload.substr(0, 2));
      return failure("closed by server");
    case 0x9: {
      auto answered = send_frame(0xA, payload);
      if (!answered) {
        return answered.error();
      }
      continue;
    }
    default:
      continue;
    }
  }
}

}
