#include "playback_clock.hpp"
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

  C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
  C2D_Init(6144);
  C2D_Prepare();

  C3D_RenderTarget *topLeft = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
  C3D_RenderTarget *topRight =
      hw.supports_stereo_3d ? C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT) : nullptr;
  C3D_RenderTarget *bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

  // Citro2D projects linked 240x800 and 240x400 targets onto the same
  // 400-column logical scene. Never stretch the artwork or scale touch input.
  bool wide = false;
  auto rebuildTop = [&](bool useWide) {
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

  AudioMixer audio;
  audio.init();

  LifecycleState lifecycle{0, false, &audio};
  aptHookCookie cookie{};
  aptHook(&cookie, aptHookCallback, &lifecycle);

  std::string bootBin, pagesBin, identBin, stringsBin, fontBin;
  std::string fatalError;
  Result rcRomfs = romfsInit();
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

  // Strictly enforce ENGINE_PLAN.md RAM budgets (Old 3DS: 5 MiB tex / 2 MiB font; New 3DS: 12 / 3 MiB)
  TexCache3DS texCache(hw.is_new_3ds ? (12u * 1024u * 1024u) : (5u * 1024u * 1024u));
  Font3DS font3ds;
  font3ds.setBudgetBytes(hw.is_new_3ds ? (3u * 1024u * 1024u) : (2u * 1024u * 1024u));

  if (fatalError.empty()) {
    if (!texCache.loadIndex("romfs:/tex/tex_index.bin"))
      fatalError = "ERR_TEXTURE_INDEX";
    else if (fontBin.empty() || !font3ds.init(fontBin, identBin))
      fatalError = "ERR_FONT";
    else if (stringsBin.empty())
      fatalError = "ERR_TEXT";
    std::string{}.swap(fontBin);
    audio.loadIndex("romfs:/audio/audio_index.bin", identBin);
  }
  Renderer3DS renderer(texCache, font3ds);

  Storage3DS storage;
  std::unique_ptr<PresentationApp> app;
  std::string initialPrefs;
  if (fatalError.empty()) {
    try {
      app = std::make_unique<PresentationApp>(
          bootBin, pagesBin, identBin, stringsBin, 42, hw.toHardwareCaps());
      // Only bootBin, pagesBin and identBin are borrowed by the VM.
      std::string{}.swap(stringsBin);
      app->setStorage(&storage, &storage);
      app->vm().parallelQuota = hw.is_new_3ds ? 32 : 16;
      UserPreferences loadedPrefs;
      if (storage.loadPreferences(loadedPrefs)) {
        if (!hw.supports_stereo_3d)
          loadedPrefs.stereoTier = StereoTier::Off;
        app->preferences() = loadedPrefs;
        initialPrefs = loadedPrefs.serialize();
      }
    } catch (const std::exception &e) {
      fatalError = std::string("ERR_ARCHIVE: ") + e.what();
    }
  }

  TopScreen savedScreen = app ? app->preferences().screen : TopScreen::Auto;
  bool prevTouchDown = false;
  bool waitForRelease = false;
  touchPosition lastTouch{};
  uint64_t frameCount = 0;
  U frameTick = 0;
  u64 fpsWindowStartMs = osGetTime();
  uint32_t fpsWindowFrames = 0;
  float measuredFps = 60.0f;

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
    if (!app && (kDown & KEY_START))
      break;

    if (lifecycle.resumedEdge) {
      // Discard stale touch contact across sleep/HOME resume
      prevTouchDown = false;
      waitForRelease = true;
      fpsWindowStartMs = osGetTime();
      fpsWindowFrames = 0;
      lifecycle.resumedEdge = false;
    }
    if (waitForRelease) {
      waitForRelease = kHeld != 0;
      kDown = kHeld = 0;
    }

    ++frameCount;
    ++fpsWindowFrames;
    u64 nowMs = osGetTime();
    if (nowMs >= fpsWindowStartMs + 500u) {
      measuredFps = float(fpsWindowFrames) * 1000.0f / float(nowMs - fpsWindowStartMs);
      fpsWindowStartMs = nowMs;
      fpsWindowFrames = 0;
    }

    // Hidden diagnostics overlay ONLY when holding SELECT + R (zero debug tags in normal UI!)
    DiagOverlayInfo diag{};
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

      // Consume HID edges once. Each intervening tick can emit its own sound.
      for (unsigned i = 1; i < steps; ++i) {
        audio.syncFromView(app->step(frame));
        frame.tick = ++frameTick;
        frame.pressed = 0;
        if (frame.touchPhase == TouchPhase::Down)
          frame.touchPhase = TouchPhase::Hold;
        else if (frame.touchPhase == TouchPhase::Up)
          frame.touchPhase = TouchPhase::None;
      }
      const SceneView &sv = app->step(frame);
      audio.syncFromView(sv);

      auto &prefs = app->preferences();
      const bool wantWide = hw.supports_wide && prefs.screen == TopScreen::Wide;
      if (wantWide != wide && !rebuildTop(wantWide)) {
        prefs.screen = TopScreen::Standard;
        if (!rebuildTop(false))
          break;
        app->displayNotice("400x240 2D");
      }
      if (savedScreen != prefs.screen) {
        savedScreen = prefs.screen;
        if (storage.savePreferences(prefs))
          initialPrefs = prefs.serialize();
        else
          app->displayNotice(prefs.language == Language::Ja ? "設定保存失敗" : "设置保存失败");
      }
      const bool stereoOn = !wide && topRight && hw.supports_stereo_3d && sv.stereo.stereoActive;
      // gfxSet3D(false) would cancel wide output even with the slider at zero.
      if (!wide)
        gfxSet3D(stereoOn);

      C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
      // Advance 2-frame deferred-delete rings AFTER C3D_FRAME_SYNCDRAW guarantees GPU idle for old frames.
      font3ds.beginFrame(frameCount);
      texCache.beginFrame(frameCount);
      renderer.clearFallbackBuf();

      renderer.renderTopEye(topLeft, sv, stereoOn ? -1.0f : 0.0f);
      if (stereoOn && topRight)
        renderer.renderTopEye(topRight, sv, 1.0f);
      renderer.renderBottomHandbook(bottom, sv, diag);
      C3D_FrameEnd(0);
    } else {
      SceneView errView{};
      errView.mode = SceneMode::Error;
      errView.errorCode = fatalError;
      errView.statusBanner = "Press START to exit safely.";
      C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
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

  aptUnhook(&cookie);
  // HOME can revoke display events before returning from aptMainLoop.
  // FrameSync waits for both VBlanks indefinitely. Let Citro3D retire
  // its command queue while our texture allocations are still alive.
  audio.shutdown();
  C2D_Fini();
  C3D_Fini();
  font3ds.shutdown();
  texCache.clear();
  if (R_SUCCEEDED(rcRomfs))
    romfsExit();
  gfxExit();
  return 0;
}
