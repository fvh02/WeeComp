// WiiRecomp: Controller-Backend für tvOS (Apples GameController-Framework)
#pragma once

#include <memory>

#include "InputCommon/ControllerInterface/InputBackend.h"

class ControllerInterface;

namespace ciface::GCController
{
std::unique_ptr<ciface::InputBackend> CreateInputBackend(ControllerInterface* controller_interface);

// Touch-Steuerung auf dem iPhone/iPad (Gerät "GCController/0/Touch"): die Bildschirm-Tasten setzen hier ihren Zustand
enum TouchTaste
{
  TOUCH_A, TOUCH_B, TOUCH_X, TOUCH_Y, TOUCH_L, TOUCH_R, TOUCH_Z, TOUCH_START,
  TOUCH_HOCH, TOUCH_RUNTER, TOUCH_LINKS, TOUCH_RECHTS,
  TOUCH_STICK_X, TOUCH_STICK_Y,  // -1..1
  TOUCH_ANZAHL
};
void TouchSetzen(TouchTaste taste, float wert);
}
