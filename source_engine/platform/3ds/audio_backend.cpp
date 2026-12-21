#include "audio_backend.h"

namespace ruina::platform3ds {

AudioBackend::~AudioBackend() { shutdown(); }

bool AudioBackend::init() {
  shutdown();
  ndsp_rc_ = ndspInit();
  if (R_SUCCEEDED(ndsp_rc_)) {
    ndsp_ready_ = true;
    return true;
  }
  csnd_rc_ = csndInit();
  if (R_SUCCEEDED(csnd_rc_)) {
    csnd_ready_ = true;
    return true;
  }
  return false;
}

void AudioBackend::shutdown() {
  if (ndsp_ready_) {
    ndspExit();
    ndsp_ready_ = false;
  }
  if (csnd_ready_) {
    csndExit();
    csnd_ready_ = false;
  }
}

const char *AudioBackend::name() const {
  if (ndsp_ready_)
    return "NDSP";
  if (csnd_ready_)
    return "CSND";
  return "NONE";
}

} // namespace ruina::platform3ds
