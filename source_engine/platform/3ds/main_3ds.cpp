#include "playback_clock.hpp"
#include "device_guard.hpp"
#include <sys/stat.h>
#include "app.hpp"
#include "audio_mixer.hpp"
#include "font_3ds.hpp"
#include "hardware_profile.h"
#include "renderer_3ds.hpp"
#include "storage_3ds.hpp"
#include "tex_cache_3ds.hpp"

#include <3ds.h>
#include <citro2d.h>
#include <citro3d.h>

#include <algorithm>
#include <malloc.h>
#include <cstdio>
#include <memory>
#include <string>

using namespace ruina;
using namespace ruina::pres;
using namespace ruina::platform3ds;

namespace {

constexpr uint32_t kPauseSuspend = 1u << 0;
constexpr uint32_t kPauseSleep = 1u << 1;
constexpr uint32_t kPauseExit = 1u << 2;

template<class... T> void audit(const char *fmt, T... args) {
  constexpr auto path = "sdmc:/ruina3ds/audit_log.txt";
  constexpr auto prev = "sdmc:/ruina3ds/audit_log.prev";
  struct stat info{};
  if (stat(path, &info) == 0 && info.st_size >= 65536 - 2048) {
    std::remove(prev);
    if (std::rename(path, prev)) return;
  }
  if (auto *out = std::fopen(path, "a")) {
    std::fprintf(out, fmt, args...);
    std::fputc('\n', out);
    std::fclose(out);
  }
}

struct LifecycleState {
  uint32_t mask = 0;
  bool resumedEdge = false;
  AudioMixer *audio = nullptr;
};

void aptHookCallback(APT_HookType hook, void *param) {
  auto *st = static_cast<LifecycleState *>(param);
  if (!st)
    return;
  switch (hook) {
  case APTHOOK_ONSUSPEND:
    st->mask |= kPauseSuspend;
    if (st->audio)
      st->audio->pauseForLifecycle();
    break;
  case APTHOOK_ONRESTORE:
    st->mask &= ~kPauseSuspend;
    if ((st->mask & (kPauseSuspend | kPauseSleep | kPauseExit)) == 0) {
      st->resumedEdge = true;
      if (st->audio)
        st->audio->resumeFromLifecycle();
    }
    break;
  case APTHOOK_ONSLEEP:
    st->mask |= kPauseSleep;
    if (st->audio)
      st->audio->pauseForLifecycle();
    break;
  case APTHOOK_ONWAKEUP:
    st->mask &= ~kPauseSleep;
    if ((st->mask & (kPauseSuspend | kPauseSleep | kPauseExit)) == 0) {
      st->resumedEdge = true;
      if (st->audio)
        st->audio->resumeFromLifecycle();
    }
    break;
  case APTHOOK_ONEXIT:
    st->mask |= kPauseExit;
    if (st->audio)
      st->audio->pauseForLifecycle();
    break;
  default:
    break;
  }
}

bool readRomfsFile(const char *path, std::string &out) {
  FILE *f = std::fopen(path, "rb");
  if (!f)
    return false;
  long size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
  out.clear();
  if (size > 0 && std::fseek(f, 0, SEEK_SET) == 0) {
    out.resize(size_t(size));
    if (std::fread(out.data(), 1, out.size(), f) != out.size())
      out.clear();
  }
  std::fclose(f);
  return !out.empty();
}

uint32_t mapHidButtons(u32 k, bool hasZlZr) {
  uint32_t out = 0;
  if (k & KEY_A)
    out |= btn::kA;
  if (k & KEY_B)
    out |= btn::kB;
  if (k & KEY_X)
    out |= btn::kX;
  if (k & KEY_Y)
    out |= btn::kY;
  if ((k & KEY_L) || (hasZlZr && (k & KEY_ZL)))
    out |= btn::kL;
  if ((k & KEY_R) || (hasZlZr && (k & KEY_ZR)))
    out |= btn::kR;
  if (k & KEY_START)
    out |= btn::kStart;
  if (k & KEY_SELECT)
    out |= btn::kSelect;
  if (k & KEY_UP)
    out |= btn::kUp;
  if (k & KEY_DOWN)
    out |= btn::kDown;
  if (k & KEY_LEFT)
    out |= btn::kLeft;
  if (k & KEY_RIGHT)
    out |= btn::kRight;
  return out;
}

} // namespace

