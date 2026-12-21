#include "audio_backend.h"

AudioBackend::~AudioBackend() {
    shutdown();
}

bool AudioBackend::init() {
    if (R_SUCCEEDED(ndspInit())) {
        ndsp_ready_ = true;
        return true;
    }
    if (R_SUCCEEDED(csndInit())) {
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

const char* AudioBackend::name() const {
    if (ndsp_ready_) return "NDSP";
    if (csnd_ready_) return "CSND";
    return "NONE";
}
