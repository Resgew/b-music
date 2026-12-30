#include <core/client/json_helpers.hpp>
#include <core/crypto/crypto.hpp>
#include <core/im/nim_chatroom.hpp>
#include <core/network/device_info.hpp>
#include <core/network/http.hpp>
#include <core/network/websocket.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <string_view>
#include <utility>
#include <vector>

namespace b_music_base_ncm {

namespace {

using detail::j_i64;
using detail::j_int;
using detail::j_str;
using Clock = std::chrono::steady_clock;
using Shared = NimChatroom::Shared;

constexpr std::string_view LBS_URL = "https://lbs.netease.im/lbs/webconf.jsp";
constexpr std::string_view DEFAULT_LINK = "weblink.netease.im:443";
constexpr std::string_view FRAME_MARK = "\xEF\xBF\xBD";
constexpr long HEARTBEAT_MS = 30000;
constexpr long IDLE_LIMIT_MS = 100000;
constexpr long REPLY_MS = 10000;

Error nim_error(std::string message, int status = 0) {
  return make_error(Errc::NetworkFailure, std::move(message), "nim", status);
}

Error nim_rejected(std::string message, int status) {
  return make_error(Errc::ApiError, std::move(message), "nim", status);
}

bool success_code(int code) {
  return code == 200 || code == 406 || code == 808 || code == 810;
}

long long elapsed_ms(Clock::time_point since) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() -
                                                               since)
      .count();
}

std::string random_hex(std::size_t bytes) {
  return crypto::hex_encode(crypto::random_bytes(bytes));
}

std::string packet(int sid, int cid, int ser,
                   const nlohmann::json &query = nlohmann::json()) {
  nlohmann::json body;
  body["SID"] = sid;
  body["CID"] = cid;
  body["SER"] = ser;
  if (!query.is_null()) {
    body["Q"] = query;
  }
  return "3:::" + body.dump();
}

nlohmann::json typed(std::string_view type, nlohmann::json value) {
  nlohmann::json item;
  item["t"] = std::string(type);
  item["v"] = std::move(value);
  return item;
}

std::vector<std::string> split_frames(const std::string &text) {
  std::vector<std::string> out;
  if (text.rfind(FRAME_MARK, 0) != 0) {
    out.push_back(text);
    return out;
  }
  std::vector<std::string> parts;
  std::size_t start = FRAME_MARK.size();
  for (;;) {
    const auto next = text.find(FRAME_MARK, start);
    if (next == std::string::npos) {
      parts.push_back(text.substr(start));
      break;
    }
    parts.push_back(text.substr(start, next - start));
    start = next + FRAME_MARK.size();
  }
  for (std::size_t i = 1; i < parts.size(); i += 2) {
    out.push_back(parts[i]);
  }
  return out;
}

nlohmann::json im_login(const Shared &shared, const std::string &session) {
  nlohmann::json login;
  login["3"] = 16;
  login["4"] = shared.os_ver;
  login["6"] = "92120";
  login["8"] = 1;
  login["9"] = 1;
  login["13"] = shared.device_id;
  login["18"] = shared.credentials.app_key;
  login["19"] = shared.credentials.account;
  login["24"] = "Chrome 120.0.0.0";
  login["26"] = session;
  login["38"] = "";
  login["40"] = "9.21.20";
  login["41"] = 100;
  login["42"] = shared.user_agent;
  login["44"] = "BROWSER";
  login["112"] = 0;
  login["1000"] = shared.credentials.token;
  return login;
}

bool stopping(const std::stop_token &stop) { return stop.stop_requested(); }

void remember_error(Shared &shared, const Error &error) {
  std::lock_guard lock(shared.mutex);
  shared.last_error = error.message;
}

Result<std::vector<std::string>> lbs_links(const Shared &shared) {
  HttpClient http(shared.http_config);
  std::string url = std::string(LBS_URL);
  url += "?id=" + shared.credentials.account;
  url += "&sv=92120&pv=1&networkType=0&hostEnv=BROWSER&k=";
  url += shared.credentials.app_key;
  std::vector<std::string> links;
  const std::vector<std::pair<std::string, std::string>> hdrs = {
      {"User-Agent", shared.user_agent}};
  auto response = http.raw_request(HttpMethod::Get, url, {}, hdrs);
  if (response && response->status_code == 200) {
    const auto doc = nlohmann::json::parse(response->body, nullptr, false);
    if (!doc.is_discarded() && doc.contains("common") &&
        doc["common"].is_object()) {
      const auto &common = doc["common"];
      if (common.contains("link") && common["link"].is_array()) {
        for (const auto &item : common["link"]) {
          if (item.is_string()) {
            links.insert(links.begin(), item.get<std::string>());
          }
        }
      }
      if (common.contains("link.default") &&
          common["link.default"].is_array()) {
        for (const auto &item : common["link.default"]) {
          if (item.is_string()) {
            links.push_back(item.get<std::string>());
          }
        }
      }
    }
  }
  links.emplace_back(DEFAULT_LINK);
  std::vector<std::string> unique;
  for (auto &link : links) {
    if (std::find(unique.begin(), unique.end(), link) == unique.end()) {
      unique.push_back(std::move(link));
    }
  }
  return unique;
}

