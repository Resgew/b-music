#include <core/crypto/crypto.hpp>

#include <array>
#include <cstring>

namespace b_music_base_ncm::crypto {

namespace {

constexpr std::uint32_t rotl32(std::uint32_t x, unsigned int n) noexcept {
  return (x << n) | (x >> (32U - n));
}

constexpr std::uint32_t rotr32(std::uint32_t x, unsigned int n) noexcept {
  return (x >> n) | (x << (32U - n));
}

constexpr std::array<std::uint32_t, 64> kMd5K = {
    0xd76aa478U, 0xe8c7b756U, 0x242070dbU, 0xc1bdceeeU, 0xf57c0fafU,
    0x4787c62aU, 0xa8304613U, 0xfd469501U, 0x698098d8U, 0x8b44f7afU,
    0xffff5bb1U, 0x895cd7beU, 0x6b901122U, 0xfd987193U, 0xa679438eU,
    0x49b40821U, 0xf61e2562U, 0xc040b340U, 0x265e5a51U, 0xe9b6c7aaU,
    0xd62f105dU, 0x02441453U, 0xd8a1e681U, 0xe7d3fbc8U, 0x21e1cde6U,
    0xc33707d6U, 0xf4d50d87U, 0x455a14edU, 0xa9e3e905U, 0xfcefa3f8U,
    0x676f02d9U, 0x8d2a4c8aU, 0xfffa3942U, 0x8771f681U, 0x6d9d6122U,
    0xfde5380cU, 0xa4beea44U, 0x4bdecfa9U, 0xf6bb4b60U, 0xbebfbc70U,
    0x289b7ec6U, 0xeaa127faU, 0xd4ef3085U, 0x04881d05U, 0xd9d4d039U,
    0xe6db99e5U, 0x1fa27cf8U, 0xc4ac5665U, 0xf4292244U, 0x432aff97U,
    0xab9423a7U, 0xfc93a039U, 0x655b59c3U, 0x8f0ccc92U, 0xffeff47dU,
    0x85845dd1U, 0x6fa87e4fU, 0xfe2ce6e0U, 0xa3014314U, 0x4e0811a1U,
    0xf7537e82U, 0xbd3af235U, 0x2ad7d2bbU, 0xeb86d391U};

constexpr std::array<unsigned int, 64> kMd5S = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

void md5_block(std::array<std::uint32_t, 4> &state,
               const std::uint8_t block[64],
               std::uint32_t third_round_constant) noexcept {
  std::uint32_t m[16]{};
  for (int i = 0; i < 16; ++i) {
    m[i] = static_cast<std::uint32_t>(block[i * 4]) |
           (static_cast<std::uint32_t>(block[i * 4 + 1]) << 8U) |
           (static_cast<std::uint32_t>(block[i * 4 + 2]) << 16U) |
           (static_cast<std::uint32_t>(block[i * 4 + 3]) << 24U);
  }

  std::uint32_t a = state[0];
  std::uint32_t b = state[1];
  std::uint32_t c = state[2];
  std::uint32_t d = state[3];

  for (unsigned int i = 0; i < 64; ++i) {
    std::uint32_t f = 0;
    unsigned int g = 0;
    if (i < 16) {
      f = (b & c) | ((~b) & d);
      g = i;
    } else if (i < 32) {
      f = (d & b) | ((~d) & c);
      g = (5U * i + 1U) % 16U;
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (3U * i + 5U) % 16U;
    } else {
      f = c ^ (b | (~d));
      g = (7U * i) % 16U;
    }
    const auto constant = i == 32 ? third_round_constant : kMd5K[i];
    f = f + a + constant + m[g];
    a = d;
    d = c;
    c = b;
    b = b + rotl32(f, kMd5S[i]);
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
}

constexpr std::array<std::uint32_t, 64> kSha256K = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

void sha256_block(std::array<std::uint32_t, 8> &state,
                  const std::uint8_t block[64]) noexcept {
  std::uint32_t w[64]{};
  for (int i = 0; i < 16; ++i) {
    w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24U) |
           (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16U) |
           (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8U) |
           static_cast<std::uint32_t>(block[i * 4 + 3]);
  }
  for (int i = 16; i < 64; ++i) {
    const std::uint32_t s0 =
        rotr32(w[i - 15], 7U) ^ rotr32(w[i - 15], 18U) ^ (w[i - 15] >> 3U);
    const std::uint32_t s1 =
        rotr32(w[i - 2], 17U) ^ rotr32(w[i - 2], 19U) ^ (w[i - 2] >> 10U);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }

  std::uint32_t a = state[0];
  std::uint32_t b = state[1];
  std::uint32_t c = state[2];
  std::uint32_t d = state[3];
  std::uint32_t e = state[4];
  std::uint32_t f = state[5];
  std::uint32_t g = state[6];
  std::uint32_t h = state[7];

  for (int i = 0; i < 64; ++i) {
    const std::uint32_t s1 = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
    const std::uint32_t ch = (e & f) ^ ((~e) & g);
    const std::uint32_t temp1 = h + s1 + ch + kSha256K[i] + w[i];
    const std::uint32_t s0 = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
    const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const std::uint32_t temp2 = s0 + maj;

    h = g;
    g = f;
    f = e;
    e = d + temp1;
    d = c;
    c = b;
    b = a;
    a = temp1 + temp2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

std::array<std::uint8_t, 16>
md5_digest(std::span<const std::uint8_t> data,
           std::uint32_t third_round_constant) noexcept {
  std::array<std::uint32_t, 4> state = {0x67452301U, 0xefcdab89U, 0x98badcfeU,
                                        0x10325476U};

  std::size_t offset = 0;
  while (offset + 64 <= data.size()) {
    md5_block(state, data.data() + offset, third_round_constant);
    offset += 64;
  }

  std::uint8_t tail[128]{};
  const std::size_t rem = data.size() - offset;
  if (rem > 0) {
    std::memcpy(tail, data.data() + offset, rem);
  }
  tail[rem] = 0x80U;

  const std::size_t total_tail = (rem < 56) ? 64 : 128;
  const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;
  for (int i = 0; i < 8; ++i) {
    tail[total_tail - 8 + i] =
        static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xffULL);
  }

  md5_block(state, tail, third_round_constant);
  if (total_tail == 128) {
    md5_block(state, tail + 64, third_round_constant);
  }

  std::array<std::uint8_t, 16> out{};
  for (int i = 0; i < 4; ++i) {
    out[i * 4] = static_cast<std::uint8_t>(state[i] & 0xffU);
    out[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 8U) & 0xffU);
    out[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 16U) & 0xffU);
    out[i * 4 + 3] = static_cast<std::uint8_t>((state[i] >> 24U) & 0xffU);
  }
  return out;
}

}

