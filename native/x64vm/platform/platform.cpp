#include "platform/platform.h"

#include <sched.h>
#include <unistd.h>

namespace x64vm::platform {

bool set_thread_affinity(const std::vector<int>& cpu_indices) {
  if (cpu_indices.empty()) return false;
  cpu_set_t set;
  CPU_ZERO(&set);
  long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
  if (ncpu <= 0) return false;
  for (int c : cpu_indices) {
    if (c >= 0 && c < ncpu) CPU_SET(c, &set);
  }
  return sched_setaffinity(0, sizeof(set), &set) == 0;
}

std::vector<int> preferred_tcg_cores(int count) {
  // Poco X3 Pro / SD860 topology: 0=Gold(3.2), 1-3=Silver(2.42), 4-7=Little(1.8).
  // For TCG, prefer Gold first, then Silver — matches Kryo 485 ordering.
  static const int order[] = {0, 1, 2, 3, 4, 5, 6, 7};
  std::vector<int> out;
  if (count < 1) count = 1;
  if (count > 8) count = 8;
  for (int i = 0; i < count; i++) out.push_back(order[i]);
  return out;
}

std::string thermal_status_name(int level) {
  switch (level) {
    case 0: return "NONE";
    case 1: return "LIGHT";
    case 2: return "MODERATE";
    case 3: return "SEVERE";      // note: Android SEVERE=3, CRITICAL=4
    case 4: return "CRITICAL";
    case 5: return "EMERGENCY";
    case 6: return "SHUTDOWN";
    default: return "UNKNOWN";
  }
}

}  // namespace x64vm::platform
