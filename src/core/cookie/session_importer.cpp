#include <core/cookie/cookie.hpp>
#include <core/crypto/crypto.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <span>

#if defined(_WIN32)
#include <windows.h>

#include <wincrypt.h>
#endif

namespace b_music_base_ncm {

namespace {

std::string trim_ws(std::string_view sv) {
  std::size_t b = 0;
  while (b < sv.size() &&
         std::isspace(static_cast<unsigned char>(sv[b])) != 0) {
    ++b;
  }
  std::size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1])) != 0) {
    --e;
  }
  return std::string(sv.substr(b, e - b));
}

std::string lower_ascii(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

Result<std::vector<std::uint8_t>>
read_file_shared(const std::filesystem::path &path) {
#if defined(_WIN32)
  HANDLE h =
      CreateFileW(path.wstring().c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING,
                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return make_error(Errc::NotFound, "Unable to open file", path.string());
  }
  LARGE_INTEGER sz{};
  if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 ||
      sz.QuadPart > 256LL * 1024LL * 1024LL) {
    CloseHandle(h);
    return make_error(Errc::IoFailure, "Invalid file size", path.string());
  }
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz.QuadPart));
  std::size_t offset = 0;
  while (offset < buf.size()) {
    const DWORD to_read = static_cast<DWORD>(
        std::min<std::size_t>(buf.size() - offset, 1024U * 1024U));
    DWORD got = 0;
    if (!ReadFile(h, buf.data() + offset, to_read, &got, nullptr)) {
      CloseHandle(h);
      return make_error(Errc::IoFailure, "Failed while reading file",
                        path.string());
    }
    if (got == 0) {
      buf.resize(offset);
      break;
    }
    offset += got;
  }
  CloseHandle(h);
  return buf;
#else
  std::ifstream ifs(path, std::ios::in | std::ios::binary);
  if (!ifs.is_open()) {
    return make_error(Errc::NotFound, "Unable to open file", path.string());
  }
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(ifs)),
                                   std::istreambuf_iterator<char>());
#endif
}

#if defined(_WIN32)
Result<std::vector<std::uint8_t>>
dpapi_unprotect(std::span<const std::uint8_t> blob) {
  if (blob.empty()) {
    return make_error(Errc::CryptoFailure, "Empty DPAPI input");
  }
  DATA_BLOB in_blob{};
  in_blob.cbData = static_cast<DWORD>(blob.size());
  in_blob.pbData = const_cast<BYTE *>(blob.data());
  DATA_BLOB out_blob{};
  if (!CryptUnprotectData(&in_blob, nullptr, nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out_blob)) {
    return make_error(Errc::CryptoFailure, "CryptUnprotectData failed");
  }
  std::vector<std::uint8_t> out(out_blob.pbData,
                                out_blob.pbData + out_blob.cbData);
  LocalFree(out_blob.pbData);
  return out;
}
#endif

std::uint16_t read_be16(std::span<const std::uint8_t> buf,
                        std::size_t off) noexcept {
  return static_cast<std::uint16_t>(
      (static_cast<std::uint16_t>(buf[off]) << 8U) |
      static_cast<std::uint16_t>(buf[off + 1]));
}

std::uint32_t read_be32(std::span<const std::uint8_t> buf,
                        std::size_t off) noexcept {
  return (static_cast<std::uint32_t>(buf[off]) << 24U) |
         (static_cast<std::uint32_t>(buf[off + 1]) << 16U) |
         (static_cast<std::uint32_t>(buf[off + 2]) << 8U) |
         static_cast<std::uint32_t>(buf[off + 3]);
}

std::size_t read_sqlite_varint(std::span<const std::uint8_t> buf,
                               std::size_t pos, std::uint64_t &out) noexcept {
  std::uint64_t v = 0;
  for (int i = 0; i < 9; ++i) {
    if (pos + static_cast<std::size_t>(i) >= buf.size()) {
      return 0;
    }
    const std::uint8_t b = buf[pos + static_cast<std::size_t>(i)];
    if (i == 8) {
      v = (v << 8U) | static_cast<std::uint64_t>(b);
      out = v;
      return pos + 9;
    }
    v = (v << 7U) | static_cast<std::uint64_t>(b & 0x7fU);
    if ((b & 0x80U) == 0) {
      out = v;
      return pos + static_cast<std::size_t>(i) + 1;
    }
  }
  return 0;
}

