#include <core/cookie/cookie.hpp>
#include <core/crypto/crypto.hpp>
#include <core/network/device_info.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace b_music_base_ncm {

namespace {

std::string trim_copy(std::string_view sv) {
  std::size_t start = 0;
  while (start < sv.size() &&
         std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
    ++start;
  }
  std::size_t end = sv.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
    --end;
  }
  return std::string(sv.substr(start, end - start));
}

bool iequals(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

std::vector<std::string_view> split_by_str(std::string_view text,
                                           std::string_view delim) {
  std::vector<std::string_view> parts;
  if (delim.empty()) {
    parts.push_back(text);
    return parts;
  }
  std::size_t pos = 0;
  while (pos <= text.size()) {
    const auto next = text.find(delim, pos);
    if (next == std::string_view::npos) {
      parts.push_back(text.substr(pos));
      break;
    }
    parts.push_back(text.substr(pos, next - pos));
    pos = next + delim.size();
  }
  return parts;
}

int parse_month(std::string_view mon) noexcept {
  constexpr std::array<std::string_view, 12> kMonths = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  for (std::size_t i = 0; i < kMonths.size(); ++i) {
    if (iequals(mon, kMonths[i])) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

std::int64_t days_from_civil(int y, unsigned m, unsigned d) noexcept {
  y -= m <= 2 ? 1 : 0;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<std::int64_t>(era) * 146097LL +
         static_cast<std::int64_t>(doe) - 719468LL;
}

std::optional<std::int64_t> parse_http_date_ms(std::string_view value) {
  std::string s = trim_copy(value);
  const auto comma = s.find(',');
  if (comma != std::string::npos) {
    s = trim_copy(std::string_view(s).substr(comma + 1));
  }
  for (char &c : s) {
    if (c == '-') {
      c = ' ';
    }
  }

  std::istringstream iss(s);
  int day = 0;
  std::string mon_str;
  int year = 0;
  std::string hms;
  if (!(iss >> day >> mon_str >> year >> hms)) {
    return std::nullopt;
  }
  const int mon = parse_month(mon_str);
  if (mon < 0 || day < 1 || day > 31) {
    return std::nullopt;
  }
  if (year < 100) {
    year += (year >= 70) ? 1900 : 2000;
  }

  int hh = 0;
  int mm = 0;
  int ss = 0;
  char c1 = 0;
  char c2 = 0;
  std::istringstream tss(hms);
  if (!(tss >> hh >> c1 >> mm >> c2 >> ss) || c1 != ':' || c2 != ':') {
    return std::nullopt;
  }

  const std::int64_t days = days_from_civil(
      year, static_cast<unsigned>(mon + 1), static_cast<unsigned>(day));
  const std::int64_t secs = days * 86400LL + hh * 3600LL + mm * 60LL + ss;
  return secs * 1000LL;
}

std::string format_http_date_ms(std::int64_t epoch_ms) {
  const std::time_t secs = static_cast<std::time_t>(epoch_ms / 1000LL);
  std::tm gmt{};
#if defined(_WIN32)
  gmtime_s(&gmt, &secs);
#else
  gmtime_r(&secs, &gmt);
#endif
  constexpr std::array<const char *, 7> kWdays = {"Sun", "Mon", "Tue", "Wed",
                                                  "Thu", "Fri", "Sat"};
  constexpr std::array<const char *, 12> kMonths = {"Jan", "Feb", "Mar", "Apr",
                                                    "May", "Jun", "Jul", "Aug",
                                                    "Sep", "Oct", "Nov", "Dec"};

  std::ostringstream oss;
  oss << kWdays[(gmt.tm_wday >= 0 && gmt.tm_wday < 7) ? gmt.tm_wday : 0] << ", "
      << std::setw(2) << std::setfill('0') << gmt.tm_mday << " "
      << kMonths[(gmt.tm_mon >= 0 && gmt.tm_mon < 12) ? gmt.tm_mon : 0] << " "
      << (gmt.tm_year + 1900) << " " << std::setw(2) << std::setfill('0')
      << gmt.tm_hour << ":" << std::setw(2) << std::setfill('0') << gmt.tm_min
      << ":" << std::setw(2) << std::setfill('0') << gmt.tm_sec << " GMT";
  return oss.str();
}

std::string derive_cookie_file_key() {
  const auto &dev = local_device_info();
  const char *proc_id = std::getenv("PROCESSOR_IDENTIFIER");
  const char *comp_name = std::getenv("COMPUTERNAME");
  std::string seed = dev.device_id;
  if (proc_id != nullptr && *proc_id != '\0') {
    seed += "|";
    seed += proc_id;
  }
  if (comp_name != nullptr && *comp_name != '\0') {
    seed += "|";
    seed += comp_name;
  }
  return crypto::md5_hex(seed, false).substr(8, 16);
}

std::string derive_legacy_cookie_file_key() {
  const char *proc_id = std::getenv("PROCESS_IDENTIFIER");
  const char *comp_name = std::getenv("COMPUTERNAME");
  const std::string seed =
      std::string("YJL_PR0JECT") +
      (proc_id != nullptr ? std::string(proc_id) : std::string("null")) +
      (comp_name != nullptr ? std::string(comp_name) : std::string("null"));
  return crypto::md5_hex(seed, false).substr(8, 16);
}

bool is_cookie_attribute(std::string_view key) noexcept {
  return iequals(key, "path") || iequals(key, "domain") ||
         iequals(key, "expires") || iequals(key, "max-age") ||
         iequals(key, "secure") || iequals(key, "httponly") ||
         iequals(key, "samesite") || iequals(key, "comment") ||
         iequals(key, "priority") || iequals(key, "partitioned");
}

}

CookieJar::CookieJar() { init_defaults(); }

CookieJar::CookieJar(const CookieJar &other) {
  std::lock_guard<std::mutex> lock(other.mutex_);
  cookies_ = other.cookies_;
}

CookieJar &CookieJar::operator=(const CookieJar &other) {
  if (this == &other) {
    return *this;
  }
  std::scoped_lock lock(mutex_, other.mutex_);
  cookies_ = other.cookies_;
  return *this;
}

void CookieJar::init_defaults() {
  std::lock_guard<std::mutex> lock(mutex_);
  init_defaults_unlocked();
}

void CookieJar::init_defaults_unlocked() {
  const auto &dev = local_device_info();
  cookies_.clear();
  cookies_.push_back({"__remember_me", "true", std::nullopt, {}, "/", false});
  cookies_.push_back({"deviceId", dev.device_id, std::nullopt, {}, "/", false});
  cookies_.push_back({"osver", dev.os_ver, std::nullopt, {}, "/", false});
  cookies_.push_back(
      {"clientSign", dev.client_sign, std::nullopt, {}, "/", false});
  cookies_.push_back({"appver",
                      std::string(kDefaultAppVerFull),
                      std::nullopt,
                      {},
                      "/",
                      false});
  cookies_.push_back({"channel", "netease", std::nullopt, {}, "/", false});
  cookies_.push_back({"ntes_kaola_ad", "1", std::nullopt, {}, "/", false});
  cookies_.push_back({"NMTID", dev.nmtid, std::nullopt, {}, "/", false});
  cookies_.push_back({"WEVNSM", "1.0.0", std::nullopt, {}, "/", false});
  cookies_.push_back({"WNMCID", dev.wnmcid, std::nullopt, {}, "/", false});
  cookies_.push_back({"os", "pc", std::nullopt, {}, "/", false});
}

void CookieJar::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  cookies_.clear();
}

void CookieJar::upsert_unlocked(Cookie cookie) {
  if (cookie.name.empty()) {
    return;
  }
  if (cookie.path.empty()) {
    cookie.path = "/";
  }
  for (auto &existing : cookies_) {
    const std::string existing_path =
        existing.path.empty() ? std::string("/") : existing.path;
    if (existing.name == cookie.name && existing_path == cookie.path) {
      existing = std::move(cookie);
      return;
    }
  }
  cookies_.push_back(std::move(cookie));
}

void CookieJar::set_cookie(std::string name, std::string value,
                           std::string path, std::string domain, bool secure,
                           std::optional<std::int64_t> expiry_epoch_ms) {
  std::lock_guard<std::mutex> lock(mutex_);
  Cookie c{};
  c.name = trim_copy(name);
  c.value = std::move(value);
  c.path = path.empty() ? "/" : std::move(path);
  c.domain = std::move(domain);
  c.secure = secure;
  c.expiry_epoch_ms = expiry_epoch_ms;
  upsert_unlocked(std::move(c));
}

void CookieJar::add_cookies(std::string_view cookie_string) {
  if (cookie_string.empty()) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);

  std::vector<std::string_view> entries;
  if (cookie_string.find(";;") != std::string_view::npos) {
    entries = split_by_str(cookie_string, ";;");
  } else {
    const auto tokens = split_by_str(cookie_string, ";");
    bool has_attrs = false;
    for (std::size_t i = 1; i < tokens.size(); ++i) {
      const auto t = trim_copy(tokens[i]);
      const auto eq = t.find('=');
      const std::string_view k = (eq == std::string::npos)
                                     ? std::string_view(t)
                                     : std::string_view(t).substr(0, eq);
      if (is_cookie_attribute(k)) {
        has_attrs = true;
        break;
      }
    }
    if (has_attrs) {
      entries.push_back(cookie_string);
    } else {
      entries = tokens;
    }
  }

  for (std::string_view raw_entry : entries) {
    const std::string entry = trim_copy(raw_entry);
    if (entry.empty()) {
      continue;
    }
    const auto params = split_by_str(entry, ";");
    if (params.empty()) {
      continue;
    }
    const std::string first = trim_copy(params[0]);
    const auto eq = first.find('=');
    if (eq == std::string::npos || eq == 0) {
      continue;
    }

    Cookie c{};
    c.name = trim_copy(std::string_view(first).substr(0, eq));
    c.value = trim_copy(std::string_view(first).substr(eq + 1));
    c.path = "/";

    for (std::size_t i = 1; i < params.size(); ++i) {
      const std::string attr = trim_copy(params[i]);
      if (attr.empty()) {
        continue;
      }
      const auto aeq = attr.find('=');
      const std::string key = trim_copy(
          aeq == std::string::npos ? std::string_view(attr)
                                   : std::string_view(attr).substr(0, aeq));
      const std::string val =
          aeq == std::string::npos
              ? std::string{}
              : trim_copy(std::string_view(attr).substr(aeq + 1));

      if (iequals(key, "secure")) {
        c.secure = true;
      } else if (iequals(key, "path") && !val.empty()) {
        c.path = val;
      } else if (iequals(key, "domain")) {
        c.domain = val;
      } else if (iequals(key, "expires") && !val.empty()) {
        c.expiry_epoch_ms = parse_http_date_ms(val);
      } else if (iequals(key, "max-age") && !val.empty()) {
        char *end_ptr = nullptr;
        const long long secs = std::strtoll(val.c_str(), &end_ptr, 10);
        if (end_ptr != val.c_str()) {
          const auto now_ms =
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::system_clock::now().time_since_epoch())
                  .count();
          c.expiry_epoch_ms = now_ms + secs * 1000LL;
        }
      }
    }

    upsert_unlocked(std::move(c));
  }
}

