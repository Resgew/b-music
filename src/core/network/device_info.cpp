#include <core/crypto/crypto.hpp>
#include <core/network/device_info.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2ipdef.h>

#include <windows.h>

#include <iphlpapi.h>
#include <sddl.h>
#include <winioctl.h>
#else
#include <ifaddrs.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <net/if_dl.h>
#endif
#if defined(__linux__)
#include <filesystem>
#endif
#endif

namespace b_music_base_ncm {

namespace {

std::string trim_ascii_ws(std::string_view sv) {
  std::size_t first = 0;
  while (first < sv.size() &&
         std::isspace(static_cast<unsigned char>(sv[first])) != 0) {
    ++first;
  }
  std::size_t last = sv.size();
  while (last > first &&
         std::isspace(static_cast<unsigned char>(sv[last - 1])) != 0) {
    --last;
  }
  return std::string(sv.substr(first, last - first));
}

std::string lower_ascii_copy(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string sanitize_os_ver(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (char ch : raw) {
    if (ch == '(' || ch == ')') {
      continue;
    }
    if (ch == ' ' || ch == ',') {
      out.push_back('-');
    } else if (static_cast<unsigned char>(ch) >= 0x21U &&
               static_cast<unsigned char>(ch) <= 0x7eU && ch != ';') {
      out.push_back(ch);
    }
  }
  return out;
}

bool is_zero_mac(const std::array<std::uint8_t, 6> &mac) noexcept {
  return std::all_of(mac.begin(), mac.end(),
                     [](std::uint8_t b) { return b == 0; });
}

std::string format_mac_colon(const std::array<std::uint8_t, 6> &mac) {
  char buf[24]{};
  std::snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0],
                mac[1], mac[2], mac[3], mac[4], mac[5]);
  return buf;
}

std::string format_uuid_from_bytes(std::span<const std::uint8_t, 16> raw) {
  std::array<std::uint8_t, 16> b{};
  std::memcpy(b.data(), raw.data(), 16);
  b[6] = static_cast<std::uint8_t>((b[6] & 0x0fU) | 0x40U);
  b[8] = static_cast<std::uint8_t>((b[8] & 0x3fU) | 0x80U);
  char buf[40]{};
  std::snprintf(
      buf, sizeof(buf),
      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
      b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11],
      b[12], b[13], b[14], b[15]);
  return buf;
}

#if defined(_WIN32)

std::string wide_to_utf8(std::wstring_view w) {
  if (w.empty()) {
    return {};
  }
  const int needed =
      WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                          nullptr, 0, nullptr, nullptr);
  if (needed <= 0) {
    return {};
  }
  std::string out(static_cast<std::size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                      out.data(), needed, nullptr, nullptr);
  return out;
}

std::string query_reg_sz(HKEY root, const wchar_t *subkey,
                         const wchar_t *value_name) {
  wchar_t buf[256]{};
  DWORD bytes = sizeof(buf);
  const LSTATUS st =
      RegGetValueW(root, subkey, value_name,
                   RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, buf, &bytes);
  if (st != ERROR_SUCCESS) {
    return {};
  }
  return trim_ascii_ws(wide_to_utf8(buf));
}

