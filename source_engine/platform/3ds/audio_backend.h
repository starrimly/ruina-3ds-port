#pragma once

#include <3ds.h>
#include <cstdint>

namespace ruina::platform3ds {

class AudioBackend {
public:
  ~AudioBackend();

  bool init();
  void shutdown();
  const char *name() const;
  bool ready() const { return ndsp_ready_ || csnd_ready_; }
  bool isNdsp() const { return ndsp_ready_; }
  bool isCsnd() const { return csnd_ready_; }
  Result ndspRc() const { return ndsp_rc_; }
  Result csndRc() const { return csnd_rc_; }

private:
  bool ndsp_ready_ = false;
  bool csnd_ready_ = false;
  Result ndsp_rc_ = 0;
  Result csnd_rc_ = 0;
};

} // namespace ruina::platform3ds