struct SqliteValue {
  enum class Kind : std::uint8_t { Null, Int, Text, Blob };
  Kind kind = Kind::Null;
  std::int64_t int_val = 0;
  std::string str_val;
  std::vector<std::uint8_t> blob_val;

  [[nodiscard]] std::string as_text() const {
    if (kind == Kind::Text) {
      return str_val;
    }
    if (kind == Kind::Blob) {
      return std::string(reinterpret_cast<const char *>(blob_val.data()),
                         blob_val.size());
    }
    if (kind == Kind::Int) {
      return std::to_string(int_val);
    }
    return {};
  }

  [[nodiscard]] std::int64_t as_int(std::int64_t fallback = 0) const noexcept {
    return kind == Kind::Int ? int_val : fallback;
  }
};

std::int64_t read_be_signed(std::span<const std::uint8_t> buf, std::size_t off,
                            std::size_t n) noexcept {
  std::uint64_t u = 0;
  for (std::size_t i = 0; i < n; ++i) {
    u = (u << 8U) | static_cast<std::uint64_t>(buf[off + i]);
  }
  const unsigned bits = static_cast<unsigned>(n * 8U);
  if (bits < 64U && ((u >> (bits - 1U)) & 1ULL) != 0ULL) {
    u |= (~0ULL) << bits;
  }
  return static_cast<std::int64_t>(u);
}

bool parse_sqlite_record(std::span<const std::uint8_t> payload,
                         std::vector<SqliteValue> &cols) {
  cols.clear();
  if (payload.empty()) {
    return false;
  }
  std::uint64_t hdr_size = 0;
  std::size_t pos = read_sqlite_varint(payload, 0, hdr_size);
  if (pos == 0 || hdr_size > payload.size()) {
    return false;
  }
  std::vector<std::uint64_t> serials;
  while (pos < hdr_size) {
    std::uint64_t st = 0;
    pos = read_sqlite_varint(payload, pos, st);
    if (pos == 0 || pos > hdr_size) {
      return false;
    }
    serials.push_back(st);
  }

  std::size_t body = static_cast<std::size_t>(hdr_size);
  cols.reserve(serials.size());
  for (const std::uint64_t st : serials) {
    SqliteValue val{};
    if (st == 0) {
      val.kind = SqliteValue::Kind::Null;
    } else if (st >= 1 && st <= 6) {
      constexpr std::array<std::size_t, 7> kSizes = {0, 1, 2, 3, 4, 6, 8};
      const std::size_t len = kSizes[static_cast<std::size_t>(st)];
      if (body + len > payload.size()) {
        return false;
      }
      val.kind = SqliteValue::Kind::Int;
      val.int_val = read_be_signed(payload, body, len);
      body += len;
    } else if (st == 7) {
      if (body + 8 > payload.size()) {
        return false;
      }
      body += 8;
    } else if (st == 8) {
      val.kind = SqliteValue::Kind::Int;
      val.int_val = 0;
    } else if (st == 9) {
      val.kind = SqliteValue::Kind::Int;
      val.int_val = 1;
    } else if (st >= 12 && (st % 2 == 0)) {
      const std::size_t len = static_cast<std::size_t>((st - 12) / 2);
      if (body + len > payload.size()) {
        return false;
      }
      val.kind = SqliteValue::Kind::Blob;
      val.blob_val.assign(payload.begin() + static_cast<std::ptrdiff_t>(body),
                          payload.begin() +
                              static_cast<std::ptrdiff_t>(body + len));
      body += len;
    } else if (st >= 13 && (st % 2 == 1)) {
      const std::size_t len = static_cast<std::size_t>((st - 13) / 2);
      if (body + len > payload.size()) {
        return false;
      }
      val.kind = SqliteValue::Kind::Text;
      val.str_val.assign(reinterpret_cast<const char *>(payload.data() + body),
                         len);
      body += len;
    } else {
      return false;
    }
    cols.push_back(std::move(val));
  }
  return true;
}

