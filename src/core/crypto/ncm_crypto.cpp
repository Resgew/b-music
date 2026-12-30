#include <core/base/types.hpp>
#include <core/crypto/crypto.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace b_music_base_ncm {

std::string_view audio_level_to_string(AudioLevel level) noexcept {
  switch (level) {
  case AudioLevel::Standard:
    return "standard";
  case AudioLevel::Higher:
    return "higher";
  case AudioLevel::Exhigh:
    return "exhigh";
  case AudioLevel::Lossless:
    return "lossless";
  case AudioLevel::Hires:
    return "hires";
  case AudioLevel::Jyeffect:
    return "jyeffect";
  case AudioLevel::Sky:
    return "sky";
  case AudioLevel::Jymaster:
    return "jymaster";
  case AudioLevel::Vivid:
    return "vivid";
  }
  return "standard";
}

AudioLevel audio_level_from_bitrate(std::int64_t bitrate) noexcept {
  if (bitrate <= 128000) {
    return AudioLevel::Standard;
  }
  if (bitrate <= 192000) {
    return AudioLevel::Higher;
  }
  if (bitrate <= 320000) {
    return AudioLevel::Exhigh;
  }
  if (bitrate <= 999000) {
    return AudioLevel::Lossless;
  }
  return AudioLevel::Hires;
}

AudioLevel audio_level_from_string(std::string_view level) noexcept {
  if (level == "higher") {
    return AudioLevel::Higher;
  }
  if (level == "exhigh") {
    return AudioLevel::Exhigh;
  }
  if (level == "lossless") {
    return AudioLevel::Lossless;
  }
  if (level == "hires") {
    return AudioLevel::Hires;
  }
  if (level == "jyeffect") {
    return AudioLevel::Jyeffect;
  }
  if (level == "sky") {
    return AudioLevel::Sky;
  }
  if (level == "jymaster") {
    return AudioLevel::Jymaster;
  }
  if (level == "vivid") {
    return AudioLevel::Vivid;
  }
  return AudioLevel::Standard;
}

namespace crypto {

namespace {

constexpr std::string_view kWeapiIv = "0102030405060708";
constexpr std::string_view kWeapiPresetKey = "0CoJUm6Qyw8W8jud";
constexpr std::string_view kWeapiSecondKey = "FFFFFFFFFFFFFFFF";
constexpr std::string_view kWeapiEncSecKey =
    "257348aecb5e556c066de214e531faadd1c55d814f9be95fd06d6bff9f4c7a41f831f6394d"
    "5a3fd2e3881736d94a02ca919d952872e7d0a50ebfa1769a7a62d512f5f1ca21aec60bc381"
    "9a9c3ffca5eca9a0dba6d6f7249b06f5965ecfff3695b54e1c28f3f624750ed39e7de08fc8"
    "493242e26dbc4484a01c76f739e135637c";

constexpr std::string_view kEapiKey = "e82ckenh8dichen8";

constexpr std::array<std::uint8_t, 32> kXeapiPcStaticKey = {
    0x87, 0x0e, 0xd6, 0x04, 0x67, 0x39, 0x1d, 0x60, 0x99, 0xce, 0x10,
    0x4c, 0xe7, 0x43, 0xf7, 0xa4, 0x3b, 0xed, 0x9f, 0xf4, 0x73, 0xc4,
    0x3c, 0xbe, 0x15, 0x6f, 0xb0, 0xca, 0x02, 0x04, 0xae, 0x7e};

constexpr std::array<std::uint8_t, 32> kXeapiLegacyKey = {
    0xab, 0x1d, 0x5a, 0x43, 0x0f, 0x6b, 0xb0, 0x4a, 0x3f, 0x01, 0xe8,
    0x1d, 0xdd, 0x72, 0xbd, 0x91, 0x6d, 0x5c, 0xe5, 0x91, 0x24, 0x8a,
    0xc1, 0x28, 0x71, 0x48, 0x06, 0xd7, 0xf8, 0xfb, 0x1b, 0x84};

constexpr std::string_view kXeapiSignKeyB64 =
    "YN6+QFyG6D3rc3J1VT6sqwaPKE+GdwxtDweGmEPklcgrEohaE60m4Y/TtI4R/"
    "vVi17JUwwCIQF0Q2FXFmMlGrg==";

constexpr std::string_view kIdXorKey1 = "3go8&$8*3*3h0k(2)2";
constexpr std::string_view kBase64Alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<int, 6> kWatchmanKey = {31, 125, -12, 60, 32, 48};
constexpr std::string_view kWatchmanSalt1 = "dAWsBhCqtOaNLLJ25hBzWbqWXwiK99Wd";
constexpr std::string_view kWatchmanSalt2 = "WoeTpXnDDPhiAvsJUUIY3RdAo2PKaVwi";

bool is_watchman_b64_char(unsigned char ch) noexcept {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
         (ch >= '0' && ch <= '9') || ch == '+' || ch == '/' || ch == '=';
}

#if defined(_WIN32)
std::vector<std::uint8_t>
read_leveldb_file_shared(const std::filesystem::path &path) {
  HANDLE h =
      CreateFileW(path.wstring().c_str(), GENERIC_READ,
                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                  nullptr, OPEN_EXISTING,
                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return {};
  }
  LARGE_INTEGER sz{};
  if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 ||
      sz.QuadPart > 16LL * 1024LL * 1024LL) {
    CloseHandle(h);
    return {};
  }
  std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz.QuadPart));
  DWORD got = 0;
  const BOOL ok =
      ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr);
  CloseHandle(h);
  if (!ok || got == 0) {
    return {};
  }
  buf.resize(got);
  return buf;
}

