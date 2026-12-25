#include "ecmcTrajectoryTrapetz.h"
#include <cmath>
#include <iostream>

int main() {
  constexpr double dt = .001;
  ecmcAxisData data;
  ecmcTrajectoryTrapetz trajectory(data, dt);
  data.status_.statusWord_.enable = data.status_.statusWord_.enabled = true;
  data.status_.statusWord_.trajsource = ECMC_DATA_SOURCE_INTERNAL;
  trajectory.setEnable(true);
  trajectory.setAcc(2);
  trajectory.setDec(1);
  trajectory.setEmergDec(4);
  trajectory.setCurrentPosSet(0);
  trajectory.setStartPos(0);
  trajectory.setMotionMode(ECMC_MOVE_MODE_POS);
  trajectory.setTargetVel(.1);
  trajectory.setTargetPos(.1);
  if (trajectory.setExecute(true)) return 1;
  double position = 0;
  unsigned cycles = 0;
  do {
    position = trajectory.getNextPosSet();
    ++cycles;
    if (!std::isfinite(position) || position < -1e-12 ||
        position > .1 + 1e-12 || std::abs(trajectory.getNextVel()) > .1 + 1e-12)
      return 2;
  } while (trajectory.getBusy() && cycles < 10000);
  if (trajectory.getBusy() || std::abs(position - .1) > 1e-12 ||
      trajectory.getNextVel() != 0) return 3;
  std::cout << "ECMC native trajectory: position=" << position
            << " cycles=" << cycles << '\n';
  return 0;
}