bool extract_cell_payload(std::span<const std::uint8_t> db,
                          std::uint32_t page_size, std::uint32_t usable_size,
                          std::size_t payload_off, std::uint64_t payload_size,
                          std::vector<std::uint8_t> &out) {
  out.clear();
  if (payload_size > 16ULL * 1024ULL * 1024ULL || usable_size < 64U) {
    return false;
  }
  const std::uint32_t x = usable_size - 35U;
  if (payload_size <= x) {
    const std::size_t len = static_cast<std::size_t>(payload_size);
    if (payload_off + len > db.size()) {
      return false;
    }
    out.assign(db.begin() + static_cast<std::ptrdiff_t>(payload_off),
               db.begin() + static_cast<std::ptrdiff_t>(payload_off + len));
    return true;
  }

  const std::uint32_t m = ((usable_size - 12U) * 32U) / 255U - 23U;
  const std::uint32_t k =
      m + static_cast<std::uint32_t>((payload_size - m) % (usable_size - 4U));
  const std::uint32_t local_len = (k <= x) ? k : m;
  if (payload_off + local_len + 4U > db.size()) {
    return false;
  }

  out.reserve(static_cast<std::size_t>(payload_size));
  out.insert(out.end(), db.begin() + static_cast<std::ptrdiff_t>(payload_off),
             db.begin() + static_cast<std::ptrdiff_t>(payload_off + local_len));

  std::uint32_t ovf_page = read_be32(db, payload_off + local_len);
  const std::size_t max_pages = (db.size() / page_size) + 2U;
  std::size_t steps = 0;
  while (out.size() < payload_size && ovf_page != 0) {
    if (++steps > max_pages) {
      return false;
    }
    const std::size_t ovf_off =
        static_cast<std::size_t>(ovf_page - 1U) * page_size;
    if (ovf_off + usable_size > db.size()) {
      return false;
    }
    const std::uint32_t next_page = read_be32(db, ovf_off);
    const std::size_t chunk = std::min<std::size_t>(
        static_cast<std::size_t>(payload_size) - out.size(), usable_size - 4U);
    out.insert(out.end(),
               db.begin() + static_cast<std::ptrdiff_t>(ovf_off + 4U),
               db.begin() + static_cast<std::ptrdiff_t>(ovf_off + 4U + chunk));
    ovf_page = next_page;
  }
  return out.size() == payload_size;
}

void walk_sqlite_table(
    std::span<const std::uint8_t> db, std::uint32_t page_size,
    std::uint32_t usable_size, std::uint32_t page_no, int depth,
    const std::function<void(const std::vector<SqliteValue> &)> &on_row) {
  if (page_no == 0 || depth > 16) {
    return;
  }
  const std::size_t page_off =
      static_cast<std::size_t>(page_no - 1U) * page_size;
  if (page_off + usable_size > db.size()) {
    return;
  }
  const std::size_t hdr_off = page_off + (page_no == 1U ? 100U : 0U);
  if (hdr_off + 8U > db.size()) {
    return;
  }
  const std::uint8_t page_type = db[hdr_off];
  const std::uint16_t cell_count = read_be16(db, hdr_off + 3U);

  if (page_type == 0x0dU) {
    const std::size_t ptrs = hdr_off + 8U;
    if (ptrs + static_cast<std::size_t>(cell_count) * 2U >
        page_off + page_size) {
      return;
    }
    std::vector<std::uint8_t> payload;
    std::vector<SqliteValue> cols;
    for (std::uint16_t i = 0; i < cell_count; ++i) {
      const std::uint16_t rel = read_be16(db, ptrs + i * 2U);
      std::size_t pos = page_off + rel;
      std::uint64_t payload_sz = 0;
      std::uint64_t row_id = 0;
      pos = read_sqlite_varint(db, pos, payload_sz);
      if (pos == 0) {
        continue;
      }
      pos = read_sqlite_varint(db, pos, row_id);
      (void)row_id;
      if (pos == 0) {
        continue;
      }
      if (extract_cell_payload(db, page_size, usable_size, pos, payload_sz,
                               payload) &&
          parse_sqlite_record(payload, cols)) {
        on_row(cols);
      }
    }
  } else if (page_type == 0x05U) {
    if (hdr_off + 12U > db.size()) {
      return;
    }
    const std::uint32_t right_child = read_be32(db, hdr_off + 8U);
    const std::size_t ptrs = hdr_off + 12U;
    if (ptrs + static_cast<std::size_t>(cell_count) * 2U >
        page_off + page_size) {
      return;
    }
    for (std::uint16_t i = 0; i < cell_count; ++i) {
      const std::uint16_t rel = read_be16(db, ptrs + i * 2U);
      const std::size_t pos = page_off + rel;
      if (pos + 4U > page_off + page_size) {
        continue;
      }
      const std::uint32_t left_child = read_be32(db, pos);
      walk_sqlite_table(db, page_size, usable_size, left_child, depth + 1,
                        on_row);
    }
    walk_sqlite_table(db, page_size, usable_size, right_child, depth + 1,
                      on_row);
  }
}

