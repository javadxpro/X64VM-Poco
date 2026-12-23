// Owns the QEMU process lifecycle: start/pause/resume/stop, status monitoring,
// thermal guard, and frame capture hookup. One instance per VM.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "vm/qmp_client.h"
#include "vm/vm_config.h"

namespace x64vm {

enum class VmState { Stopped, Starting, Running, Paused, Failed };

struct VmStatus {
  VmState state = VmState::Stopped;
  int pid = -1;
  std::string last_error;
  std::string thermal_action;   // "", "paused:thermal", ...
  int thermal_level = 0;        // 0..6 (Android PowerManager.THERMAL_STATUS_*)
  bool thermal_pause_active = false;
};

class VmRuntime {
 public:
  using LogFn = std::function<void(const std::string&)>;

  explicit VmRuntime(VmConfig cfg);
  ~VmRuntime();
  VmRuntime(const VmRuntime&) = delete;
  VmRuntime& operator=(const VmRuntime&) = delete;

  // Lifecycle (thread-safe; called from JNI/UI thread)
  bool start(std::string* err);
  bool pause(std::string* err);
  bool resume(std::string* err);
  bool stop(std::string* err);          // graceful QMP quit, then SIGKILL fallback

  VmStatus status() const;
  std::string firmware_log_tail(size_t max_bytes = 8192) const;  // uefi.log tail

  // Capture the current guest console as a binary PPM (M1 display path;
  // parse with render/frame_sink.h). Returns path via *ppm_path.
  bool capture_frame(int timeout_ms, std::string* ppm_path, std::string* err);

  // ---- input (M2): QMP input-send-event --------------------------------
  // qcode: QKeyCode name ("a", "ret", "spc", "up", "f1", "shift_l", ...).
  bool send_key(const std::string& qcode, bool down, std::string* err);
  // Relative pointer motion (units guest-space) + buttons: 0=left,1=right,2=middle.
  bool send_mouse_rel(int dx, int dy, std::string* err);
  bool send_mouse_button(int button, bool down, std::string* err);

  // ---- storage visibility (M2): QMP query-block as JSON -----------------
  std::string block_status_json(std::string* err);

  // Thermal guard: level from Android Thermal API (0 = none .. 6 = shutdown).
  // At >= THERMAL_STATUS_SEVERE(3) the runtime auto-pauses the guest.
  void set_thermal_level(int level);

  void set_logger(LogFn fn);

 private:
  void monitor_loop();                  // state + thermal watchdog (500 ms tick)
  bool qmp_connect(std::string* err);
  void reap_child();                    // waitpid + state transition
  bool spawn(std::string* err);

  VmConfig cfg_;
  mutable std::mutex mu_;    // lifecycle ops
  mutable std::mutex err_mu_; // last_error_ (monitor thread writes)
  QmpClient qmp_;
  std::atomic<int> pid_{-1};
  std::atomic<VmState> state_{VmState::Stopped};
  std::atomic<int> thermal_level_{0};
  std::atomic<bool> thermal_paused_{false};
  std::atomic<bool> monitor_exit_{false};
  // failure forensics: last /proc sample of the child (monitor thread)
  std::atomic<long> last_rss_kb_{0};
  std::atomic<int> last_oom_score_{-1};
  std::atomic<int> last_oom_adj_{-10001};
  std::atomic<long long> start_steady_ms_{0};
  bool boot_tap_down_ = false;  // monitor-thread backup key injector (its own thread only)
  std::string last_error_;
  std::string thermal_action_;
  LogFn log_;
  std::thread monitor_;
};

}  // namespace x64vm