Result<void> open_link(const Shared &shared, WebSocket &socket,
                       const std::string &link, const std::stop_token &stop) {
  std::string host = link;
  int port = 443;
  if (host.rfind("https://", 0) == 0) {
    host = host.substr(8);
  }
  const auto colon = host.rfind(':');
  if (colon != std::string::npos) {
    port = std::atoi(host.c_str() + colon + 1);
    host.resize(colon);
  }
  if (host.empty() || port <= 0) {
    return nim_error("bad link");
  }
  HttpClient http(shared.http_config);
  const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
  const std::string url = "https://" + host + ":" + std::to_string(port) +
                          "/socket.io/1/?t=" + std::to_string(stamp);
  const std::vector<std::pair<std::string, std::string>> hdrs = {
      {"User-Agent", shared.user_agent}};
  BMN_TRY_ASSIGN(const auto handshake,
                 http.raw_request(HttpMethod::Get, url, {}, hdrs));
  if (handshake.status_code != 200) {
    return nim_error("handshake rejected", handshake.status_code);
  }
  const auto split = handshake.body.find(':');
  if (split == std::string::npos ||
      handshake.body.find("websocket") == std::string::npos) {
    return nim_error("handshake unsupported");
  }
  const std::string sid = handshake.body.substr(0, split);
  const long ws_timeout = shared.http_config.connect_timeout_ms > 0
                              ? shared.http_config.connect_timeout_ms
                              : 10000L;
  BMN_TRY(socket.connect(host, port, "/socket.io/1/websocket/" + sid,
                         ws_timeout, shared.user_agent, &shared.http_config));
  const auto started = Clock::now();
  while (elapsed_ms(started) < REPLY_MS) {
    if (stopping(stop)) {
      return nim_error("stopped");
    }
    BMN_TRY_ASSIGN(const auto frame, socket.receive(500));
    if (!frame) {
      continue;
    }
    for (const auto &item : split_frames(*frame)) {
      if (item.rfind("1::", 0) == 0) {
        return {};
      }
      if (item.rfind("0::", 0) == 0 || item.rfind("7:", 0) == 0) {
        return nim_error("link refused");
      }
    }
  }
  return nim_error("link timeout");
}

Result<nlohmann::json> await_reply(WebSocket &socket, int sid, int cid,
                                   const std::stop_token &stop) {
  const auto started = Clock::now();
  while (elapsed_ms(started) < REPLY_MS) {
    if (stopping(stop)) {
      return nim_error("stopped");
    }
    BMN_TRY_ASSIGN(const auto frame, socket.receive(500));
    if (!frame) {
      continue;
    }
    for (const auto &item : split_frames(*frame)) {
      if (item.rfind("2::", 0) == 0) {
        BMN_TRY(socket.send_text("2::"));
        continue;
      }
      if (item.rfind("0::", 0) == 0) {
        return nim_error("link closed");
      }
      if (item.rfind("3:::", 0) != 0) {
        continue;
      }
      auto doc = nlohmann::json::parse(item.substr(4), nullptr, false);
      if (doc.is_discarded()) {
        continue;
      }
      if (j_int(doc, "sid", -1) == sid && j_int(doc, "cid", -1) == cid) {
        return doc;
      }
    }
  }
  return nim_error("reply timeout");
}

