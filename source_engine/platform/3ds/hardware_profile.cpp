#include "hardware_profile.h"

namespace ruina::platform3ds {

HardwareProfile detect_hardware() {
  HardwareProfile p;

  bool is_new = false;
  p.apt_rc = APT_CheckNew3DS(&is_new);
  if (R_SUCCEEDED(p.apt_rc)) {
    p.is_new_3ds = is_new;
  }

  // Strictly pair cfguInit / cfguExit around CFGU_GetSystemModel.
  p.cfg_init_rc = cfguInit();
  if (R_SUCCEEDED(p.cfg_init_rc)) {
    p.cfg_model_rc = CFGU_GetSystemModel(&p.model);
    if (R_SUCCEEDED(p.cfg_model_rc)) {
      switch (p.model) {
      case CFG_MODEL_3DS:
        p.model_name = "Old 3DS";
        p.supports_wide = true;
        p.supports_stereo_3d = true;
        break;
      case CFG_MODEL_3DSXL:
        p.model_name = "Old 3DS XL";
        p.supports_wide = true;
        p.supports_stereo_3d = true;
        break;
      case CFG_MODEL_2DS:
        p.model_name = "Old 2DS";
        p.supports_wide = false;
        p.supports_stereo_3d = false;
        break;
      case CFG_MODEL_N3DS:
        p.model_name = "New 3DS";
        p.supports_wide = true;
        p.supports_stereo_3d = true;
        p.has_zl_zr = true;
        break;
      case CFG_MODEL_N3DSXL:
        p.model_name = "New 3DS XL";
        p.supports_wide = true;
        p.supports_stereo_3d = true;
        p.has_zl_zr = true;
        break;
      case CFG_MODEL_N2DSXL:
        p.model_name = "New 2DS XL";
        p.supports_wide = true;
        p.supports_stereo_3d = false;
        p.has_zl_zr = true;
        break;
      default:
        p.model_name = "Unknown";
        p.supports_wide = false;
        p.supports_stereo_3d = false;
        break;
      }
    }
    cfguExit();
  }

  p.tier = p.is_new_3ds ? "Full" : "Compact";
  return p;
}

void apply_hardware_profile(const HardwareProfile &profile) {
  if (profile.is_new_3ds) {
    osSetSpeedupEnable(true);
  }
}

} // namespace ruina::platform3ds