void CookieJar::add_set_cookie_headers(
    const std::vector<std::string> &headers) {
  if (headers.empty()) {
    return;
  }
  std::string joined;
  for (std::size_t i = 0; i < headers.size(); ++i) {
    if (i > 0) {
      joined += ";; ";
    }
    joined += headers[i];
  }
  add_cookies(joined);
}

void CookieJar::remove_cookie(std::string_view name) {
  std::lock_guard<std::mutex> lock(mutex_);
  cookies_.erase(
      std::remove_if(cookies_.begin(), cookies_.end(),
                     [&](const Cookie &c) { return c.name == name; }),
      cookies_.end());
}

std::optional<std::string> CookieJar::cookie_value(std::string_view name,
                                                   std::string_view url) const {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!url.empty()) {
    for (const auto &c : cookies_) {
      if (c.name == name && !c.path.empty() && c.path != "/" &&
          url.find(c.path) != std::string_view::npos) {
        return c.value;
      }
    }
  }
  for (const auto &c : cookies_) {
    if (c.name != name) {
      continue;
    }
    if (url.empty() || c.path.empty() || c.path == "/" ||
        url.find(c.path) != std::string_view::npos) {
      return c.value;
    }
  }
  return std::nullopt;
}

std::string CookieJar::request_cookie_header(std::string_view url) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (cookies_.empty()) {
    init_defaults_unlocked();
  }
  const bool has_music_u =
      std::any_of(cookies_.begin(), cookies_.end(), [](const Cookie &c) {
        return c.name == "MUSIC_U" && !c.value.empty();
      });

  std::vector<std::pair<std::string, std::string>> selected;
  auto upsert_selected = [&](const std::string &k, const std::string &v,
                             bool specific_path) {
    for (auto &kv : selected) {
      if (kv.first == k) {
        if (specific_path) {
          kv.second = v;
        }
        return;
      }
    }
    selected.emplace_back(k, v);
  };

  for (const auto &c : cookies_) {
    if (has_music_u && c.name == "MUSIC_A") {
      continue;
    }
    const bool root_path = c.path.empty() || c.path == "/";
    if (root_path || url.empty() ||
        url.find(c.path) != std::string_view::npos) {
      upsert_selected(c.name, c.value, !root_path);
    }
  }

  std::string out;
  for (const auto &[k, v] : selected) {
    if (!out.empty()) {
      out += "; ";
    }
    out += k + "=" + v;
  }
  return out;
}