Result<std::vector<std::string>>
chatroom_addresses(Shared &shared, const std::stop_token &stop) {
  BMN_TRY_ASSIGN(const auto links, lbs_links(shared));
  Error last = nim_error("no link");
  std::size_t tried = 0;
  for (const auto &link : links) {
    if (stopping(stop) || tried++ >= 4) {
      break;
    }
    WebSocket socket;
    auto opened = open_link(shared, socket, link, stop);
    if (!opened) {
      last = opened.error();
      continue;
    }
    const std::string session = random_hex(16);
    nlohmann::json query = nlohmann::json::array();
    query.push_back(typed("Property", im_login(shared, session)));
    auto sent = socket.send_text(packet(2, 3, 1, query));
    if (!sent) {
      last = sent.error();
      continue;
    }
    auto login = await_reply(socket, 2, 3, stop);
    if (!login) {
      last = login.error();
      continue;
    }
    const int code = j_int(*login, "code", -1);
    if (!success_code(code)) {
      if (code == 302 || code == 403 || code == 422) {
        socket.close();
        return nim_rejected("im login rejected", code);
      }
      last = nim_error("im login failed", code);
      continue;
    }
    char *end = nullptr;
    const std::int64_t room =
        std::strtoll(shared.chatroom_id.c_str(), &end, 10);
    if (room <= 0 || end == shared.chatroom_id.c_str()) {
      socket.close();
      return nim_rejected("bad chatroom", 414);
    }
    nlohmann::json ask = nlohmann::json::array();
    ask.push_back(typed("Long", room));
    ask.push_back(typed("Bool", false));
    ask.push_back(typed("Int", 0));
    sent = socket.send_text(packet(13, 1, 2, ask));
    if (!sent) {
      last = sent.error();
      continue;
    }
    auto reply = await_reply(socket, 13, 1, stop);
    (void)socket.send_text("0::");
    socket.close();
    if (!reply) {
      last = reply.error();
      continue;
    }
    const int status = j_int(*reply, "code", -1);
    if (!success_code(status)) {
      return nim_rejected("chatroom unavailable", status);
    }
    std::vector<std::string> addresses;
    const auto &result = (*reply)["r"];
    if (result.is_array() && !result.empty() && result[0].is_array()) {
      for (const auto &item : result[0]) {
        if (item.is_string()) {
          addresses.push_back(item.get<std::string>());
        }
      }
    }
    if (addresses.empty()) {
      return nim_error("no chatroom address");
    }
    return addresses;
  }
  return last;
}

void deliver(Shared &shared, WebSocket &socket, const nlohmann::json &msg,
             std::deque<std::string> &seen, int &ser,
             const std::stop_token &stop) {
  if (!msg.is_object()) {
    return;
  }
  const std::string id = j_str(msg, "1");
  if (j_str(msg, "38") == "1" && !id.empty()) {
    nlohmann::json tag;
    tag["1"] = id;
    tag["2"] = shared.chatroom_id;
    nlohmann::json query = nlohmann::json::array();
    query.push_back(typed("Property", tag));
    (void)socket.send_text(packet(13, 35, ser++, query));
    if (ser > 32767) {
      ser = 1;
    }
  }
  if (!id.empty()) {
    if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
      return;
    }
    seen.push_back(id);
    if (seen.size() > 128) {
      seen.pop_front();
    }
  }
  if (stopping(stop) || !shared.handler) {
    return;
  }
  NimChatroomMessage message;
  message.type = j_int(msg, "2", 0);
  message.attach = j_str(msg, "3");
  message.text = j_str(msg, "13");
  message.from = j_str(msg, "21");
  message.time = j_i64(msg, "20", 0);
  shared.handler(std::move(message));
}

Result<void> chatroom_session(Shared &shared, const std::string &address,
                              const std::stop_token &stop, bool &joined) {
  WebSocket socket;
  BMN_TRY(open_link(shared, socket, address, stop));
  const std::string session = random_hex(16);
  nlohmann::json room_login;
  room_login["1"] = shared.credentials.app_key;
  room_login["2"] = shared.credentials.account;
  room_login["3"] = shared.device_id;
  room_login["5"] = shared.chatroom_id;
  room_login["8"] = 1;
  room_login["26"] = session;
  if (!shared.nickname.empty()) {
    room_login["20"] = shared.nickname;
  }
  nlohmann::json query = nlohmann::json::array();
  query.push_back(typed("Byte", 1));
  query.push_back(typed("Property", room_login));
  query.push_back(typed("Property", im_login(shared, session)));
  BMN_TRY(socket.send_text(packet(13, 2, 1, query)));
  BMN_TRY_ASSIGN(const auto login, await_reply(socket, 13, 2, stop));
  const int code = j_int(login, "code", -1);
  if (!success_code(code)) {
    socket.close();
    if (code == 302 || code == 403 || code == 404 || code == 13003) {
      return nim_rejected("chatroom login rejected", code);
    }
    return nim_error("chatroom login failed", code);
  }
  joined = true;
  shared.state = NimChatroomState::Connected;
  int ser = 2;
  std::deque<std::string> seen;
  auto heartbeat = Clock::now();
  auto activity = Clock::now();
  while (!stopping(stop)) {
    if (elapsed_ms(heartbeat) >= HEARTBEAT_MS) {
      BMN_TRY(socket.send_text(packet(1, 2, 0)));
      heartbeat = Clock::now();
    }
    if (elapsed_ms(activity) >= IDLE_LIMIT_MS) {
      socket.close();
      return nim_error("chatroom idle");
    }
    BMN_TRY_ASSIGN(const auto frame, socket.receive(500));
    if (!frame) {
      continue;
    }
    activity = Clock::now();
    for (const auto &item : split_frames(*frame)) {
      if (item.rfind("2::", 0) == 0) {
        BMN_TRY(socket.send_text("2::"));
        continue;
      }
      if (item.rfind("0::", 0) == 0) {
        socket.close();
        return nim_error("chatroom closed");
      }
      if (item.rfind("3:::", 0) != 0) {
        continue;
      }
      const auto doc = nlohmann::json::parse(item.substr(4), nullptr, false);
      if (doc.is_discarded()) {
        continue;
      }
      const int sid = j_int(doc, "sid", -1);
      const int cid = j_int(doc, "cid", -1);
      const auto &result =
          doc.contains("r") ? doc["r"] : nlohmann::json::array();
      if (sid == 13 && cid == 7 && result.is_array() && !result.empty()) {
        deliver(shared, socket, result[0], seen, ser, stop);
      } else if (sid == 4 && (cid == 10 || cid == 11) && result.is_array() &&
                 result.size() > 1 && result[1].is_object()) {
        const auto &wrapped = result[1];
        const auto header = wrapped.contains("headerPacket")
                                ? wrapped["headerPacket"]
                                : nlohmann::json::object();
        if (j_int(header, "sid", -1) == 13 && j_int(header, "cid", -1) == 7 &&
            wrapped.contains("body") && wrapped["body"].is_array() &&
            !wrapped["body"].empty()) {
          deliver(shared, socket, wrapped["body"][0], seen, ser, stop);
        }
      } else if (sid == 13 && cid == 3) {
        socket.close();
        return nim_rejected("chatroom kicked", 13003);
      }
    }
  }
  (void)socket.send_text(packet(13, 4, ser));
  (void)socket.send_text("0::");
  socket.close();
  return {};
}