void scan_watchman_did_buffer(std::span<const std::uint8_t> buf,
                              std::int64_t now_ms, std::string &best_did,
                              std::int64_t &best_create,
                              std::int64_t &best_expire) {
  constexpr std::string_view kTag = "WM_DID";
  if (buf.size() < kTag.size() + 38) {
    return;
  }
  const std::string_view view(reinterpret_cast<const char *>(buf.data()),
                              buf.size());
  std::size_t pos = 0;
  while ((pos = view.find(kTag, pos)) != std::string_view::npos) {
    pos += kTag.size();
    const std::size_t limit = std::min(view.size(), pos + 24);
    for (std::size_t cur = pos; cur + 36 < limit + 36 && cur + 36 < view.size();
         ++cur) {
      if (!is_watchman_b64_char(static_cast<unsigned char>(view[cur]))) {
        continue;
      }
      std::size_t k = 0;
      while (k < 32 && cur + k < view.size() &&
             is_watchman_b64_char(static_cast<unsigned char>(view[cur + k]))) {
        ++k;
      }
      if (k != 32 || cur + 34 >= view.size() || view[cur + 32] != '_' ||
          view[cur + 33] != '_') {
        continue;
      }
      std::size_t p1 = cur + 34;
      std::int64_t expire_ms = 0;
      std::size_t d1 = 0;
      while (p1 < view.size() &&
             std::isdigit(static_cast<unsigned char>(view[p1])) != 0 &&
             d1 < 16) {
        expire_ms = expire_ms * 10 + (view[p1] - '0');
        ++p1;
        ++d1;
      }
      if (d1 < 10 || p1 + 2 >= view.size() || view[p1] != '_' ||
          view[p1 + 1] != '_') {
        continue;
      }
      std::size_t p2 = p1 + 2;
      std::int64_t create_ms = 0;
      std::size_t d2 = 0;
      while (p2 < view.size() &&
             std::isdigit(static_cast<unsigned char>(view[p2])) != 0 &&
             d2 < 16) {
        create_ms = create_ms * 10 + (view[p2] - '0');
        ++p2;
        ++d2;
      }
      if (d2 >= 10 && create_ms > 0 && create_ms <= now_ms &&
          now_ms <= expire_ms && create_ms >= best_create) {
        best_did.assign(view.substr(cur, 32));
        best_create = create_ms;
        best_expire = expire_ms;
      }
      break;
    }
  }
}
#endif