void overlay_sqlite_wal(std::vector<std::uint8_t> &db, std::uint32_t page_size,
                        const std::filesystem::path &wal_path) {
  std::error_code ec;
  if (!std::filesystem::exists(wal_path, ec)) {
    return;
  }
  auto wal_res = read_file_shared(wal_path);
  if (!wal_res || wal_res->size() < 32U) {
    return;
  }
  const auto &wal = *wal_res;
  const std::uint32_t magic = read_be32(wal, 0);
  if (magic != 0x377f0682U && magic != 0x377f0683U) {
    return;
  }
  const std::uint32_t wal_page_size = read_be32(wal, 8);
  if (wal_page_size != page_size) {
    return;
  }
  const std::uint32_t salt1 = read_be32(wal, 16);
  const std::uint32_t salt2 = read_be32(wal, 20);
  const std::size_t frame_stride = 24U + static_cast<std::size_t>(page_size);

  std::vector<std::pair<std::uint32_t, std::size_t>> pending;
  for (std::size_t off = 32U; off + frame_stride <= wal.size();
       off += frame_stride) {
    if (read_be32(wal, off + 8U) != salt1 ||
        read_be32(wal, off + 12U) != salt2) {
      break;
    }
    const std::uint32_t pgno = read_be32(wal, off);
    const std::uint32_t commit_pages = read_be32(wal, off + 4U);
    if (pgno > 0 && pgno <= 65536U) {
      pending.emplace_back(pgno, off + 24U);
    }
    if (commit_pages > 0) {
      for (const auto &[p, data_off] : pending) {
        const std::size_t dst = static_cast<std::size_t>(p - 1U) * page_size;
        if (dst + page_size > db.size()) {
          db.resize(dst + page_size, 0);
        }
        std::memcpy(db.data() + dst, wal.data() + data_off, page_size);
      }
      pending.clear();
    }
  }
}

std::map<std::string, std::size_t>
parse_create_table_columns(std::string_view sql) {
  std::map<std::string, std::size_t> index_map;
  const auto lparen = sql.find('(');
  const auto rparen = sql.rfind(')');
  if (lparen == std::string_view::npos || rparen == std::string_view::npos ||
      rparen <= lparen + 1) {
    return index_map;
  }
  const std::string_view body = sql.substr(lparen + 1, rparen - lparen - 1);
  std::size_t idx = 0;
  int paren_depth = 0;
  std::size_t seg_start = 0;
  for (std::size_t i = 0; i <= body.size(); ++i) {
    const char ch = (i < body.size()) ? body[i] : ',';
    if (ch == '(') {
      ++paren_depth;
    } else if (ch == ')' && paren_depth > 0) {
      --paren_depth;
    } else if (ch == ',' && paren_depth == 0) {
      const std::string seg = trim_ws(body.substr(seg_start, i - seg_start));
      seg_start = i + 1;
      if (seg.empty()) {
        continue;
      }
      std::size_t tok_end = 0;
      if (seg.front() == '"' || seg.front() == '`' || seg.front() == '[') {
        const char close_ch = (seg.front() == '[') ? ']' : seg.front();
        const auto close_pos = seg.find(close_ch, 1);
        if (close_pos != std::string::npos) {
          const std::string col =
              lower_ascii(std::string_view(seg).substr(1, close_pos - 1));
          index_map[col] = idx++;
          continue;
        }
      }
      while (tok_end < seg.size() &&
             std::isspace(static_cast<unsigned char>(seg[tok_end])) == 0) {
        ++tok_end;
      }
      const std::string col =
          lower_ascii(std::string_view(seg).substr(0, tok_end));
      if (col == "primary" || col == "unique" || col == "constraint" ||
          col == "check" || col == "foreign") {
        continue;
      }
      if (!col.empty()) {
        index_map[col] = idx++;
      }
    }
  }
  return index_map;
}

bool is_netease_cookie_domain(std::string_view host) noexcept {
  if (host.empty()) {
    return true;
  }
  const std::string lower = lower_ascii(host);
  return lower == "163.com" || lower.ends_with(".163.com");
}

int domain_priority(std::string_view host) noexcept {
  const std::string lower = lower_ascii(host);
  if (lower == "music.163.com" || lower == ".music.163.com") {
    return 3;
  }
  if (lower.ends_with(".music.163.com")) {
    return 2;
  }
  if (lower == "163.com" || lower.ends_with(".163.com")) {
    return 1;
  }
  return 0;
}

}

