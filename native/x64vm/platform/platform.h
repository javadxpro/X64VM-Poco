// Poco/Snapdragon integration helpers: CPU affinity for vCPU threads and
// thermal status plumbing (levels mirror Android PowerManager.THERMAL_STATUS_*).
#pragma once
#include <string>
#include <vector>

namespace x64vm::platform {

// Pins the calling thread to the given CPU indices (0..N-1).
// Returns true if the affinity was applied. indices empty = no-op.
bool set_thread_affinity(const std::vector<int>& cpu_indices);

// Returns the preferred TCG worker cores for this SoC:
// big cores first (Snapdragon 860: cpu 0 = Gold @3.2, 1-3 Silver, 4-7 Little).
std::vector<int> preferred_tcg_cores(int count);

// Human-readable thermal status name (0..6).
std::string thermal_status_name(int level);

}  // namespace x64vm::platform