std::string resolve_watchman_did() {
  static std::mutex mutex;
  static std::string cached_did;
  static std::int64_t valid_until_ms = 0;

  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  std::lock_guard<std::mutex> lock(mutex);
  if (now_ms < valid_until_ms) {
    return cached_did;
  }

  cached_did.clear();
  valid_until_ms = now_ms + 60000LL;

#if defined(_WIN32)
  const char *local_app = std::getenv("LOCALAPPDATA");
  if (local_app != nullptr && *local_app != '\0') {
    const auto dir = std::filesystem::path(local_app) / "NetEase" /
                     "CloudMusic" / "webapp91x64" / "Local Storage" / "leveldb";
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec)) {
      std::string best_did;
      std::int64_t best_create = 0;
      std::int64_t best_expire = 0;
      for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) {
          continue;
        }
        const auto ext = entry.path().extension().string();
        if (ext != ".log" && ext != ".ldb") {
          continue;
        }
        const auto bytes = read_leveldb_file_shared(entry.path());
        if (!bytes.empty()) {
          scan_watchman_did_buffer(bytes, now_ms, best_did, best_create,
                                   best_expire);
        }
      }
      if (!best_did.empty() && best_expire > now_ms) {
        cached_did = std::move(best_did);
        valid_until_ms = best_expire;
      }
    }
  }
#endif

  return cached_did;
}

std::span<const std::uint8_t> as_bytes(std::string_view s) noexcept {
  return {reinterpret_cast<const std::uint8_t *>(s.data()), s.size()};
}

int cast_to_signed(int e) noexcept {
  return static_cast<int>(static_cast<std::int8_t>(e & 0xff));
}

std::array<int, 4> cast_to_multi_signed(int b) noexcept {
  return {cast_to_signed((b >> 24) & 0xff), cast_to_signed((b >> 16) & 0xff),
          cast_to_signed((b >> 8) & 0xff), cast_to_signed(b & 0xff)};
}

std::string ints_to_hex(std::span<const int> vals) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  out.reserve(vals.size() * 2);
  for (int v : vals) {
    const unsigned int byte_val = static_cast<unsigned int>(v) & 0xffU;
    out.push_back(kDigits[(byte_val >> 4U) & 0x0fU]);
    out.push_back(kDigits[byte_val & 0x0fU]);
  }
  return out;
}

std::string wm_apply_sbox(std::span<const std::uint8_t> bytes,
                          std::string_view sbox, char pad_char) {
  std::string out;
  std::size_t h = 0;
  while (h < bytes.size()) {
    const std::size_t rem = bytes.size() - h;
    if (rem >= 3) {
      const unsigned int b1 = bytes[h];
      const unsigned int b2 = bytes[h + 1];
      const unsigned int b3 = bytes[h + 2];
      out.push_back(sbox[(b1 >> 2U) & 63U]);
      out.push_back(sbox[((b1 << 4U) & 48U) + ((b2 >> 4U) & 15U)]);
      out.push_back(sbox[((b2 << 2U) & 60U) + ((b3 >> 6U) & 3U)]);
      out.push_back(sbox[b3 & 63U]);
      h += 3;
    } else if (rem == 2) {
      const unsigned int b1 = bytes[h];
      const unsigned int b2 = bytes[h + 1];
      out.push_back(sbox[(b1 >> 2U) & 63U]);
      out.push_back(sbox[((b1 << 4U) & 48U) + ((b2 >> 4U) & 15U)]);
      out.push_back(sbox[(b2 << 2U) & 60U]);
      out.push_back(pad_char);
      break;
    } else {
      const unsigned int b1 = bytes[h];
      out.push_back(sbox[(b1 >> 2U) & 63U]);
      out.push_back(sbox[(b1 << 4U) & 48U]);
      out.push_back(pad_char);
      out.push_back(pad_char);
      break;
    }
  }
  return out;
}

std::string wm_map_hex_string(std::string_view hex_str, std::string_view sbox,
                              char pad_char) {
  auto decoded = hex_decode(hex_str);
  if (!decoded) {
    return {};
  }
  return wm_apply_sbox(*decoded, sbox, pad_char);
}

