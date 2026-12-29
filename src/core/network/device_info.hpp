#pragma once

#include <string>
#include <string_view>

namespace b_music_base_ncm {

inline constexpr std::string_view kDefaultAppVer = "3.1.44";
inline constexpr std::string_view kDefaultAppVerFull = "3.1.44.205670";

struct LocalDeviceInfo {
  std::string device_id;
  std::string os_ver;
  std::string client_sign;
  std::string wnmcid;
  std::string nmtid;
};

const LocalDeviceInfo &local_device_info();

}