std::filesystem::path CookieJar::default_netease_data_dir() {
#if defined(_WIN32)
  if (const char *local_app = std::getenv("LOCALAPPDATA");
      local_app != nullptr && *local_app != '\0') {
    return std::filesystem::path(local_app) / "NetEase" / "CloudMusic";
  }
  if (const char *userprofile = std::getenv("USERPROFILE");
      userprofile != nullptr && *userprofile != '\0') {
    return std::filesystem::path(userprofile) / "AppData" / "Local" /
           "NetEase" / "CloudMusic";
  }
#elif defined(__APPLE__)
  if (const char *home = std::getenv("HOME");
      home != nullptr && *home != '\0') {
    return std::filesystem::path(home) / "Library" / "Application Support" /
           "NeteaseMusic";
  }
#else
  if (const char *home = std::getenv("HOME");
      home != nullptr && *home != '\0') {
    return std::filesystem::path(home) / ".cache" / "netease-cloud-music";
  }
#endif
  return {};
}

void CookieJar::set_login_session(std::string_view music_u,
                                  std::string_view csrf,
                                  std::string_view music_r_u) {
  std::string clean_u = trim_ws(music_u);
  if (clean_u.starts_with("MUSIC_U=")) {
    clean_u.erase(0, 8);
  }
  if (!clean_u.empty()) {
    remove_cookie("MUSIC_A");
    set_cookie("MUSIC_U", std::move(clean_u), "/", ".music.163.com", false);
  }
  const std::string clean_csrf = trim_ws(csrf);
  if (!clean_csrf.empty()) {
    set_cookie("__csrf", clean_csrf, "/", ".music.163.com", false);
  }
  const std::string clean_ru = trim_ws(music_r_u);
  if (!clean_ru.empty()) {
    set_cookie("MUSIC_R_U", clean_ru, "/api/login/token/refresh",
               ".music.163.com", false);
    set_cookie("MUSIC_R_U", clean_ru, "/eapi/login/token/refresh",
               ".music.163.com", false);
    set_cookie("MUSIC_R_U", clean_ru, "/weapi/login/token/refresh",
               ".music.163.com", false);
    set_cookie("MUSIC_R_U", clean_ru, "/xeapi/login/token/refresh",
               ".music.163.com", false);
  }
}

std::string CookieJar::export_session_json() const {
  const auto snapshot = cookies();
  nlohmann::json arr = nlohmann::json::array();
  for (const auto &c : snapshot) {
    nlohmann::json item;
    item["name"] = c.name;
    item["value"] = c.value;
    item["path"] = c.path.empty() ? "/" : c.path;
    item["domain"] = c.domain;
    item["secure"] = c.secure;
    if (c.expiry_epoch_ms.has_value()) {
      item["expiryEpochMs"] = *c.expiry_epoch_ms;
    }
    arr.push_back(std::move(item));
  }
  return arr.dump();
}

Result<void> CookieJar::import_session_json(std::string_view json_text) {
  const auto doc = nlohmann::json::parse(json_text, nullptr, false);
  if (doc.is_discarded()) {
    return make_error(Errc::JsonParseError, "Invalid session JSON");
  }

  auto import_array = [&](const nlohmann::json &arr) {
    for (const auto &item : arr) {
      if (!item.is_object() || !item.contains("name") ||
          !item["name"].is_string() || !item.contains("value") ||
          !item["value"].is_string()) {
        continue;
      }
      const std::string name = item["name"].get<std::string>();
      const std::string value = item["value"].get<std::string>();
      const std::string path =
          (item.contains("path") && item["path"].is_string())
              ? item["path"].get<std::string>()
              : std::string("/");
      const std::string domain =
          (item.contains("domain") && item["domain"].is_string())
              ? item["domain"].get<std::string>()
              : std::string{};
      const bool secure =
          (item.contains("secure") && item["secure"].is_boolean())
              ? item["secure"].get<bool>()
              : false;
      std::optional<std::int64_t> expiry;
      if (item.contains("expiryEpochMs") &&
          item["expiryEpochMs"].is_number_integer()) {
        expiry = item["expiryEpochMs"].get<std::int64_t>();
      }
      if (domain.empty() &&
          (name == "deviceId" || name == "osver" || name == "clientSign" ||
           name == "appver" || name == "NMTID" || name == "WNMCID")) {
        continue;
      }
      if (name == "MUSIC_A" &&
          value.starts_with("bf8bfeabb1aa84f9c8c3906c04a04fb8")) {
        continue;
      }
      if (name == "MUSIC_U" && !value.empty()) {
        remove_cookie("MUSIC_A");
      }
      set_cookie(name, value, path, domain, secure, expiry);
    }
  };

  if (doc.is_array()) {
    import_array(doc);
    return Result<void>::ok();
  }

  if (doc.is_object()) {
    if (doc.contains("cookies") && doc["cookies"].is_array()) {
      import_array(doc["cookies"]);
      return Result<void>::ok();
    }
    for (auto it = doc.begin(); it != doc.end(); ++it) {
      if (!it.value().is_string()) {
        continue;
      }
      const std::string val = it.value().get<std::string>();
      if (it.key() == "MUSIC_U") {
        set_login_session(val);
      } else if (it.key() == "MUSIC_R_U") {
        set_login_session({}, {}, val);
      } else if (it.key() == "MUSIC_A" &&
                 val.starts_with("bf8bfeabb1aa84f9c8c3906c04a04fb8")) {
        continue;
      } else {
        set_cookie(it.key(), val, "/");
      }
    }
    return Result<void>::ok();
  }

  return make_error(Errc::InvalidArgument,
                    "Session JSON must be an array or object");
}