void run(std::shared_ptr<Shared> shared, std::stop_token stop) {
  int failures = 0;
  while (!stopping(stop)) {
    shared->state = NimChatroomState::Connecting;
    bool joined = false;
    Result<void> outcome = nim_error("no address");
    auto addresses = chatroom_addresses(*shared, stop);
    if (!addresses) {
      outcome = addresses.error();
    } else {
      for (const auto &address : *addresses) {
        if (stopping(stop)) {
          break;
        }
        outcome = chatroom_session(*shared, address, stop, joined);
        if (outcome || joined || outcome.error().code == Errc::ApiError) {
          break;
        }
      }
    }
    if (stopping(stop)) {
      break;
    }
    if (!outcome) {
      remember_error(*shared, outcome.error());
      if (outcome.error().code == Errc::ApiError) {
        shared->state = NimChatroomState::Failed;
        return;
      }
    }
    failures = joined ? 1 : failures + 1;
    shared->state = NimChatroomState::Connecting;
    const long delay = std::min(30000L, 1000L << std::min(failures, 5));
    const auto waited = Clock::now();
    while (!stopping(stop) && elapsed_ms(waited) < delay) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
  shared->state = NimChatroomState::Idle;
}

}

NimChatroom::~NimChatroom() { stop(); }

void NimChatroom::start(NimCredentials credentials, std::string chatroom_id,
                        std::string nickname, MessageHandler handler,
                        HttpConfig http_config) {
  stop();
  auto shared = std::make_shared<Shared>();
  shared->credentials = std::move(credentials);
  shared->chatroom_id = std::move(chatroom_id);
  shared->nickname = std::move(nickname);
  shared->http_config = std::move(http_config);
  const auto &dev = local_device_info();
  const std::string &raw_dev_id = shared->http_config.device_id.empty()
                                      ? dev.device_id
                                      : shared->http_config.device_id;
  shared->device_id = raw_dev_id.empty()
                          ? random_hex(16)
                          : crypto::md5_hex("nim:" + raw_dev_id, false);
  shared->os_ver = shared->http_config.os_ver.empty()
                       ? dev.os_ver
                       : shared->http_config.os_ver;
  shared->user_agent = HttpClient::choose_user_agent(
      UserAgentType::Pc, shared->http_config.app_ver_full);
  shared->handler = std::move(handler);
  shared->state = NimChatroomState::Connecting;
  shared_ = shared;
  worker_ = std::jthread(
      [shared](std::stop_token stop) { run(shared, std::move(stop)); });
}

void NimChatroom::stop() {
  if (worker_.joinable()) {
    worker_.request_stop();
    worker_.detach();
  }
  shared_.reset();
}

NimChatroomState NimChatroom::state() const noexcept {
  return shared_ ? shared_->state.load() : NimChatroomState::Idle;
}

std::string NimChatroom::last_error() const {
  if (!shared_) {
    return {};
  }
  std::lock_guard lock(shared_->mutex);
  return shared_->last_error;
}

}
