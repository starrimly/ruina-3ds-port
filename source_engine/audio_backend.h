#pragma once

#include <3ds.h>

class AudioBackend {
public:
    AudioBackend() = default;
    ~AudioBackend();

    bool init();
    void shutdown();

    bool available() const { return ndsp_ready_ || csnd_ready_; }
    const char* name() const;

private:
    bool ndsp_ready_ = false;
    bool csnd_ready_ = false;
};
