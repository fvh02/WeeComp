// WiiRecomp: Controller-Backend für tvOS (Apples GameController-Framework)
//
// Jeder Controller mit extendedGamepad wird zum Gerät "GCController/<n>/Gamepad"
// (gleicher Name für Xbox, PlayStation, Switch Pro usw.), damit eine Belegung für alle passt.

#include "Core/WiiRecomp/tvos/GCController.h"

#import <Foundation/Foundation.h>
#import <GameController/GameController.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <functional>
#include <string>

#include "InputCommon/ControllerInterface/ControllerInterface.h"
#include "InputCommon/ControllerInterface/CoreDevice.h"

namespace ciface::GCController
{
namespace
{
using Reader = std::function<float(GCExtendedGamepad*)>;

class GamepadInput final : public Core::Device::Input
{
public:
  GamepadInput(std::string name, GCExtendedGamepad* pad, Reader reader)
      : m_name(std::move(name)), m_pad(pad), m_reader(std::move(reader))
  {
  }
  std::string GetName() const override { return m_name; }
  ControlState GetState() const override
  {
    const float v = m_reader(m_pad);
    return v > 0.f ? ControlState(v) : 0.0;
  }

private:
  std::string m_name;
  GCExtendedGamepad* m_pad;  // gehalten vom Gerät
  Reader m_reader;
};

class GamepadDevice final : public Core::Device
{
public:
  explicit GamepadDevice(::GCController* controller)
      : m_controller(controller), m_pad(controller.extendedGamepad)
  {
    GCExtendedGamepad* p = m_pad;
    auto button = [&](const char* name, GCControllerButtonInput* (^get)(GCExtendedGamepad*)) {
      AddInput(new GamepadInput(name, p, [get](GCExtendedGamepad* g) {
        GCControllerButtonInput* b = get(g);
        return b ? b.value : 0.f;
      }));
    };
    auto axis = [&](const char* name, GCControllerAxisInput* (^get)(GCExtendedGamepad*), float sign) {
      AddInput(new GamepadInput(name, p, [get, sign](GCExtendedGamepad* g) {
        GCControllerAxisInput* a = get(g);
        return a ? a.value * sign : 0.f;
      }));
    };
    button("Button A", ^(GCExtendedGamepad* g) { return g.buttonA; });
    button("Button B", ^(GCExtendedGamepad* g) { return g.buttonB; });
    button("Button X", ^(GCExtendedGamepad* g) { return g.buttonX; });
    button("Button Y", ^(GCExtendedGamepad* g) { return g.buttonY; });
    button("Shoulder L", ^(GCExtendedGamepad* g) { return g.leftShoulder; });
    button("Shoulder R", ^(GCExtendedGamepad* g) { return g.rightShoulder; });
    button("Trigger L", ^(GCExtendedGamepad* g) { return g.leftTrigger; });
    button("Trigger R", ^(GCExtendedGamepad* g) { return g.rightTrigger; });
    button("Menu", ^(GCExtendedGamepad* g) { return g.buttonMenu; });
    button("Options", ^(GCExtendedGamepad* g) { return g.buttonOptions; });
    button("Stick L", ^(GCExtendedGamepad* g) { return g.leftThumbstickButton; });
    button("Stick R", ^(GCExtendedGamepad* g) { return g.rightThumbstickButton; });
    button("Pad Up", ^(GCExtendedGamepad* g) { return g.dpad.up; });
    button("Pad Down", ^(GCExtendedGamepad* g) { return g.dpad.down; });
    button("Pad Left", ^(GCExtendedGamepad* g) { return g.dpad.left; });
    button("Pad Right", ^(GCExtendedGamepad* g) { return g.dpad.right; });
    axis("Left X+", ^(GCExtendedGamepad* g) { return g.leftThumbstick.xAxis; }, 1.f);
    axis("Left X-", ^(GCExtendedGamepad* g) { return g.leftThumbstick.xAxis; }, -1.f);
    axis("Left Y+", ^(GCExtendedGamepad* g) { return g.leftThumbstick.yAxis; }, 1.f);
    axis("Left Y-", ^(GCExtendedGamepad* g) { return g.leftThumbstick.yAxis; }, -1.f);
    axis("Right X+", ^(GCExtendedGamepad* g) { return g.rightThumbstick.xAxis; }, 1.f);
    axis("Right X-", ^(GCExtendedGamepad* g) { return g.rightThumbstick.xAxis; }, -1.f);
    axis("Right Y+", ^(GCExtendedGamepad* g) { return g.rightThumbstick.yAxis; }, 1.f);
    axis("Right Y-", ^(GCExtendedGamepad* g) { return g.rightThumbstick.yAxis; }, -1.f);
  }