std::string CookieJar::to_formatted_string() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::string out;
  for (std::size_t i = 0; i < cookies_.size(); ++i) {
    const auto &c = cookies_[i];
    if (i > 0) {
      out += ";;";
    }
    out += c.name + "=" + c.value;
    if (c.expiry_epoch_ms.has_value()) {
      out += "; Expires=" + format_http_date_ms(*c.expiry_epoch_ms);
    }
    if (!c.path.empty()) {
      out += "; Path=" + c.path;
    }
    if (!c.domain.empty()) {
      out += "; Domain=" + c.domain;
    }
    if (c.secure) {
      out += "; Secure";
    }
  }
  return out;
}

std::vector<Cookie> CookieJar::cookies() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return cookies_;
}

std::filesystem::path CookieJar::default_cookie_file_path() {
#if defined(_WIN32)
  if (const char *appdata = std::getenv("APPDATA");
      appdata != nullptr && *appdata != '\0') {
    return std::filesystem::path(appdata) / ".yklcook";
  }
  if (const char *userprofile = std::getenv("USERPROFILE");
      userprofile != nullptr && *userprofile != '\0') {
    return std::filesystem::path(userprofile) / "AppData" / "Roaming" /
           ".yklcook";
  }
#else
  if (const char *home = std::getenv("HOME");
      home != nullptr && *home != '\0') {
    return std::filesystem::path(home) / ".yklcook";
  }
#endif
  return std::filesystem::current_path() / ".yklcook";
}