std::string wm_xor_cipher_la(std::string_view text) {
  std::vector<int> g(text.size());
  for (std::size_t q = 0; q < text.size(); ++q) {
    const int ch = static_cast<int>(static_cast<std::int8_t>(text[q]));
    const int k = kWatchmanKey[q % kWatchmanKey.size()];
    const int x = cast_to_signed(ch ^ k);
    g[q] = cast_to_signed(-x);
  }
  return ints_to_hex(g);
}

}

std::string WeapiPayload::to_form_body() const {
  return "params=" + url_encode(params) +
         "&encSecKey=" + url_encode(enc_sec_key);
}

Result<std::string> weapi_aes_encrypt(std::string_view text,
                                      std::string_view key16) {
  if (key16.size() != 16) {
    return make_error(Errc::InvalidArgument, "WEAPI AES key must be 16 bytes");
  }
  BMN_TRY_ASSIGN(
      const auto enc,
      aes_cbc_encrypt(as_bytes(key16), as_bytes(kWeapiIv), as_bytes(text)));
  return base64_encode(enc);
}

Result<std::string> weapi_aes_decrypt(std::string_view base64_cipher,
                                      std::string_view key16) {
  if (key16.size() != 16) {
    return make_error(Errc::InvalidArgument, "WEAPI AES key must be 16 bytes");
  }
  BMN_TRY_ASSIGN(const auto raw, base64_decode(base64_cipher));
  BMN_TRY_ASSIGN(const auto plain,
                 aes_cbc_decrypt(as_bytes(key16), as_bytes(kWeapiIv), raw));
  return std::string(reinterpret_cast<const char *>(plain.data()),
                     plain.size());
}

Result<WeapiPayload> weapi_encrypt(std::string_view json_text) {
  BMN_TRY_ASSIGN(const auto first,
                 weapi_aes_encrypt(json_text, kWeapiPresetKey));
  BMN_TRY_ASSIGN(auto second, weapi_aes_encrypt(first, kWeapiSecondKey));
  WeapiPayload out{};
  out.params = std::move(second);
  out.enc_sec_key = std::string(kWeapiEncSecKey);
  return out;
}

Result<std::string> eapi_encrypt_params(std::string_view plain_text) {
  BMN_TRY_ASSIGN(const auto enc,
                 aes_ecb_encrypt(as_bytes(kEapiKey), as_bytes(plain_text)));
  return hex_encode(enc, true);
}

Result<std::string> eapi_decrypt_params(std::string_view hex_cipher) {
  BMN_TRY_ASSIGN(const auto raw, hex_decode(hex_cipher));
  BMN_TRY_ASSIGN(const auto plain, aes_ecb_decrypt(as_bytes(kEapiKey), raw));
  return std::string(reinterpret_cast<const char *>(plain.data()),
                     plain.size());
}

Result<std::string> eapi_encrypt_request(std::string_view api_path,
                                         std::string_view json_payload) {
  const std::string sign_input = "nobody" + std::string(api_path) + "use" +
                                 std::string(json_payload) + "md5forencrypt";
  const std::string digest = md5_hex(sign_input, false);
  const std::string plain = std::string(api_path) + "-36cd479b6b5-" +
                            std::string(json_payload) + "-36cd479b6b5-" +
                            digest;
  BMN_TRY_ASSIGN(const auto hex_params, eapi_encrypt_params(plain));
  return "params=" + hex_params;
}

Result<EapiDecryptedResponse>
eapi_decrypt_response(std::span<const std::uint8_t> cipher_bytes) {
  BMN_TRY_ASSIGN(auto decrypted,
                 aes_ecb_decrypt(as_bytes(kEapiKey), cipher_bytes));
  EapiDecryptedResponse res{};
  if (is_gzip_compressed(decrypted)) {
    BMN_TRY_ASSIGN(auto inflated, gzip_decompress(decrypted));
    res.body = std::move(inflated);
    res.compressed = true;
  } else {
    res.body = std::move(decrypted);
    res.compressed = false;
  }
  return res;
}

Result<std::vector<std::uint8_t>>
eapi_encrypt_response(std::span<const std::uint8_t> plain_bytes,
                      bool compress) {
  if (compress) {
    BMN_TRY_ASSIGN(const auto gz, gzip_compress(plain_bytes));
    return aes_ecb_encrypt(as_bytes(kEapiKey), gz);
  }
  return aes_ecb_encrypt(as_bytes(kEapiKey), plain_bytes);
}

