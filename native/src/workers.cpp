#include "physim/types.hpp"

#include <algorithm>
#include <thread>

namespace physim {

int hardwareWorkerHint() {
  const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
  int physical = static_cast<int>(hw);
  if (hw >= 4 && (hw % 2u) == 0u) {
    physical = static_cast<int>(hw / 2u);
  }
  return std::clamp(physical, 1, 8);
}

int resolveWorkerCount(bool workerAuto, int requested) {
  if (workerAuto) {
    return hardwareWorkerHint();
  }
  if (requested <= 1) {
    return 1;
  }
  if (requested <= 2) {
    return 2;
  }
  if (requested <= 4) {
    return 4;
  }
  return 8;
}

}  // namespace physim
