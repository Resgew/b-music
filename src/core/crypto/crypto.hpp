#pragma once

#include <core/base/error.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace b_music_base_ncm::crypto {

std::array<std::uint8_t, 16>
md5_bytes(std::span<const std::uint8_t> data) noexcept;
std::array<std::uint8_t, 16> md5_bytes(std::string_view text) noexcept;
std::string md5_hex(std::span<const std::uint8_t> data, bool upper = false);
std::string md5_hex(std::string_view text, bool upper = false);
std::string gdstudio_signature(std::int64_t song_id, std::int64_t time);

std::array<std::uint8_t, 20>
sha1_bytes(std::span<const std::uint8_t> data) noexcept;
std::array<std::uint8_t, 20> sha1_bytes(std::string_view text) noexcept;

std::array<std::uint8_t, 32>
sha256_bytes(std::span<const std::uint8_t> data) noexcept;
std::array<std::uint8_t, 32> sha256_bytes(std::string_view text) noexcept;
std::array<std::uint8_t, 32>
hmac_sha256(std::span<const std::uint8_t> key,
            std::span<const std::uint8_t> data) noexcept;
std::vector<std::uint8_t> hkdf_sha256(std::span<const std::uint8_t> ikm,
                                      std::span<const std::uint8_t> salt,
                                      std::span<const std::uint8_t> info,
                                      std::size_t length);

Result<std::vector<std::uint8_t>>
aes_ecb_encrypt(std::span<const std::uint8_t> key,
                std::span<const std::uint8_t> plaintext);
Result<std::vector<std::uint8_t>>
aes_ecb_decrypt(std::span<const std::uint8_t> key,
                std::span<const std::uint8_t> ciphertext);
Result<std::vector<std::uint8_t>>
aes_cbc_encrypt(std::span<const std::uint8_t> key,
                std::span<const std::uint8_t> iv,
                std::span<const std::uint8_t> plaintext);
Result<std::vector<std::uint8_t>>
aes_cbc_decrypt(std::span<const std::uint8_t> key,
                std::span<const std::uint8_t> iv,
                std::span<const std::uint8_t> ciphertext);

struct AesGcmSealed {
  std::vector<std::uint8_t> ciphertext;
  std::array<std::uint8_t, 16> tag{};
};

Result<AesGcmSealed> aes_gcm_encrypt(std::span<const std::uint8_t> key,
                                     std::span<const std::uint8_t> iv,
                                     std::span<const std::uint8_t> aad,
                                     std::span<const std::uint8_t> plaintext);
Result<std::vector<std::uint8_t>> aes_gcm_decrypt(
    std::span<const std::uint8_t> key, std::span<const std::uint8_t> iv,
    std::span<const std::uint8_t> aad, std::span<const std::uint8_t> ciphertext,
    std::span<const std::uint8_t> tag);

std::array<std::uint8_t, 32>
x25519_public_from_private(std::span<const std::uint8_t, 32> priv_key) noexcept;
Result<std::array<std::uint8_t, 32>>
x25519_shared_secret(std::span<const std::uint8_t, 32> priv_key,
                     std::span<const std::uint8_t, 32> peer_pub_key);

std::vector<std::uint8_t> random_bytes(std::size_t count);
std::string random_string(std::size_t length, std::string_view alphabet);

std::string base64_encode(std::span<const std::uint8_t> data);
std::string base64_encode(std::string_view text);
Result<std::vector<std::uint8_t>> base64_decode(std::string_view encoded);
std::string safe_base64_encode(std::span<const std::uint8_t> data);
Result<std::vector<std::uint8_t>> safe_base64_decode(std::string_view encoded);

std::string hex_encode(std::span<const std::uint8_t> data, bool upper = false);
Result<std::vector<std::uint8_t>> hex_decode(std::string_view hex);
std::string url_encode(std::string_view value);
std::string url_decode(std::string_view value);