XeapiPublicKey xeapi_default_public_key() {
  constexpr std::string_view kSkAlphabet =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  XeapiPublicKey pk{};
  pk.public_key = "g6b/SolRphcwBfaG6H1mkNT9ON7eOcuzr5zCVy+j9kM=";
  pk.version = "3000000010000";
  pk.sk = random_string(8, kSkAlphabet) + std::to_string(now_ms);
  pk.next_update_time = 1819684155000LL;
  return pk;
}

std::span<const std::uint8_t, 32> xeapi_pc_static_key() noexcept {
  return kXeapiPcStaticKey;
}

std::span<const std::uint8_t, 32> xeapi_legacy_key() noexcept {
  return kXeapiLegacyKey;
}

std::vector<std::uint8_t> xeapi_transform(std::span<const std::uint8_t> data,
                                          std::span<const std::uint8_t> pad16) {
  std::vector<std::uint8_t> pad;
  if (pad16.size() == 16) {
    pad.assign(pad16.begin(), pad16.end());
  } else {
    pad = random_bytes(16);
  }

  std::vector<std::uint8_t> masked(data.size());
  for (std::size_t i = 0; i < data.size(); ++i) {
    masked[i] = static_cast<std::uint8_t>(data[i] ^ pad[i & 0x0fU]);
  }

  const std::string encoded = base64_encode(masked);
  const std::size_t rot =
      encoded.empty()
          ? 0
          : static_cast<std::size_t>(pad[0] & 0x0fU) % encoded.size();

  std::vector<std::uint8_t> out;
  out.reserve(16 + encoded.size());
  out.insert(out.end(), pad.begin(), pad.end());
  out.insert(out.end(), encoded.begin() + static_cast<std::ptrdiff_t>(rot),
             encoded.end());
  out.insert(out.end(), encoded.begin(),
             encoded.begin() + static_cast<std::ptrdiff_t>(rot));
  return out;
}

Result<std::vector<std::uint8_t>>
xeapi_untransform(std::span<const std::uint8_t> transformed) {
  if (transformed.size() < 16) {
    return make_error(Errc::CryptoFailure,
                      "XEAPI transformed buffer too short");
  }
  const auto pad = transformed.subspan(0, 16);
  const auto rest = transformed.subspan(16);
  std::string rotated(reinterpret_cast<const char *>(rest.data()), rest.size());

  std::string encoded;
  if (!rotated.empty()) {
    const std::size_t rot =
        static_cast<std::size_t>(pad[0] & 0x0fU) % rotated.size();
    const std::size_t split = rotated.size() - rot;
    encoded = rotated.substr(split) + rotated.substr(0, split);
  }

  BMN_TRY_ASSIGN(auto masked, base64_decode(encoded));
  for (std::size_t i = 0; i < masked.size(); ++i) {
    masked[i] ^= pad[i & 0x0fU];
  }
  return masked;
}

Result<std::vector<std::uint8_t>>
xeapi_ecc_seal(std::span<const std::uint8_t> plaintext,
               std::string_view peer_public_key_b64) {
  BMN_TRY_ASSIGN(const auto peer_pub_vec, base64_decode(peer_public_key_b64));
  if (peer_pub_vec.size() != 32) {
    return make_error(Errc::InvalidArgument,
                      "XEAPI peer public key must be 32 bytes");
  }

  const auto eph_priv_vec = random_bytes(32);
  std::span<const std::uint8_t, 32> eph_priv(eph_priv_vec.data(), 32);
  std::span<const std::uint8_t, 32> peer_pub(peer_pub_vec.data(), 32);

  const auto eph_pub = x25519_public_from_private(eph_priv);
  BMN_TRY_ASSIGN(const auto shared, x25519_shared_secret(eph_priv, peer_pub));

  const auto gcm_key = hkdf_sha256(shared, {}, eph_pub, 16);
  const auto iv = random_bytes(12);
  BMN_TRY_ASSIGN(const auto sealed,
                 aes_gcm_encrypt(gcm_key, iv, {}, plaintext));

  std::vector<std::uint8_t> out;
  out.reserve(32 + 12 + sealed.ciphertext.size() + 16);
  out.insert(out.end(), eph_pub.begin(), eph_pub.end());
  out.insert(out.end(), iv.begin(), iv.end());
  out.insert(out.end(), sealed.ciphertext.begin(), sealed.ciphertext.end());
  out.insert(out.end(), sealed.tag.begin(), sealed.tag.end());
  return out;
}