  std::string GetName() const override { return "Gamepad"; }
  std::string GetSource() const override { return "GCController"; }
  Core::DeviceRemoval UpdateInput() override
  {
    return m_controller.extendedGamepad ? Core::DeviceRemoval::Keep : Core::DeviceRemoval::Remove;
  }

private:
  ::GCController* m_controller;  // ARC hält die Referenz
  GCExtendedGamepad* m_pad;
};

#if !TARGET_OS_TV
// DolphinBar am iPad (Modus 1, Maus + Tastatur): Tasten der Wiimote kommen als Tasten oder Mausklicks, der
// Zeiger als Mausbewegung. Gerät "GCController/0/DolphinBar": "Key 0x28" (HID-Code), "Click Left/Right/Middle",
// "Cursor X+/X-/Y+/Y-" (aufsummierte Mausbewegung, -1..1)
std::atomic<float> g_cursor_x{0.f}, g_cursor_y{0.f};

class EingabeFunktion final : public Core::Device::Input
{
public:
  EingabeFunktion(std::string name, std::function<float()> lesen)
      : m_name(std::move(name)), m_lesen(std::move(lesen))
  {
  }
  std::string GetName() const override { return m_name; }
  ControlState GetState() const override { return std::max(0.f, m_lesen()); }

private:
  std::string m_name;
  std::function<float()> m_lesen;
};

std::atomic<float> g_touch[TOUCH_ANZAHL];

class TouchDevice final : public Core::Device
{
public:
  TouchDevice()
  {
    static const char* const namen[] = {"Touch A", "Touch B", "Touch X", "Touch Y", "Touch L", "Touch R",
                                        "Touch Z", "Touch Start", "Touch Up", "Touch Down", "Touch Left",
                                        "Touch Right"};
    for (int i = 0; i < TOUCH_STICK_X; ++i)
      AddInput(new EingabeFunktion(namen[i], [i] { return g_touch[i].load(); }));
    AddInput(new EingabeFunktion("Touch Stick X+", [] { return g_touch[TOUCH_STICK_X].load(); }));
    AddInput(new EingabeFunktion("Touch Stick X-", [] { return -g_touch[TOUCH_STICK_X].load(); }));
    AddInput(new EingabeFunktion("Touch Stick Y+", [] { return g_touch[TOUCH_STICK_Y].load(); }));
    AddInput(new EingabeFunktion("Touch Stick Y-", [] { return -g_touch[TOUCH_STICK_Y].load(); }));
  }
  std::string GetName() const override { return "Touch"; }
  std::string GetSource() const override { return "GCController"; }
};

class DolphinBarDevice final : public Core::Device
{
public:
  DolphinBarDevice()
  {
    for (GCKeyCode k = 0x04; k <= 0xE7; ++k)
    {
      char name[16];
      std::snprintf(name, sizeof(name), "Key 0x%02X", unsigned(k));
      AddInput(new EingabeFunktion(name, [k] {
        GCKeyboardInput* t = GCKeyboard.coalescedKeyboard.keyboardInput;
        return t && [t buttonForKeyCode:k].pressed ? 1.f : 0.f;
      }));
    }
    auto klick = [&](const char* name, GCControllerButtonInput* (^get)(GCMouseInput*)) {
      AddInput(new EingabeFunktion(name, [get] {
        GCMouseInput* m = GCMouse.current.mouseInput;
        return m && get(m).pressed ? 1.f : 0.f;
      }));
    };
    klick("Click Left", ^(GCMouseInput* m) { return m.leftButton; });
    klick("Click Right", ^(GCMouseInput* m) { return m.rightButton; });
    klick("Click Middle", ^(GCMouseInput* m) { return m.middleButton; });
    AddInput(new EingabeFunktion("Cursor X+", [] { return g_cursor_x.load(); }));
    AddInput(new EingabeFunktion("Cursor X-", [] { return -g_cursor_x.load(); }));
    AddInput(new EingabeFunktion("Cursor Y+", [] { return g_cursor_y.load(); }));
    AddInput(new EingabeFunktion("Cursor Y-", [] { return -g_cursor_y.load(); }));
    // Zeiger: Mausbewegung aufsummieren (gesperrter Mauszeiger im Spiel liefert Rohwerte)
    GCMouse.current.mouseInput.mouseMovedHandler = ^(GCMouseInput*, float dx, float dy) {
      constexpr float schritt = 1.f / 600.f;
      g_cursor_x = std::clamp(g_cursor_x.load() + dx * schritt, -1.f, 1.f);
      g_cursor_y = std::clamp(g_cursor_y.load() + dy * schritt, -1.f, 1.f);
    };
  }
  std::string GetName() const override { return "DolphinBar"; }
  std::string GetSource() const override { return "GCController"; }
};
#endif

class Backend final : public ciface::InputBackend
{
public:
  explicit Backend(ControllerInterface* ci) : InputBackend(ci)
  {
    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    ControllerInterface* ci_ptr = ci;
    m_connect = [nc addObserverForName:GCControllerDidConnectNotification
                                object:nil
                                 queue:nil
                            usingBlock:^(NSNotification*) { ci_ptr->RefreshDevices(); }];
    m_disconnect = [nc addObserverForName:GCControllerDidDisconnectNotification
                                   object:nil
                                    queue:nil
                               usingBlock:^(NSNotification*) { ci_ptr->RefreshDevices(); }];
#if !TARGET_OS_TV
    for (NSNotificationName n in @[GCMouseDidConnectNotification, GCKeyboardDidConnectNotification])
      [m_weitere addObject:[nc addObserverForName:n object:nil queue:nil usingBlock:^(NSNotification*) {
                  ci_ptr->RefreshDevices();
                }]];
#endif
    [::GCController startWirelessControllerDiscoveryWithCompletionHandler:nil];
  }
  ~Backend() override
  {
    [[NSNotificationCenter defaultCenter] removeObserver:m_connect];
    [[NSNotificationCenter defaultCenter] removeObserver:m_disconnect];
    for (id o in m_weitere)
      [[NSNotificationCenter defaultCenter] removeObserver:o];
  }

  void PopulateDevices() override
  {
    for (::GCController* c in [::GCController controllers])
    {
      if (c.extendedGamepad)
        GetControllerInterface().AddDevice(std::make_shared<GamepadDevice>(c));
    }
#if !TARGET_OS_TV
    GetControllerInterface().AddDevice(std::make_shared<DolphinBarDevice>());
    GetControllerInterface().AddDevice(std::make_shared<TouchDevice>());
#endif
  }

private:
  id m_connect;
  id m_disconnect;
  NSMutableArray* m_weitere = [NSMutableArray array];
};
}  // namespace

void TouchSetzen(TouchTaste taste, float wert)
{
#if !TARGET_OS_TV
  g_touch[taste] = wert;
#endif
}

std::unique_ptr<ciface::InputBackend> CreateInputBackend(ControllerInterface* controller_interface)
{
  return std::make_unique<Backend>(controller_interface);
}
}  // namespace ciface::GCController