Result<std::vector<std::uint8_t>>
gzip_compress(std::span<const std::uint8_t> data);
Result<std::vector<std::uint8_t>>
gzip_decompress(std::span<const std::uint8_t> data);
Result<std::vector<std::uint8_t>>
zlib_compress(std::span<const std::uint8_t> data);
bool is_gzip_compressed(std::span<const std::uint8_t> data) noexcept;

std::vector<std::uint8_t>
kuwo_des_encrypt_ksing(std::span<const std::uint8_t> src,
                       std::span<const std::uint8_t> key);
std::vector<std::uint8_t>
kuwo_des_decrypt_ksing(std::span<const std::uint8_t> src,
                       std::span<const std::uint8_t> key);
std::span<const std::uint8_t> kuwo_secret_key() noexcept;

struct WeapiPayload {
  std::string params;
  std::string enc_sec_key;
  std::string to_form_body() const;
};

Result<std::string> weapi_aes_encrypt(std::string_view text,
                                      std::string_view key16);
Result<std::string> weapi_aes_decrypt(std::string_view base64_cipher,
                                      std::string_view key16);
Result<WeapiPayload> weapi_encrypt(std::string_view json_text);

Result<std::string> eapi_encrypt_params(std::string_view plain_text);
Result<std::string> eapi_decrypt_params(std::string_view hex_cipher);
Result<std::string> eapi_encrypt_request(std::string_view api_path,
                                         std::string_view json_payload);

struct EapiDecryptedResponse {
  std::vector<std::uint8_t> body;
  bool compressed = false;
};

Result<EapiDecryptedResponse>
eapi_decrypt_response(std::span<const std::uint8_t> cipher_bytes);
Result<std::vector<std::uint8_t>>
eapi_encrypt_response(std::span<const std::uint8_t> plain_bytes, bool compress);

struct XeapiPublicKey {
  std::string public_key;
  std::string version;
  std::string sk;
  std::int64_t next_update_time = 0;
};

struct XeapiSession {
  std::string session_id;
  std::string session_key;
};

XeapiPublicKey xeapi_default_public_key();
std::span<const std::uint8_t, 32> xeapi_pc_static_key() noexcept;
std::span<const std::uint8_t, 32> xeapi_legacy_key() noexcept;

std::vector<std::uint8_t>
xeapi_transform(std::span<const std::uint8_t> data,
                std::span<const std::uint8_t> pad16 = {});
Result<std::vector<std::uint8_t>>
xeapi_untransform(std::span<const std::uint8_t> transformed);

Result<std::vector<std::uint8_t>>
xeapi_ecc_seal(std::span<const std::uint8_t> plaintext,
               std::string_view peer_public_key_b64);

Result<std::string> xeapi_encrypt_request(std::string_view form_body,
                                          std::string_view query_string,
                                          const XeapiPublicKey &pubkey,
                                          const XeapiSession &session = {},
                                          std::string_view os_name = "pc");

Result<std::pair<std::string, std::string>>
xeapi_decrypt_session(std::span<const std::uint8_t> cipher_r,
                      std::span<const std::uint8_t> static_key = {});
Result<std::vector<std::uint8_t>>
xeapi_decrypt_request(std::span<const std::uint8_t> cipher_b,
                      std::span<const std::uint8_t> dynamic_key,
                      std::span<const std::uint8_t> static_key = {});

std::string xeapi_sign_pubkey_request(std::string_view timestamp,
                                      std::string_view nonce);
std::string
xeapi_build_pubkey_request(std::string_view current_version = "3000000010000",
                           std::string_view request_type = "active");
Result<XeapiPublicKey>
xeapi_parse_pubkey_response(std::string_view response_json,
                            std::span<const std::uint8_t> static_key = {});

std::string cloudmusic_dll_encode_id(std::string_view device_id);
std::string anonymous_username(std::string_view device_id = {});
std::string watchman_generate_otp();
std::string watchman_generate_token(std::string_view otp = {},
                                    std::string_view did = {});

}