Result<std::string> xeapi_encrypt_request(std::string_view form_body,
                                          std::string_view query_string,
                                          const XeapiPublicKey &pubkey,
                                          const XeapiSession &session,
                                          std::string_view os_name) {
  nlohmann::json inner;
  inner["method"] = "POST";
  inner["body"] = base64_encode(form_body);
  if (!query_string.empty()) {
    inner["queryString"] = std::string(query_string);
  }
  const std::string inner_str = inner.dump();

  std::vector<std::uint8_t> dyn_key;
  std::string sid;
  const std::size_t key_len = session.session_key.size();
  if (!session.session_id.empty() &&
      (key_len == 16 || key_len == 24 || key_len == 32)) {
    dyn_key.assign(session.session_key.begin(), session.session_key.end());
    sid = session.session_id;
  } else {
    dyn_key = random_bytes(16);
  }

  BMN_TRY_ASSIGN(const auto outer_enc,
                 aes_ecb_encrypt(kXeapiPcStaticKey, as_bytes(inner_str)));
  const auto transformed = xeapi_transform(outer_enc);
  BMN_TRY_ASSIGN(const auto cipher_b, aes_ecb_encrypt(dyn_key, transformed));

  const std::string s_plain =
      base64_encode(dyn_key) + "|" + std::string(os_name) + "|" + pubkey.sk;
  BMN_TRY_ASSIGN(const auto cipher_s,
                 xeapi_ecc_seal(as_bytes(s_plain), pubkey.public_key));

  const std::string r_plain = pubkey.version + "|" + sid;
  BMN_TRY_ASSIGN(const auto cipher_r,
                 aes_ecb_encrypt(kXeapiPcStaticKey, as_bytes(r_plain)));

  return "B=" + url_encode(base64_encode(cipher_b)) +
         "&S=" + url_encode(base64_encode(cipher_s)) +
         "&R=" + url_encode(base64_encode(cipher_r));
}

Result<std::pair<std::string, std::string>>
xeapi_decrypt_session(std::span<const std::uint8_t> cipher_r,
                      std::span<const std::uint8_t> static_key) {
  std::vector<std::uint8_t> plain;
  if (!static_key.empty()) {
    BMN_TRY_ASSIGN(plain, aes_ecb_decrypt(static_key, cipher_r));
  } else {
    auto first = aes_ecb_decrypt(kXeapiPcStaticKey, cipher_r);
    if (first) {
      plain = std::move(*first);
    } else {
      BMN_TRY_ASSIGN(plain, aes_ecb_decrypt(kXeapiLegacyKey, cipher_r));
    }
  }

  std::string text(reinterpret_cast<const char *>(plain.data()), plain.size());
  const auto bar = text.find('|');
  if (bar == std::string::npos) {
    return std::make_pair(std::move(text), std::string{});
  }
  return std::make_pair(text.substr(0, bar), text.substr(bar + 1));
}

Result<std::vector<std::uint8_t>>
xeapi_decrypt_request(std::span<const std::uint8_t> cipher_b,
                      std::span<const std::uint8_t> dynamic_key,
                      std::span<const std::uint8_t> static_key) {
  BMN_TRY_ASSIGN(const auto transformed,
                 aes_ecb_decrypt(dynamic_key, cipher_b));
  BMN_TRY_ASSIGN(const auto outer_enc, xeapi_untransform(transformed));
  if (!static_key.empty()) {
    return aes_ecb_decrypt(static_key, outer_enc);
  }
  auto first = aes_ecb_decrypt(kXeapiPcStaticKey, outer_enc);
  if (first) {
    return first;
  }
  return aes_ecb_decrypt(kXeapiLegacyKey, outer_enc);
}