bool query_primary_mac(std::array<std::uint8_t, 6> &out) {
  ULONG buf_len = 16384;
  std::vector<std::uint8_t> buffer(buf_len);
  auto *addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
  ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr,
                                  addrs, &buf_len);
  if (rc == ERROR_BUFFER_OVERFLOW) {
    buffer.resize(buf_len);
    addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr, addrs,
                              &buf_len);
  }
  if (rc != NO_ERROR) {
    return false;
  }

  std::array<std::uint8_t, 6> physical{};
  bool physical_wired = false;
  for (auto *cur = addrs; cur != nullptr; cur = cur->Next) {
    const bool wired = cur->IfType == IF_TYPE_ETHERNET_CSMACD;
    if (!wired && cur->IfType != IF_TYPE_IEEE80211) {
      continue;
    }
    MIB_IF_ROW2 row{};
    row.InterfaceLuid = cur->Luid;
    if (GetIfEntry2(&row) != NO_ERROR ||
        !row.InterfaceAndOperStatusFlags.HardwareInterface ||
        row.PhysicalAddressLength != 6) {
      continue;
    }
    std::array<std::uint8_t, 6> cand{};
    std::memcpy(cand.data(), row.PermanentPhysicalAddress, 6);
    if (is_zero_mac(cand) || (cand[0] & 0x02U) != 0) {
      continue;
    }
    if (is_zero_mac(physical) || (wired && !physical_wired) ||
        (wired == physical_wired && cand < physical)) {
      physical = cand;
      physical_wired = wired;
    }
  }
  if (!is_zero_mac(physical)) {
    out = physical;
    return true;
  }

  std::array<std::uint8_t, 6> fallback{};
  for (auto *cur = addrs; cur != nullptr; cur = cur->Next) {
    if (cur->PhysicalAddressLength != 6) {
      continue;
    }
    std::array<std::uint8_t, 6> cand{};
    std::memcpy(cand.data(), cur->PhysicalAddress, 6);
    if (is_zero_mac(cand)) {
      continue;
    }
    if (cur->IfType != IF_TYPE_SOFTWARE_LOOPBACK) {
      out = cand;
      return true;
    }
    if (is_zero_mac(fallback)) {
      fallback = cand;
    }
  }
  if (!is_zero_mac(fallback)) {
    out = fallback;
    return true;
  }
  return false;
}

std::string query_user_sid_string() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return {};
  }
  DWORD len = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &len);
  if (len == 0) {
    CloseHandle(token);
    return {};
  }
  std::vector<std::uint8_t> buf(len);
  std::string result;
  if (GetTokenInformation(token, TokenUser, buf.data(), len, &len)) {
    auto *tu = reinterpret_cast<const TOKEN_USER *>(buf.data());
    LPSTR sid_str = nullptr;
    if (ConvertSidToStringSidA(tu->User.Sid, &sid_str) && sid_str != nullptr) {
      result = sid_str;
      LocalFree(sid_str);
    }
  }
  CloseHandle(token);
  return result;
}

std::string query_disk_serial_ascii() {
  HANDLE h = CreateFileW(L"\\\\.\\PhysicalDrive0", 0,
                         FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    return {};
  }
  STORAGE_PROPERTY_QUERY query{};
  query.PropertyId = StorageDeviceProperty;
  query.QueryType = PropertyStandardQuery;

  std::array<std::uint8_t, 1024> out_buf{};
  DWORD returned = 0;
  std::string serial;
  if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                      out_buf.data(), static_cast<DWORD>(out_buf.size()),
                      &returned, nullptr) &&
      returned >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
    const auto *desc =
        reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR *>(out_buf.data());
    if (desc->SerialNumberOffset > 0 && desc->SerialNumberOffset < returned) {
      const char *raw = reinterpret_cast<const char *>(
          out_buf.data() + desc->SerialNumberOffset);
      const std::size_t max_len = returned - desc->SerialNumberOffset;
      const std::size_t len = strnlen(raw, max_len);
      serial = trim_ascii_ws(std::string_view(raw, len));
    }
  }
  CloseHandle(h);
  return serial;
}

std::string edition_from_product_type(DWORD pt) {
  switch (pt) {
  case 0x00000001U:
    return "Ultimate Edition";
  case 0x00000002U:
    return "Home Basic Edition";
  case 0x00000003U:
    return "Home Premium Edition";
  case 0x00000004U:
  case 0x0000001bU:
  case 0x00000046U:
    return "Enterprise Edition";
  case 0x00000006U:
    return "Business Edition";
  case 0x00000007U:
    return "Standard Edition";
  case 0x00000008U:
    return "Datacenter Edition";
  case 0x0000000bU:
    return "Starter Edition";
  case 0x00000030U:
  case 0x00000031U:
  case 0x000000a1U:
    return "Professional";
  case 0x00000062U:
    return "Home N";
  case 0x00000063U:
    return "Home China";
  case 0x00000064U:
    return "Home Single Language";
  case 0x00000065U:
    return "Home";
  case 0x00000079U:
  case 0x0000007aU:
    return "Education";
  default:
    return {};
  }
}

