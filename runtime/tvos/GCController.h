// WiiRecomp: Controller-Backend für tvOS (Apples GameController-Framework)
#pragma once

#include <memory>

#include "InputCommon/ControllerInterface/InputBackend.h"

class ControllerInterface;

namespace ciface::GCController
{
std::unique_ptr<ciface::InputBackend> CreateInputBackend(ControllerInterface* controller_interface);
}