std::string xeapi_sign_pubkey_request(std::string_view timestamp,
                                      std::string_view nonce) {
  const std::string msg = std::string(timestamp) + std::string(nonce);
  const auto mac = hmac_sha256(as_bytes(kXeapiSignKeyB64), as_bytes(msg));
  return base64_encode(mac);
}

std::string xeapi_build_pubkey_request(std::string_view current_version,
                                       std::string_view request_type) {
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const std::string ts = std::to_string(now_ms);
  const std::string nonce = random_string(16, "0123456789");
  const std::string sig = xeapi_sign_pubkey_request(ts, nonce);

  nlohmann::json req;
  req["currentKeyVersion"] =
      current_version.empty() ? "3000000010000" : std::string(current_version);
  req["nonce"] = nonce;
  req["requestType"] =
      request_type.empty() ? "active" : std::string(request_type);
  req["signature"] = sig;
  req["timestamp"] = ts;
  return req.dump();
}

Result<XeapiPublicKey>
xeapi_parse_pubkey_response(std::string_view response_json,
                            std::span<const std::uint8_t> static_key) {
  const auto doc = nlohmann::json::parse(response_json.begin(),
                                         response_json.end(), nullptr, false);
  if (doc.is_discarded() || !doc.is_object()) {
    return make_error(Errc::JsonParseError,
                      "Invalid XEAPI pubkey response JSON");
  }
  if (!doc.contains("data") || !doc["data"].is_object()) {
    return make_error(Errc::ApiError,
                      "Missing data field in XEAPI pubkey response");
  }
  const auto &d = doc["data"];
  if (!d.contains("encryptedData") || !d["encryptedData"].is_string()) {
    return make_error(Errc::ApiError, "Missing encryptedData in pubkey data");
  }
  const std::string enc_b64 = d["encryptedData"].get<std::string>();

  if (d.contains("signature") && d["signature"].is_string() &&
      d.contains("timestamp")) {
    const std::string srv_sig = d["signature"].get<std::string>();
    const std::string ts_str =
        d["timestamp"].is_string()
            ? d["timestamp"].get<std::string>()
            : std::to_string(d["timestamp"].get<std::int64_t>());
    const std::string sig1 = xeapi_sign_pubkey_request(ts_str, enc_b64);
    const std::string sig2 = xeapi_sign_pubkey_request(enc_b64, ts_str);
    if (!srv_sig.empty() && srv_sig != sig1 && srv_sig != sig2) {
      return make_error(Errc::CryptoFailure,
                        "XEAPI pubkey response signature mismatch");
    }
  }

  BMN_TRY_ASSIGN(const auto cipher, base64_decode(enc_b64));
  std::vector<std::uint8_t> plain;
  if (!static_key.empty()) {
    BMN_TRY_ASSIGN(plain, aes_ecb_decrypt(static_key, cipher));
  } else {
    auto first = aes_ecb_decrypt(kXeapiPcStaticKey, cipher);
    if (first) {
      plain = std::move(*first);
    } else {
      BMN_TRY_ASSIGN(plain, aes_ecb_decrypt(kXeapiLegacyKey, cipher));
    }
  }

  const auto inner =
      nlohmann::json::parse(plain.begin(), plain.end(), nullptr, false);
  if (inner.is_discarded() || !inner.is_object()) {
    return make_error(Errc::JsonParseError,
                      "Invalid decrypted XEAPI pubkey JSON");
  }

  XeapiPublicKey pk{};
  if (inner.contains("publicKey") && inner["publicKey"].is_string()) {
    pk.public_key = inner["publicKey"].get<std::string>();
  }
  if (inner.contains("version")) {
    pk.version = inner["version"].is_string()
                     ? inner["version"].get<std::string>()
                     : std::to_string(inner["version"].get<std::int64_t>());
  }
  if (inner.contains("sk") && inner["sk"].is_string()) {
    pk.sk = inner["sk"].get<std::string>();
  }
  if (inner.contains("nextUpdateTime") &&
      inner["nextUpdateTime"].is_number_integer()) {
    pk.next_update_time = inner["nextUpdateTime"].get<std::int64_t>();
  }
  if (pk.public_key.empty()) {
    return make_error(Errc::ApiError, "Decrypted XEAPI publicKey is empty");
  }
  return pk;
}