std::string detect_os_ver() {
  struct NtOsVersionInfoExW {
    ULONG dwOSVersionInfoSize;
    ULONG dwMajorVersion;
    ULONG dwMinorVersion;
    ULONG dwBuildNumber;
    ULONG dwPlatformId;
    WCHAR szCSDVersion[128];
    USHORT wServicePackMajor;
    USHORT wServicePackMinor;
    USHORT wSuiteMask;
    BYTE wProductType;
    BYTE wReserved;
  };
  using RtlGetVersionFn = LONG(WINAPI *)(NtOsVersionInfoExW *);

  ULONG major = 10;
  ULONG minor = 0;
  ULONG build = 19045;
  if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"); ntdll != nullptr) {
    auto fn = reinterpret_cast<RtlGetVersionFn>(
        GetProcAddress(ntdll, "RtlGetVersion"));
    if (fn != nullptr) {
      NtOsVersionInfoExW ver{};
      ver.dwOSVersionInfoSize = sizeof(ver);
      if (fn(&ver) == 0) {
        major = ver.dwMajorVersion;
        minor = ver.dwMinorVersion;
        build = ver.dwBuildNumber;
      }
    }
  }

  std::string win_name = "Windows 10";
  if (major > 10 || (major == 10 && build >= 22000)) {
    win_name = "Windows 11";
  } else if (major == 6 && minor == 3) {
    win_name = "Windows 8.1";
  } else if (major == 6 && minor == 2) {
    win_name = "Windows 8";
  } else if (major == 6 && minor == 1) {
    win_name = "Windows 7";
  } else if (major == 6 && minor == 0) {
    win_name = "Windows Vista";
  }

  DWORD prod_type = 0;
  GetProductInfo(major, minor, 0, 0, &prod_type);
  std::string edition = edition_from_product_type(prod_type);
  if (edition.empty()) {
    edition = query_reg_sz(HKEY_LOCAL_MACHINE,
                           L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                           L"EditionID");
  }

  SYSTEM_INFO si{};
  GetNativeSystemInfo(&si);
  const bool is_64 =
      si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
      si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ||
      si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64;

  std::string raw = "Microsoft " + win_name;
  if (!edition.empty()) {
    raw += " " + edition;
  }
  raw +=
      " (build " + std::to_string(build) + ")," + (is_64 ? "64bit" : "32bit");
  return sanitize_os_ver(raw);
}

#else

std::string read_first_line(const char *path) {
  std::ifstream ifs(path);
  if (!ifs.is_open()) {
    return {};
  }
  std::string line;
  std::getline(ifs, line);
  return trim_ascii_ws(line);
}

bool query_primary_mac(std::array<std::uint8_t, 6> &out) {
#if defined(__APPLE__)
  struct ifaddrs *ifap = nullptr;
  if (getifaddrs(&ifap) != 0 || ifap == nullptr) {
    return false;
  }
  bool found = false;
  for (auto *cur = ifap; cur != nullptr; cur = cur->ifa_next) {
    if (cur->ifa_addr == nullptr || cur->ifa_addr->sa_family != AF_LINK ||
        cur->ifa_name == nullptr || std::strcmp(cur->ifa_name, "lo0") == 0) {
      continue;
    }
    const auto *sdl =
        reinterpret_cast<const struct sockaddr_dl *>(cur->ifa_addr);
    if (sdl->sdl_alen != 6) {
      continue;
    }
    std::array<std::uint8_t, 6> cand{};
    std::memcpy(cand.data(), LLADDR(sdl), 6);
    if (!is_zero_mac(cand)) {
      out = cand;
      found = true;
      break;
    }
  }
  freeifaddrs(ifap);
  return found;
#elif defined(__linux__)
  std::error_code ec;
  const std::filesystem::path net_dir("/sys/class/net");
  if (!std::filesystem::exists(net_dir, ec)) {
    return false;
  }
  std::vector<std::filesystem::path> links;
  for (const auto &entry : std::filesystem::directory_iterator(net_dir, ec)) {
    if (entry.path().filename() != "lo") {
      links.push_back(entry.path());
    }
  }
  std::sort(links.begin(), links.end());
  std::stable_partition(links.begin(), links.end(), [](const auto &link) {
    std::error_code link_ec;
    return std::filesystem::exists(link / "device", link_ec);
  });
  for (const auto &link : links) {
    const std::string text =
        read_first_line((link / "address").string().c_str());
    if (text.size() < 17) {
      continue;
    }
    unsigned int b[6]{};
    if (std::sscanf(text.c_str(), "%02x:%02x:%02x:%02x:%02x:%02x", &b[0], &b[1],
                    &b[2], &b[3], &b[4], &b[5]) == 6) {
      std::array<std::uint8_t, 6> cand{};
      for (std::size_t i = 0; i < 6; ++i) {
        cand[i] = static_cast<std::uint8_t>(b[i] & 0xffU);
      }
      if (!is_zero_mac(cand)) {
        out = cand;
        return true;
      }
    }
  }
  return false;
#else
  (void)out;
  return false;
#endif
}

