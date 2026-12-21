#pragma once

#include <3ds.h>

struct HardwareProfile {
    bool is_new_3ds = false;
    u8 model = 0;
    const char* model_name = "Unknown";
    bool supports_wide = false;
    bool supports_stereo_3d = false;
    bool has_zl_zr = false;
    const char* tier = "Compact";
};

HardwareProfile detect_hardware();
void apply_hardware_profile(const HardwareProfile& profile);