std::string cloudmusic_dll_encode_id(std::string_view device_id) {
  std::vector<std::uint8_t> xored(device_id.size());
  for (std::size_t i = 0; i < device_id.size(); ++i) {
    xored[i] = static_cast<std::uint8_t>(
        static_cast<std::uint8_t>(device_id[i]) ^
        static_cast<std::uint8_t>(kIdXorKey1[i % kIdXorKey1.size()]));
  }
  const auto digest = md5_bytes(xored);
  std::string encoded = base64_encode(digest);
  std::replace(encoded.begin(), encoded.end(), '+', '-');
  std::replace(encoded.begin(), encoded.end(), '/', '_');
  return encoded;
}

std::string anonymous_username(std::string_view device_id) {
  const std::string dev = device_id.empty() ? random_string(6, kBase64Alphabet)
                                            : std::string(device_id);
  const std::string raw = dev + " " + cloudmusic_dll_encode_id(dev);
  return base64_encode(raw);
}

std::string watchman_generate_otp() {
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const int c = static_cast<int>(now_ms / 4294967296LL);
  const int d = static_cast<int>(now_ms % 4294967296LL);

  const auto e_arr = cast_to_multi_signed(c);
  const auto d_arr = cast_to_multi_signed(d);

  std::array<int, 8> c_arr{};
  std::copy(e_arr.begin(), e_arr.end(), c_arr.begin());
  std::copy(d_arr.begin(), d_arr.end(), c_arr.begin() + 4);

  const auto rnd = random_bytes(8);
  std::array<int, 8> d_random{};
  for (std::size_t i = 0; i < 8; ++i) {
    d_random[i] = cast_to_signed(rnd[i]);
  }

  std::array<int, 16> edit_e{};
  for (int g = 0; g < 16; ++g) {
    const int f = g / 2;
    if (g % 2 == 0) {
      edit_e[g] = ((d_random[f] & 16) >> 4) | ((d_random[f] & 32) >> 3) |
                  ((d_random[f] & 64) >> 2) | ((d_random[f] & 128) >> 1) |
                  ((c_arr[f] & 16) >> 3) | ((c_arr[f] & 32) >> 2) |
                  ((c_arr[f] & 64) >> 1) | (c_arr[f] & 128);
    } else {
      edit_e[g] = (d_random[f] & 1) | ((d_random[f] & 2) << 1) |
                  ((d_random[f] & 4) << 2) | ((d_random[f] & 8) << 3) |
                  ((c_arr[f] & 1) << 1) | ((c_arr[f] & 2) << 2) |
                  ((c_arr[f] & 4) << 3) | ((c_arr[f] & 8) << 4);
    }
    edit_e[g] = cast_to_signed(edit_e[g]);
  }

  const std::string edit_hex = ints_to_hex(edit_e);
  const std::string c_hash_hex =
      md5_hex(edit_hex + std::string(kWatchmanSalt1), false);
  const std::string combined_hex = c_hash_hex.substr(0, 16) + edit_hex;
  return wm_map_hex_string(combined_hex, kBase64Alphabet, '=');
}

std::string watchman_generate_token(std::string_view otp,
                                    std::string_view did) {
  const std::string c =
      otp.empty() ? watchman_generate_otp() : std::string(otp);
  const std::string resolved_did =
      did.empty() ? resolve_watchman_did() : std::string(did);
  const std::string t = "1" + resolved_did + c + std::string(kWatchmanSalt2);
  const std::string t_hex = md5_hex(t, false);
  const std::string mapped_t = wm_map_hex_string(t_hex, kBase64Alphabet, '=');
  const std::string json_str = "{\"r\":1,\"d\":\"" + resolved_did +
                               "\",\"b\":\"" + c + "\",\"t\":\"" + mapped_t +
                               "\"}";
  return wm_xor_cipher_la(json_str);
}

}
}