Result<ImportedSessionInfo> CookieJar::import_netease_client_cookies(
    const std::filesystem::path &ncm_data_dir) {
#if !defined(_WIN32)
  (void)ncm_data_dir;
  return make_error(
      Errc::Unsupported,
      "Direct NetEase desktop session import is only supported on Windows");
#else
  const std::filesystem::path base_dir =
      ncm_data_dir.empty() ? default_netease_data_dir() : ncm_data_dir;
  std::error_code ec;
  if (base_dir.empty() || !std::filesystem::exists(base_dir, ec)) {
    return make_error(Errc::NotFound,
                      "NetEase Cloud Music data directory not found",
                      base_dir.string());
  }

  ImportedSessionInfo info{};
  if (auto uid_bytes = read_file_shared(base_dir / "info"); uid_bytes) {
    const std::string uid_str = trim_ws(std::string_view(
        reinterpret_cast<const char *>(uid_bytes->data()), uid_bytes->size()));
    if (!uid_str.empty()) {
      info.user_id = std::strtoll(uid_str.c_str(), nullptr, 10);
    }
  }

  std::filesystem::path cookies_db_path;
  std::filesystem::path profile_dir;
  if (std::filesystem::is_regular_file(base_dir, ec)) {
    cookies_db_path = base_dir;
    profile_dir = base_dir.parent_path();
  } else {
    const std::array<std::filesystem::path, 5> candidates = {
        base_dir / "webapp91x64" / "Cookies",
        base_dir / "webapp91" / "Cookies",
        base_dir / "Network" / "Cookies",
        base_dir / "User Data" / "Default" / "Network" / "Cookies",
        base_dir / "Cookies",
    };
    for (const auto &cand : candidates) {
      if (std::filesystem::exists(cand, ec)) {
        cookies_db_path = cand;
        profile_dir = cand.parent_path();
        if (profile_dir.filename() == "Network") {
          profile_dir = profile_dir.parent_path();
        }
        break;
      }
    }
  }

  if (cookies_db_path.empty()) {
    return make_error(Errc::NotFound, "NetEase Chromium Cookies DB not found",
                      base_dir.string());
  }

  std::vector<std::uint8_t> master_key;
  const std::array<std::filesystem::path, 4> key_files = {
      profile_dir / "LocalPrefs.json",
      profile_dir / "Local State",
      base_dir / "LocalPrefs.json",
      base_dir / "Local State",
  };
  for (const auto &kf : key_files) {
    if (!std::filesystem::exists(kf, ec)) {
      continue;
    }
    auto kf_bytes = read_file_shared(kf);
    if (!kf_bytes) {
      continue;
    }
    const auto j = nlohmann::json::parse(
        std::string_view(reinterpret_cast<const char *>(kf_bytes->data()),
                         kf_bytes->size()),
        nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("os_crypt") ||
        !j["os_crypt"].is_object()) {
      continue;
    }
    const auto &osc = j["os_crypt"];
    if (!osc.contains("encrypted_key") || !osc["encrypted_key"].is_string()) {
      continue;
    }
    auto raw_key =
        crypto::base64_decode(osc["encrypted_key"].get<std::string>());
    if (!raw_key || raw_key->size() <= 5) {
      continue;
    }
    std::span<const std::uint8_t> dpapi_span(*raw_key);
    if (std::memcmp(dpapi_span.data(), "DPAPI", 5) == 0) {
      dpapi_span = dpapi_span.subspan(5);
    }
    auto unwrapped = dpapi_unprotect(dpapi_span);
    if (unwrapped && (unwrapped->size() == 32 || unwrapped->size() == 16)) {
      master_key = std::move(*unwrapped);
      break;
    }
  }

  BMN_TRY_ASSIGN(auto db_bytes, read_file_shared(cookies_db_path));
  if (db_bytes.size() < 100 ||
      std::memcmp(db_bytes.data(), "SQLite format 3\0", 16) != 0) {
    return make_error(Errc::InvalidArgument, "Invalid SQLite3 Cookies header",
                      cookies_db_path.string());
  }

  const std::uint16_t raw_ps = read_be16(db_bytes, 16);
  const std::uint32_t page_size =
      (raw_ps == 1U) ? 65536U : static_cast<std::uint32_t>(raw_ps);
  const std::uint8_t reserved_bytes = db_bytes[20];
  if (page_size < 512U || (page_size & (page_size - 1U)) != 0U ||
      reserved_bytes >= page_size - 35U) {
    return make_error(Errc::InvalidArgument, "Invalid SQLite3 page geometry",
                      cookies_db_path.string());
  }
  const std::uint32_t usable_size = page_size - reserved_bytes;

  std::filesystem::path wal_path = cookies_db_path;
  wal_path += "-wal";
  overlay_sqlite_wal(db_bytes, page_size, wal_path);

  std::uint32_t cookies_root = 0;
  std::string cookies_sql;
  walk_sqlite_table(db_bytes, page_size, usable_size, 1U, 0,
                    [&](const std::vector<SqliteValue> &cols) {
                      if (cols.size() >= 5 && cols[0].as_text() == "table" &&
                          lower_ascii(cols[1].as_text()) == "cookies") {
                        cookies_root =
                            static_cast<std::uint32_t>(cols[3].as_int(0));
                        cookies_sql = cols[4].as_text();
                      }
                    });

  if (cookies_root == 0) {
    return make_error(Errc::NotFound, "Table 'cookies' not found in SQLite DB",
                      cookies_db_path.string());
  }

  const auto col_map = parse_create_table_columns(cookies_sql);
  auto col_idx = [&](const char *name, std::size_t def_idx) -> std::size_t {
    const auto it = col_map.find(name);
    return (it != col_map.end()) ? it->second : def_idx;
  };

  const std::size_t idx_creation = col_idx("creation_utc", 0);
  const std::size_t idx_host = col_idx("host_key", 1);
  const std::size_t idx_name = col_idx("name", 2);
  const std::size_t idx_value = col_idx("value", 3);
  const std::size_t idx_path = col_idx("path", 4);
  const std::size_t idx_expires = col_idx("expires_utc", 5);
  const std::size_t idx_secure = col_idx("is_secure", 6);
  const std::size_t idx_enc = col_idx("encrypted_value", 12);

  struct CandidateCookie {
    Cookie cookie;
    int prio = 0;
    std::int64_t creation_utc = 0;
  };
  std::map<std::pair<std::string, std::string>, CandidateCookie> merged;

  walk_sqlite_table(
      db_bytes, page_size, usable_size, cookies_root, 0,
      [&](const std::vector<SqliteValue> &cols) {
        const std::size_t needed =
            std::max({idx_host, idx_name, idx_value, idx_path});
        if (cols.size() <= needed) {
          return;
        }
        const std::string host = cols[idx_host].as_text();
        if (!is_netease_cookie_domain(host)) {
          return;
        }
        const std::string name = trim_ws(cols[idx_name].as_text());
        if (name.empty()) {
          return;
        }

        std::string plain_val = cols[idx_value].as_text();
        if (plain_val.empty() && idx_enc < cols.size()) {
          std::vector<std::uint8_t> enc = cols[idx_enc].blob_val;
          if (enc.empty() && cols[idx_enc].kind == SqliteValue::Kind::Text) {
            const auto &s = cols[idx_enc].str_val;
            enc.assign(reinterpret_cast<const std::uint8_t *>(s.data()),
                       reinterpret_cast<const std::uint8_t *>(s.data()) +
                           s.size());
          }
          if (enc.size() >= 31 && (std::memcmp(enc.data(), "v10", 3) == 0 ||
                                   std::memcmp(enc.data(), "v20", 3) == 0)) {
            if (!master_key.empty()) {
              const std::span<const std::uint8_t> iv(enc.data() + 3, 12);
              const std::span<const std::uint8_t> ct(enc.data() + 15,
                                                     enc.size() - 31);
              const std::span<const std::uint8_t> tag(
                  enc.data() + enc.size() - 16, 16);
              auto dec = crypto::aes_gcm_decrypt(master_key, iv, {}, ct, tag);
              if (dec) {
                std::size_t start = 0;
                if (dec->size() >= 32) {
                  const auto host_hash = crypto::sha256_bytes(host);
                  if (std::memcmp(dec->data(), host_hash.data(), 32) == 0) {
                    start = 32;
                  }
                }
                plain_val.assign(
                    reinterpret_cast<const char *>(dec->data() + start),
                    dec->size() - start);
              }
            }
          } else if (!enc.empty()) {
            auto dec = dpapi_unprotect(enc);
            if (dec) {
              plain_val.assign(reinterpret_cast<const char *>(dec->data()),
                               dec->size());
            }
          }
        }

        if (plain_val.empty()) {
          return;
        }

        Cookie c{};
        c.name = name;
        c.value = std::move(plain_val);
        c.domain = host;
        c.path = cols[idx_path].as_text();
        if (c.path.empty()) {
          c.path = "/";
        }
        if (idx_secure < cols.size()) {
          c.secure = cols[idx_secure].as_int(0) != 0;
        }
        if (idx_expires < cols.size()) {
          const std::int64_t exp_utc = cols[idx_expires].as_int(0);
          constexpr std::int64_t kWebkitEpochOffsetUs = 11644473600000000LL;
          if (exp_utc > kWebkitEpochOffsetUs) {
            c.expiry_epoch_ms = (exp_utc - kWebkitEpochOffsetUs) / 1000LL;
          }
        }

        const int prio = domain_priority(host);
        const std::int64_t created =
            (idx_creation < cols.size()) ? cols[idx_creation].as_int(0) : 0;
        const auto key = std::make_pair(c.name, c.path);
        const auto it = merged.find(key);
        if (it == merged.end() || prio > it->second.prio ||
            (prio == it->second.prio && created >= it->second.creation_utc)) {
          merged[key] = CandidateCookie{std::move(c), prio, created};
        }
      });

  if (merged.empty()) {
    return make_error(Errc::NotFound,
                      "No decryptable NetEase cookies found in local client DB",
                      cookies_db_path.string());
  }

  std::string music_r_u_val;
  for (const auto &[key, cand] : merged) {
    if (cand.cookie.name == "MUSIC_U" && !cand.cookie.value.empty()) {
      info.has_music_u = true;
    } else if (cand.cookie.name == "__csrf" && !cand.cookie.value.empty()) {
      info.has_csrf = true;
    } else if (cand.cookie.name == "MUSIC_R_U" && !cand.cookie.value.empty()) {
      music_r_u_val = cand.cookie.value;
    } else if (cand.cookie.name == "appver" && !cand.cookie.value.empty()) {
      info.app_ver = cand.cookie.value;
    } else if (cand.cookie.name == "deviceId" && !cand.cookie.value.empty()) {
      info.device_id = cand.cookie.value;
    } else if (cand.cookie.name == "clientSign" && !cand.cookie.value.empty()) {
      info.client_sign = cand.cookie.value;
    } else if (cand.cookie.name == "osver" && !cand.cookie.value.empty()) {
      info.os_ver = cand.cookie.value;
    }
  }

  if (info.has_music_u) {
    remove_cookie("MUSIC_A");
  }

  for (auto &[key, cand] : merged) {
    if (info.has_music_u && cand.cookie.name == "MUSIC_A") {
      continue;
    }
    set_cookie(cand.cookie.name, cand.cookie.value, cand.cookie.path,
               cand.cookie.domain, cand.cookie.secure,
               cand.cookie.expiry_epoch_ms);
    ++info.cookie_count;
  }

  if (!music_r_u_val.empty()) {
    set_cookie("MUSIC_R_U", music_r_u_val, "/weapi/login/token/refresh",
               ".music.163.com", false);
    set_cookie("MUSIC_R_U", music_r_u_val, "/xeapi/login/token/refresh",
               ".music.163.com", false);
  }

  info.source_path = cookies_db_path.string();
  return info;
#endif
}

}
