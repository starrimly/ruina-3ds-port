#pragma once

#include "experience.hpp"
#include <3ds.h>

namespace ruina::platform3ds {

struct HardwareProfile {
  bool is_new_3ds = false;
  u8 model = 0;
  const char *model_name = "Unknown";
  bool supports_wide = false;
  bool supports_stereo_3d = false;
  bool has_zl_zr = false;
  const char *tier = "Compact";
  Result apt_rc = 0;
  Result cfg_init_rc = 0;
  Result cfg_model_rc = 0;

  ruina::pres::HardwareCaps toHardwareCaps() const {
    return {is_new_3ds, supports_wide, supports_stereo_3d, has_zl_zr,
            model_name};
  }
};

HardwareProfile detect_hardware();
void apply_hardware_profile(const HardwareProfile &profile);

} // namespace ruina::platform3ds