int main() {
  gfxInitDefault();
  HardwareProfile hw = detect_hardware();
  apply_hardware_profile(hw);

  if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) {
    gfxExit();
    return 1;
  }
  if (!C2D_Init(10240)) {
    C3D_Fini();
    gfxExit();
    return 1;
  }
  C2D_Prepare();

  C3D_RenderTarget *topLeft = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
  C3D_RenderTarget *topRight =
      hw.supports_stereo_3d ? C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT) : nullptr;
  C3D_RenderTarget *bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

  if (!topLeft || !bottom) {
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 1;
  }
  mkdir("sdmc:/ruina3ds", 0777);
  AudioMixer audio;
  bool audioReady = audio.init();
  LifecycleState lifecycle{0, false, &audio};

  // Citro2D projects linked 240x800 and 240x400 targets onto the same
  // 400-column logical scene. Never stretch the artwork or scale touch input.
  bool wide = false, stereoOn = false;
  int displayPhase = 0;
  auto rebuildTop = [&](bool useWide) {
    if (!aptMainLoop() || (lifecycle.mask & kPauseExit))
      return false;
    C3D_FrameSync();
    if (topLeft)
      C3D_RenderTargetDelete(topLeft);
    if (topRight)
      C3D_RenderTargetDelete(topRight);
    topRight = nullptr;
    if (useWide)
      gfxSetWide(true);
    else
      gfxSet3D(false);
    topLeft = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    if (!useWide && hw.supports_stereo_3d)
      topRight = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    wide = useWide;
    return topLeft && topLeft->frameBuf.height == (useWide ? 800 : 400) &&
           (!useWide || gfxIsWide());
  };

  aptHookCookie cookie{};
  aptHook(&cookie, aptHookCallback, &lifecycle);

  Result rcRomfs = romfsInit();
  {
    std::string bootBin, pagesBin, identBin, stringsBin, fontBin;
    std::string fatalError;
    Language errorLanguage = Language::Zh;
    fatalError.reserve(64);
    std::unique_ptr<PresentationApp> app;
    auto fail = [&](const char *code, const char *what) {
      app.reset();
      fatalError = code;
      audit("%s %.160s", code, what);
    };
    // Strictly enforce ENGINE_PLAN.md RAM budgets (Old 3DS: 5 MiB tex / 2 MiB font; New 3DS: 12 / 3 MiB)
    TexCache3DS texCache(hw.is_new_3ds ? (12u * 1024u * 1024u) : (5u * 1024u * 1024u));
    Font3DS font3ds;
    font3ds.setBudgetBytes(hw.is_new_3ds ? (3u * 1024u * 1024u) : (2u * 1024u * 1024u));

    guardDevice([&] {
      if (R_FAILED(rcRomfs)) {
        fatalError = "ERR_ROMFS_INIT";
      } else {
        if (!readRomfsFile("romfs:/boot.bin", bootBin) ||
            !readRomfsFile("romfs:/pages.bin", pagesBin) ||
            !readRomfsFile("romfs:/identity.bin", identBin)) {
          fatalError = "ERR_ROMFS_MISSING";
        } else {
          readRomfsFile("romfs:/ruina.strings", stringsBin);
          readRomfsFile("romfs:/font/font.bin", fontBin);
        }
      }

      if (fatalError.empty()) {
        if (!texCache.loadIndex("romfs:/tex/tex_index.bin"))
          fatalError = "ERR_TEXTURE_INDEX";
        else if (fontBin.empty() || !font3ds.init(fontBin, identBin))
          fatalError = "ERR_FONT";
        else if (stringsBin.empty())
          fatalError = "ERR_TEXT";
        std::string{}.swap(fontBin);
        if (!audio.loadIndex("romfs:/audio/audio_index.bin", identBin))
          audioReady = false;
      }
    }, [&](const char *why) { fail("ERR_ROMFS", why); });
    Renderer3DS renderer(texCache, font3ds);

    Storage3DS storage;
    std::string initialPrefs;
    if (fatalError.empty()) {
      guardDevice([&] {
        app = std::make_unique<PresentationApp>(
            bootBin, pagesBin, identBin, std::move(stringsBin), 42, hw.toHardwareCaps());
        // Only bootBin, pagesBin and identBin are borrowed by the VM.
        storage.beginTitleScan();
        app->setStorage(&storage, &storage);
        storage.keepContinueSlot(app->continueSlot());
        app->vm().parallelQuota = hw.is_new_3ds ? 32 : 16;
        UserPreferences loadedPrefs;
        if (storage.loadPreferences(loadedPrefs)) {
          if (!hw.supports_stereo_3d)
            loadedPrefs.stereoTier = StereoTier::Off;
          app->preferences() = loadedPrefs;
          app->vm().language = static_cast<ruina::U>(loadedPrefs.language);
          initialPrefs = loadedPrefs.serialize();
        }
      }, [&](const char *why) { fail("ERR_ARCHIVE", why); });
    }

    UserPreferences pendingPrefs{};
    bool prefsKnown = false;
    unsigned prefsDelay = 0;
    bool prevTouchDown = false;
    u32 staleKeys = 0;
    touchPosition lastTouch{};
    uint64_t frameCount = 0;
    U frameTick = 0;
    u64 fpsWindowStartMs = osGetTime();
    uint32_t fpsWindowFrames = 0;
    float measuredFps = 60.0f;

    auto recordAudio = [&] {
      auto a = audio.diagnostics();
      audit("%s %s stereo=%d wide=%d backend=%s ready=%d ndsp=%08x csnd=%08x error=%s",
            hw.model_name, hw.tier, int(hw.supports_stereo_3d), int(hw.supports_wide),
            a.backend, int(audioReady), unsigned(a.ndspRc), unsigned(a.csndRc), fatalError.c_str());
    };
    recordAudio();
    unsigned samples[300]{}, count = 0;
    DiagOverlayInfo stats{};
    int scene = -1;
    u64 previous = 0;
    // SD open/close stalls the render thread. Keep the first window for
    // short tests, then batch at most six windows and flush on normal exit.
    std::string buffered;
    bool firstReport = true;
    auto flushStats = [&] {
      if (!buffered.empty()) audit("%s", buffered.c_str());
      buffered.clear();
    };
    auto report = [&] {
      if (!count) return;
      std::sort(samples, samples + count);
      auto percentile = [&](unsigned pct) { return samples[(count * pct - 1) / 100]; };
      stats.p50 = percentile(50);
      stats.p95 = percentile(95);
      stats.p99 = percentile(99);
      stats.heap = mallinfo().uordblks;
      stats.linear = linearSpaceFree();
      auto a = audio.diagnostics();
      char line[320];
      std::snprintf(line, sizeof line,
            "scene=%d n=%u ms P50=%u P95=%u P99=%u max=%u transitionMax=%u heap=%u linearFree=%u blocks=%u underruns=%u seErrors=%u audioFault=%d",
            scene, count, stats.p50, stats.p95, stats.p99, samples[count-1], stats.transition,
            stats.heap, stats.linear, unsigned(a.submittedBlocks), unsigned(a.underruns),
            unsigned(a.seErrors), int(a.retrySuggested));
      if (!buffered.empty()) buffered += '\n';
      buffered += line;
      if (firstReport || std::count(buffered.begin(), buffered.end(), '\n') >= 5 || a.retrySuggested)
        flushStats();
      firstReport = false;
      count = 0;
    };
    // Only speculate while the title is idle, after it has become interactive.
    // Keep loading transactional. Never reuse the preview as live game state.
    unsigned warmStep = 0;
    LogicClock logic;
    logic.reset(svcGetSystemTick(), SYSCLOCK_ARM11);
    while (aptMainLoop() && (lifecycle.mask & kPauseExit) == 0) {
      if (lifecycle.resumedEdge)
        logic.reset(svcGetSystemTick(), SYSCLOCK_ARM11);
      unsigned steps = logic.advance(svcGetSystemTick(), SYSCLOCK_ARM11);
      while (!steps) {
        svcSleepThread((SYSCLOCK_ARM11 - logic.credit) * 1000000000ULL /
                       (60ULL * SYSCLOCK_ARM11));
        steps = logic.advance(svcGetSystemTick(), SYSCLOCK_ARM11);
      }
      hidScanInput();
      u32 kDown = hidKeysDown();
      u32 kHeld = hidKeysHeld();
      if (!app && (kDown & KEY_L))
        errorLanguage = cycleLanguage(errorLanguage);
      else if (!app && (kDown & KEY_START))
        break;

      if (lifecycle.resumedEdge) {
        storage.dropTitleScan();
        previous = 0;
        audit("resume scene=%d", scene);
        // Discard stale touch contact across sleep/HOME resume
        prevTouchDown = false;
        staleKeys = kHeld & ~kDown;
        if (app)
          app->notifyLifecycleResume();
        fpsWindowStartMs = osGetTime();
        fpsWindowFrames = 0;
        lifecycle.resumedEdge = false;
      }
      staleKeys &= kHeld & ~kDown;
      kHeld &= ~staleKeys;

      ++frameCount;
      ++fpsWindowFrames;
      u64 nowMs = osGetTime();
      if (nowMs >= fpsWindowStartMs + 500u) {
        measuredFps = float(fpsWindowFrames) * 1000.0f / float(nowMs - fpsWindowStartMs);
        fpsWindowStartMs = nowMs;
        fpsWindowFrames = 0;
      }

      // Hidden diagnostics overlay ONLY when holding SELECT + R (zero debug tags in normal UI!)
      DiagOverlayInfo diag = stats;
      diag.visible = ((kHeld & (KEY_SELECT | KEY_R)) == (KEY_SELECT | KEY_R));
      if (diag.visible) {
        diag.modelName = hw.model_name;
        diag.tier = hw.tier;
        diag.audio = audio.diagnostics();
        diag.texBytes = texCache.residentBytes();
        diag.texBudget = texCache.budgetBytes();
        diag.texCount = texCache.loadedCount();
        diag.fontBytes = font3ds.residentBytes();
        diag.fontBudget = font3ds.budgetBytes();
        diag.fontPages = font3ds.loadedPageCount();
        diag.fps = measuredFps;
      }

      if (app) {
        app->setSuspended((lifecycle.mask & kPauseSuspend) != 0);
        app->setSleeping((lifecycle.mask & kPauseSleep) != 0);

        InputFrame frame{};
        frame.tick = ++frameTick;
        frame.pressed = mapHidButtons(kDown, hw.has_zl_zr);
        frame.held = mapHidButtons(kHeld, hw.has_zl_zr);
        if (diag.visible) {
          frame.pressed &= ~(btn::kSelect | btn::kR);
          frame.held &= ~(btn::kSelect | btn::kR);
        }
        if (!audioReady) {
          if ((kHeld & KEY_SELECT) && (kDown & KEY_X) && !(kDown & KEY_L)) {
            frame.pressed &= ~(btn::kSelect | btn::kX);
            audioReady = audio.retryInit() && audio.loadIndex("romfs:/audio/audio_index.bin", identBin);
            recordAudio();
          }
          if (!audioReady)
            app->displayNotice(app->preferences().language == Language::Ja ?
                               "音声なし SELECT+X 再試行" : "声音不可用 SELECT+X 重试");
        }
        frame.slider3d = hw.supports_stereo_3d ? osGet3DSliderState() : 0.0f;

        if (kHeld & KEY_TOUCH) {
          hidTouchRead(&lastTouch);
          frame.touchPhase = prevTouchDown ? TouchPhase::Hold : TouchPhase::Down;
          frame.tx = lastTouch.px;
          frame.ty = lastTouch.py;
          prevTouchDown = true;
        } else if (prevTouchDown) {
          frame.touchPhase = TouchPhase::Up;
          frame.tx = lastTouch.px;
          frame.ty = lastTouch.py;
          prevTouchDown = false;
        }

        const SceneView *view = nullptr;
        if (!guardDevice([&] {
            // Consume HID edges once. Each intervening tick can emit its own sound.
            for (unsigned i = 1; i < steps; ++i) {
              audio.syncFromView(app->step(frame, false));
              frame.tick = ++frameTick;
              frame.pressed = 0;
              if (frame.touchPhase == TouchPhase::Down)
                frame.touchPhase = TouchPhase::Hold;
              else if (frame.touchPhase == TouchPhase::Up)
                frame.touchPhase = TouchPhase::None;
            }
            view = &app->step(frame);
            audio.syncFromView(*view);

            }, [&](const char *why) { fail("ERR_STEP", why); }))
          continue;
        const SceneView &sv = *view;
        if (sv.mode != SceneMode::Title)
          storage.dropTitleScan();
        auto &prefs = app->preferences();
        const bool wantWide = hw.supports_wide && prefs.screen == TopScreen::Wide;
        // Nine presented frames at 60 Hz. Switch targets only at full opacity.
        const bool wantStereo = !wantWide && hw.supports_stereo_3d && sv.stereo.stereoActive;
        if (!displayPhase && (wantWide != wide || (wide && !gfxIsWide()) || wantStereo != stereoOn))
          displayPhase = 1;
        if (displayPhase == 5) {
          if ((wantWide != wide || (wide && !gfxIsWide())) && !rebuildTop(wantWide)) {
            prefs.screen = TopScreen::Standard;
            if (!rebuildTop(false))
              break;
            app->displayNotice("400x240 2D");
          }
          stereoOn = !wide && topRight && wantStereo;
        }
        // Avoid allocating and checksumming a settings file on every frame.
        if (!prefsKnown || prefs.language != pendingPrefs.language ||
            prefs.fontFamily != pendingPrefs.fontFamily || prefs.fontSize != pendingPrefs.fontSize ||
            prefs.stereoTier != pendingPrefs.stereoTier || prefs.pureMode != pendingPrefs.pureMode ||
            prefs.screen != pendingPrefs.screen) {
          pendingPrefs = prefs;
          prefsKnown = true;
          prefsDelay = 45;
        }
        if (prefsDelay && --prefsDelay == 0 && prefs.serialize() != initialPrefs) {
          if (storage.savePreferences(prefs))
            initialPrefs = prefs.serialize();
          else
            app->displayNotice(prefs.language == Language::Ja ? "設定保存失敗" : "设置保存失败");
        }
        // gfxSet3D(false) would cancel wide output even with the slider at zero.
        if (!wide)
          gfxSet3D(stereoOn);

        if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) {
          audio.stepFrame();
          continue;
        }
        // Release prior textures only AFTER C3D_FRAME_SYNCDRAW guarantees GPU idle for old frames.
        font3ds.beginFrame(frameCount);
        texCache.beginFrame(frameCount);
        renderer.clearFallbackBuf();

        auto eye = [&](C3D_RenderTarget *target, float sign) {
          renderer.renderTopEye(target, sv, sign);
          if (displayPhase) {
            int alpha = displayPhase < 5 ? displayPhase * 63 : (9 - displayPhase) * 255 / 4;
            C2D_DrawRectSolid(0, 0, .99f, 400, 240, C2D_Color32(0, 0, 0, alpha));
          }
        };
        eye(topLeft, stereoOn ? -1.f : 0.f);
        if (stereoOn && topRight)
          eye(topRight, 1.f);
        if (displayPhase && ++displayPhase > 9)
          displayPhase = 0;
        renderer.renderBottomHandbook(bottom, sv, diag);
        if (warmStep < 8 && sv.mode == SceneMode::Title && !kHeld && !kDown &&
            !displayPhase && frameCount >= 12 && frameCount % 6 == 0) {
          const auto *preview = app->continuePreview();
          if (!preview) warmStep = 8;
          else {
            try {
              const U map = preview->mapId;
              const auto &vis = app->vm().mapVisualInfo(map);
              if (warmStep < 4) {
                if (texCache.residentBytes() + 1024u * 1024u <= texCache.budgetBytes()) {
                  if (warmStep == 0) texCache.get("Panorama", vis.parallaxName);
                  else if (warmStep == 1) texCache.get("ChipSet", vis.chipsetName);
                  else if (preview->leader) {
                    const auto actor = app->vm().actorVisualInfo(preview->leader);
                    if (warmStep == 2) texCache.get("FaceSet", actor.faceName);
                    else texCache.get("CharSet", actor.charName);
                  }
                }
              } else {
                const auto name = resolveMapDisplayName(app->vm(), app->strings(), map, prefs.language);
                if (!font3ds.warmHeadingPage(name))
                  warmStep = 8;
              }
              ++warmStep;
            } catch (const std::exception &) {
              warmStep = 8; // A speculative read is never required for Continue.
            }
          }
        }
        C3D_FrameEnd(0);
        const u64 now = svcGetSystemTick();
        if (previous) {
          const unsigned ms = ((now - previous) * 1000 + SYSCLOCK_ARM11 / 2) / SYSCLOCK_ARM11;
          samples[count++] = ms;
          if (scene != int(sv.mode))
            stats.transition = std::max(stats.transition, ms);
        }
        previous = now;
        scene = int(sv.mode);
        if (count == 300) report();
      } else {
        SceneView errView{};
        errView.mode = SceneMode::Error;
        errView.errorCode = fatalError;
        errView.language = errorLanguage;
        errView.statusBanner = !font3ds.isReady() ? "START: Exit safely" :
            errorLanguage == Language::Zh ? "按 START 安全退出。L 切换语言" :
            errorLanguage == Language::Ja ? "START で終了。L で言語切替" :
            "按 START 安全退出。L 切换语言\nSTART で終了。L で言語切替";
        if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) {
          audio.stepFrame();
          continue;
        }
        font3ds.beginFrame(frameCount);
        texCache.beginFrame(frameCount);
        renderer.clearFallbackBuf();
        renderer.renderTopEye(topLeft, errView, 0.0f);
        renderer.renderBottomHandbook(bottom, errView, diag);
        C3D_FrameEnd(0);
      }

      audio.stepFrame();
    }

    if (app && app->preferences().serialize() != initialPrefs)
      storage.savePreferences(app->preferences());

    report();
    flushStats();
    aptUnhook(&cookie);
    // HOME can revoke display events before returning from aptMainLoop.
    // FrameSync waits for both VBlanks indefinitely. Let Citro3D retire
    // its command queue while our texture allocations are still alive.
    audio.shutdown();
    app.reset();
  } // graphics resources
  C2D_Fini();
  C3D_Fini();
  if (R_SUCCEEDED(rcRomfs))
    romfsExit();
  gfxExit();
  return 0;
}