std::string detect_os_ver() {
  struct utsname uts{};
  if (uname(&uts) == 0) {
    return sanitize_os_ver(std::string(uts.sysname) + " " + uts.release + " " +
                           uts.machine);
  }
  return "Unknown-OS-64bit";
}

#endif

LocalDeviceInfo build_local_device_info() {
  LocalDeviceInfo info{};
  info.os_ver = detect_os_ver();

  std::string sid_seed = "neteasecloudmusic";
  std::string machine_guid;
  std::string disk_serial;

#if defined(_WIN32)
  const std::string sid = query_user_sid_string();
  if (!sid.empty()) {
    sid_seed += sid;
  }
  machine_guid = lower_ascii_copy(
      query_reg_sz(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography",
                   L"MachineGuid"));
  disk_serial = query_disk_serial_ascii();
#else
  std::string host_id = read_first_line("/etc/machine-id");
  if (host_id.empty()) {
    host_id = read_first_line("/var/lib/dbus/machine-id");
  }
#if defined(__APPLE__)
  if (host_id.empty()) {
    uuid_t h_uuid{};
    struct timespec wait_ts{0, 0};
    if (gethostuuid(h_uuid, &wait_ts) == 0) {
      host_id =
          format_uuid_from_bytes(std::span<const std::uint8_t, 16>(h_uuid, 16));
      machine_guid = host_id;
    }
  }
#endif
  if (host_id.empty()) {
    struct utsname uts{};
    if (uname(&uts) == 0 && uts.nodename[0] != '\0') {
      host_id = uts.nodename;
    }
  }
  if (!host_id.empty()) {
    sid_seed += host_id;
  }
#endif

  std::array<std::uint8_t, 6> mac{};
  if (!query_primary_mac(mac)) {
    const auto derived = crypto::sha256_bytes("mac:" + sid_seed);
    std::memcpy(mac.data(), derived.data(), 6);
    mac[0] = static_cast<std::uint8_t>((mac[0] & 0xfeU) | 0x02U);
  }

  if (sid_seed == "neteasecloudmusic") {
    sid_seed += format_mac_colon(mac);
  }

  if (machine_guid.size() != 36) {
    const auto uuid_hash = crypto::sha256_bytes("guid:" + sid_seed);
    machine_guid = format_uuid_from_bytes(
        std::span<const std::uint8_t, 16>(uuid_hash.data(), 16));
  }

  if (disk_serial.empty()) {
    const auto disk_hash = crypto::sha256_bytes("disk:" + sid_seed);
    disk_serial = crypto::hex_encode(
        std::span<const std::uint8_t>(disk_hash.data(), 8), true);
  }

  const auto sha1 = crypto::sha1_bytes(sid_seed);
  const std::string mac_hex = crypto::hex_encode(mac, true);
  info.device_id = crypto::hex_encode(sha1, true) + mac_hex;

  const std::string tail_hash =
      crypto::hex_encode(crypto::sha256_bytes(machine_guid), false);
  info.client_sign =
      format_mac_colon(mac) + "@@@" + disk_serial + "@@@@@@" + tail_hash;

  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  info.wnmcid = crypto::random_string(6, "abcdefghijklmnopqrstuvwxyz") + "." +
                std::to_string(now_ms) + ".01.0";
  return info;
}

}

namespace {

LocalDeviceInfo &device_info_instance() {
  static LocalDeviceInfo instance = build_local_device_info();
  return instance;
}

}

const LocalDeviceInfo &local_device_info() { return device_info_instance(); }

void set_local_device_identity(std::string device_id, std::string client_sign) {
  if (device_id.empty() || client_sign.empty()) {
    return;
  }
  auto &info = device_info_instance();
  info.device_id = std::move(device_id);
  info.client_sign = std::move(client_sign);
}

}
