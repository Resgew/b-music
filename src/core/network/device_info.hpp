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
};

const LocalDeviceInfo &local_device_info();
void set_local_device_identity(std::string device_id, std::string client_sign);

}
