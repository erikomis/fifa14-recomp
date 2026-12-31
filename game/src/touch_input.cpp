#include "touch_input.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include <rex/input/input.h>
#include <rex/input/input_driver.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/runtime.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

using rex::X_RESULT;
using rex::X_STATUS;

namespace {

struct TouchPadState {
  std::atomic<uint16_t> buttons{0};
  std::atomic<uint8_t> left_trigger{0};
  std::atomic<uint8_t> right_trigger{0};
  std::atomic<int16_t> thumb_lx{0};
  std::atomic<int16_t> thumb_ly{0};
  std::atomic<int16_t> thumb_rx{0};
  std::atomic<int16_t> thumb_ry{0};
  std::atomic<uint32_t> packet_number{1};
};

TouchPadState g_touch_pad;

constexpr rex::input::DeviceId kTouchDeviceId = static_cast<rex::input::DeviceId>(0x544F5543);

class TouchInputDriver final : public rex::input::InputDriver {
 public:
  explicit TouchInputDriver(rex::ui::Window* window) : InputDriver(window, 0) {}

  rex::X_STATUS Setup() override { return X_STATUS_SUCCESS; }

  void EnumerateDevices(std::vector<rex::input::DeviceInfo>& out) override {
    rex::input::DeviceInfo info;
    info.id = kTouchDeviceId;
    info.name = "Touch Gamepad";
    info.synthetic = true;
    out.push_back(info);
  }

  rex::X_RESULT GetDeviceCapabilities(rex::input::DeviceId id, uint32_t /*flags*/,
                                      rex::input::X_INPUT_CAPABILITIES* out_caps) override {
    if (id != kTouchDeviceId) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (out_caps) {
      std::memset(out_caps, 0, sizeof(*out_caps));
      out_caps->type = rex::input::XINPUT_DEVTYPE_GAMEPAD;
      out_caps->sub_type = rex::input::XINPUT_DEVSUBTYPE_GAMEPAD;
      out_caps->flags = 0;
      out_caps->gamepad.buttons = 0xFFFF;
      out_caps->gamepad.left_trigger = 0xFF;
      out_caps->gamepad.right_trigger = 0xFF;
      out_caps->gamepad.thumb_lx = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_ly = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_rx = static_cast<int16_t>(0x7FFF);
      out_caps->gamepad.thumb_ry = static_cast<int16_t>(0x7FFF);
    }
    return X_ERROR_SUCCESS;
  }

  rex::X_RESULT GetDeviceState(rex::input::DeviceId id,
                               rex::input::X_INPUT_STATE* out_state) override {
    if (id != kTouchDeviceId) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (out_state) {
      std::memset(out_state, 0, sizeof(*out_state));
      out_state->packet_number = g_touch_pad.packet_number.load(std::memory_order_acquire);
      out_state->gamepad.buttons = g_touch_pad.buttons.load(std::memory_order_relaxed);
      out_state->gamepad.left_trigger = g_touch_pad.left_trigger.load(std::memory_order_relaxed);
      out_state->gamepad.right_trigger = g_touch_pad.right_trigger.load(std::memory_order_relaxed);
      out_state->gamepad.thumb_lx = g_touch_pad.thumb_lx.load(std::memory_order_relaxed);
      out_state->gamepad.thumb_ly = g_touch_pad.thumb_ly.load(std::memory_order_relaxed);
      out_state->gamepad.thumb_rx = g_touch_pad.thumb_rx.load(std::memory_order_relaxed);
      out_state->gamepad.thumb_ry = g_touch_pad.thumb_ry.load(std::memory_order_relaxed);
    }
    return X_ERROR_SUCCESS;
  }

  rex::X_RESULT SetDeviceVibration(rex::input::DeviceId id,
                                   rex::input::X_INPUT_VIBRATION* /*vibration*/) override {
    return id == kTouchDeviceId ? X_ERROR_SUCCESS : X_ERROR_DEVICE_NOT_CONNECTED;
  }

  rex::X_RESULT GetDeviceKeystroke(rex::input::DeviceId id, uint32_t /*flags*/,
                                   rex::input::X_INPUT_KEYSTROKE* /*out_keystroke*/) override {
    return id == kTouchDeviceId ? X_ERROR_EMPTY : X_ERROR_DEVICE_NOT_CONNECTED;
  }
};

}  // namespace

void RegisterTouchInputDriver(rex::Runtime* runtime, rex::ui::Window* window) {
#ifdef __ANDROID__
  if (!runtime) return;
  auto* input_system = dynamic_cast<rex::input::InputSystem*>(runtime->input_system());
  if (!input_system) return;
  auto driver = std::make_unique<TouchInputDriver>(window);
  if (driver->Setup() == X_STATUS_SUCCESS) {
    input_system->AddDriver(std::move(driver));
    REXLOG_INFO("Android virtual touch gamepad driver registered");
  }
#else
  (void)runtime;
  (void)window;
#endif
}

#ifdef __ANDROID__
extern "C" __attribute__((visibility("default"))) JNIEXPORT void JNICALL
Java_com_fifa14_recompiled_GameActivity_nativeSetTouchPad(
    JNIEnv*, jclass, jint buttons, jint lt, jint rt, jint lx, jint ly, jint rx, jint ry) {
  g_touch_pad.buttons.store(static_cast<uint16_t>(buttons & 0xFFFF), std::memory_order_relaxed);
  g_touch_pad.left_trigger.store(static_cast<uint8_t>(lt & 0xFF), std::memory_order_relaxed);
  g_touch_pad.right_trigger.store(static_cast<uint8_t>(rt & 0xFF), std::memory_order_relaxed);
  g_touch_pad.thumb_lx.store(static_cast<int16_t>(lx), std::memory_order_relaxed);
  g_touch_pad.thumb_ly.store(static_cast<int16_t>(ly), std::memory_order_relaxed);
  g_touch_pad.thumb_rx.store(static_cast<int16_t>(rx), std::memory_order_relaxed);
  g_touch_pad.thumb_ry.store(static_cast<int16_t>(ry), std::memory_order_relaxed);
  g_touch_pad.packet_number.fetch_add(1, std::memory_order_release);
}
#endif