std::array<std::uint8_t, 16>
md5_bytes(std::span<const std::uint8_t> data) noexcept {
  return md5_digest(data, kMd5K[32]);
}

std::string gdstudio_signature(std::int64_t song_id, std::int64_t time) {
  const auto payload = std::to_string(time).substr(0, 9) +
                       "|music.gdstudio.xyz|20261106|" +
                       std::to_string(song_id);
  const auto digest = md5_digest(
      {reinterpret_cast<const std::uint8_t *>(payload.data()), payload.size()},
      0x59951e3eU);
  return hex_encode(std::span(digest).last<4>(), true);
}

std::array<std::uint8_t, 16> md5_bytes(std::string_view text) noexcept {
  return md5_bytes(std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t *>(text.data()), text.size()));
}

std::string md5_hex(std::span<const std::uint8_t> data, bool upper) {
  auto digest = md5_bytes(data);
  return hex_encode(digest, upper);
}

std::string md5_hex(std::string_view text, bool upper) {
  auto digest = md5_bytes(text);
  return hex_encode(digest, upper);
}

std::array<std::uint8_t, 32>
sha256_bytes(std::span<const std::uint8_t> data) noexcept {
  std::array<std::uint32_t, 8> state = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U,
                                        0xa54ff53aU, 0x510e527fU, 0x9b05688cU,
                                        0x1f83d9abU, 0x5be0cd19U};

  std::size_t offset = 0;
  while (offset + 64 <= data.size()) {
    sha256_block(state, data.data() + offset);
    offset += 64;
  }

  std::uint8_t tail[128]{};
  const std::size_t rem = data.size() - offset;
  if (rem > 0) {
    std::memcpy(tail, data.data() + offset, rem);
  }
  tail[rem] = 0x80U;

  const std::size_t total_tail = (rem < 56) ? 64 : 128;
  const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;
  for (int i = 0; i < 8; ++i) {
    tail[total_tail - 1 - i] =
        static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xffULL);
  }

  sha256_block(state, tail);
  if (total_tail == 128) {
    sha256_block(state, tail + 64);
  }

  std::array<std::uint8_t, 32> out{};
  for (int i = 0; i < 8; ++i) {
    out[i * 4] = static_cast<std::uint8_t>((state[i] >> 24U) & 0xffU);
    out[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 16U) & 0xffU);
    out[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 8U) & 0xffU);
    out[i * 4 + 3] = static_cast<std::uint8_t>(state[i] & 0xffU);
  }
  return out;
}

std::array<std::uint8_t, 32> sha256_bytes(std::string_view text) noexcept {
  return sha256_bytes(std::span<const std::uint8_t>(
      reinterpret_cast<const std::uint8_t *>(text.data()), text.size()));
}

std::array<std::uint8_t, 32>
hmac_sha256(std::span<const std::uint8_t> key,
            std::span<const std::uint8_t> data) noexcept {
  std::array<std::uint8_t, 64> k_pad{};
  if (key.size() > 64) {
    const auto hashed = sha256_bytes(key);
    std::memcpy(k_pad.data(), hashed.data(), hashed.size());
  } else if (!key.empty()) {
    std::memcpy(k_pad.data(), key.data(), key.size());
  }

  std::vector<std::uint8_t> inner;
  inner.reserve(64 + data.size());
  for (std::size_t i = 0; i < 64; ++i) {
    inner.push_back(static_cast<std::uint8_t>(k_pad[i] ^ 0x36U));
  }
  inner.insert(inner.end(), data.begin(), data.end());
  const auto inner_hash = sha256_bytes(inner);

  std::array<std::uint8_t, 96> outer{};
  for (std::size_t i = 0; i < 64; ++i) {
    outer[i] = static_cast<std::uint8_t>(k_pad[i] ^ 0x5cU);
  }
  std::memcpy(outer.data() + 64, inner_hash.data(), 32);
  return sha256_bytes(outer);
}

