// WiiRecomp: Controller-Backend für tvOS (Apples GameController-Framework)
//
// Jeder Controller mit extendedGamepad wird zum Gerät "GCController/<n>/Gamepad"
// (gleicher Name für Xbox, PlayStation, Switch Pro usw.), damit eine Belegung für alle passt.

#include "Core/WiiRecomp/tvos/GCController.h"

#import <Foundation/Foundation.h>
#import <GameController/GameController.h>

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
    [::GCController startWirelessControllerDiscoveryWithCompletionHandler:nil];
  }
  ~Backend() override
  {
    [[NSNotificationCenter defaultCenter] removeObserver:m_connect];
    [[NSNotificationCenter defaultCenter] removeObserver:m_disconnect];
  }

  void PopulateDevices() override
  {
    for (::GCController* c in [::GCController controllers])
    {
      if (c.extendedGamepad)
        GetControllerInterface().AddDevice(std::make_shared<GamepadDevice>(c));
    }
  }

private:
  id m_connect;
  id m_disconnect;
};
}  // namespace

std::unique_ptr<ciface::InputBackend> CreateInputBackend(ControllerInterface* controller_interface)
{
  return std::make_unique<Backend>(controller_interface);
}
}  // namespace ciface::GCController