Result<void>
CookieJar::save_encrypted_file(const std::filesystem::path &file_path) const {
  const auto target =
      file_path.empty() ? default_cookie_file_path() : file_path;
  const std::string formatted = to_formatted_string();
  const std::string key = derive_cookie_file_key();
  BMN_TRY_ASSIGN(const auto encrypted,
                 crypto::weapi_aes_encrypt(formatted, key));

  std::error_code ec;
  if (target.has_parent_path()) {
    std::filesystem::create_directories(target.parent_path(), ec);
  }
#if defined(_WIN32)
  if (std::filesystem::exists(target, ec)) {
    SetFileAttributesW(target.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
  }
#endif

  std::ofstream ofs(target, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    return make_error(Errc::IoFailure, "Failed to open cookie file for writing",
                      target.string());
  }
  ofs.write(encrypted.data(), static_cast<std::streamsize>(encrypted.size()));
  if (!ofs.good()) {
    return make_error(Errc::IoFailure, "Failed to write encrypted cookies",
                      target.string());
  }
  ofs.close();

#if defined(_WIN32)
  SetFileAttributesW(target.wstring().c_str(), FILE_ATTRIBUTE_HIDDEN);
#endif
  return Result<void>::ok();
}

Result<void>
CookieJar::load_encrypted_file(const std::filesystem::path &file_path) {
  const auto target =
      file_path.empty() ? default_cookie_file_path() : file_path;
  std::ifstream ifs(target, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Cookie file does not exist",
                      target.string());
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  const std::string cipher_text = oss.str();
  if (cipher_text.empty()) {
    return make_error(Errc::IoFailure, "Cookie file is empty", target.string());
  }
  const std::string key = derive_cookie_file_key();
  auto plain = crypto::weapi_aes_decrypt(cipher_text, key);
  if (!plain) {
    plain =
        crypto::weapi_aes_decrypt(cipher_text, derive_legacy_cookie_file_key());
  }
  if (!plain) {
    return plain.error();
  }
  add_cookies(*plain);
  return Result<void>::ok();
}

}