std::vector<std::uint8_t> hkdf_sha256(std::span<const std::uint8_t> ikm,
                                      std::span<const std::uint8_t> salt,
                                      std::span<const std::uint8_t> info,
                                      std::size_t length) {
  std::array<std::uint8_t, 32> zero_salt{};
  const std::span<const std::uint8_t> effective_salt =
      salt.empty() ? std::span<const std::uint8_t>(zero_salt) : salt;
  const auto prk = hmac_sha256(effective_salt, ikm);

  std::vector<std::uint8_t> okm;
  okm.reserve(length);

  std::array<std::uint8_t, 32> prev{};
  std::size_t prev_len = 0;
  std::uint8_t counter = 1;

  while (okm.size() < length) {
    std::vector<std::uint8_t> msg;
    msg.reserve(prev_len + info.size() + 1);
    for (std::size_t k = 0; k < prev_len; ++k) {
      msg.push_back(prev[k]);
    }
    for (std::uint8_t b : info) {
      msg.push_back(b);
    }
    msg.push_back(counter);

    prev = hmac_sha256(prk, msg);
    prev_len = prev.size();

    const std::size_t take = (length - okm.size() < prev.size())
                                 ? (length - okm.size())
                                 : prev.size();
    okm.insert(okm.end(), prev.begin(), prev.begin() + take);
    ++counter;
  }

  return okm;
}

namespace {

void sha1_block(std::array<std::uint32_t, 5> &state,
                const std::uint8_t block[64]) noexcept {
  std::uint32_t w[80]{};
  for (int i = 0; i < 16; ++i) {
    w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24U) |
           (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16U) |
           (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8U) |
           static_cast<std::uint32_t>(block[i * 4 + 3]);
  }
  for (int i = 16; i < 80; ++i) {
    w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1U);
  }

  std::uint32_t a = state[0];
  std::uint32_t b = state[1];
  std::uint32_t c = state[2];
  std::uint32_t d = state[3];
  std::uint32_t e = state[4];

  for (int i = 0; i < 80; ++i) {
    std::uint32_t f = 0;
    std::uint32_t k = 0;
    if (i < 20) {
      f = (b & c) | ((~b) & d);
      k = 0x5a827999U;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1U;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdcU;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6U;
    }
    const std::uint32_t temp = rotl32(a, 5U) + f + e + k + w[i];
    e = d;
    d = c;
    c = rotl32(b, 30U);
    b = a;
    a = temp;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
}

}

std::array<std::uint8_t, 20>
sha1_bytes(std::span<const std::uint8_t> data) noexcept {
  std::array<std::uint32_t, 5> state = {0x67452301U, 0xefcdab89U, 0x98badcfeU,
                                        0x10325476U, 0xc3d2e1f0U};
  const std::size_t full_blocks = data.size() / 64U;
  for (std::size_t i = 0; i < full_blocks; ++i) {
    sha1_block(state, data.data() + i * 64U);
  }

  std::uint8_t tail[128]{};
  const std::size_t rem = data.size() % 64U;
  if (rem > 0) {
    std::memcpy(tail, data.data() + full_blocks * 64U, rem);
  }
  tail[rem] = 0x80U;

  const std::size_t pad_blocks = (rem < 56U) ? 1U : 2U;
  const std::uint64_t bit_len = static_cast<std::uint64_t>(data.size()) * 8ULL;
  const std::size_t len_off = pad_blocks * 64U - 8U;
  for (int i = 0; i < 8; ++i) {
    tail[len_off + static_cast<std::size_t>(i)] =
        static_cast<std::uint8_t>((bit_len >> ((7 - i) * 8)) & 0xffU);
  }
  for (std::size_t b = 0; b < pad_blocks; ++b) {
    sha1_block(state, tail + b * 64U);
  }

  std::array<std::uint8_t, 20> out{};
  for (std::size_t i = 0; i < 5; ++i) {
    out[i * 4] = static_cast<std::uint8_t>((state[i] >> 24U) & 0xffU);
    out[i * 4 + 1] = static_cast<std::uint8_t>((state[i] >> 16U) & 0xffU);
    out[i * 4 + 2] = static_cast<std::uint8_t>((state[i] >> 8U) & 0xffU);
    out[i * 4 + 3] = static_cast<std::uint8_t>(state[i] & 0xffU);
  }
  return out;
}

std::array<std::uint8_t, 20> sha1_bytes(std::string_view text) noexcept {
  return sha1_bytes(
      {reinterpret_cast<const std::uint8_t *>(text.data()), text.size()});
}

}
