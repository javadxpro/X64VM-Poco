#include "vm/vm_runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

namespace x64vm {

static constexpr int kThermalSevere = 3;  // PowerManager.THERMAL_STATUS_SEVERE

VmRuntime::VmRuntime(VmConfig cfg) : cfg_(std::move(cfg)) {}

VmRuntime::~VmRuntime() {
  monitor_exit_ = true;
  if (monitor_.joinable()) monitor_.join();
  std::string ignored;
  stop(&ignored);
}

void VmRuntime::set_logger(LogFn fn) { std::lock_guard<std::mutex> l(mu_); log_ = fn; }

static void log_line(const std::function<void(const std::string&)>& fn,
                     const std::string& s) {
  if (fn) fn(s);
}

// Tail of a log file for failure reports (spawn/exec diagnostics).
static std::string read_file_tail(const std::string& path, size_t max_bytes) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return "";
  f.seekg(0, std::ios::end);
  std::streamoff sz = f.tellg();
  if (sz <= 0) return "";
  if (sz > (std::streamoff)max_bytes)
    f.seekg(-(std::streamoff)max_bytes, std::ios::end);
  else
    f.seekg(0, std::ios::beg);
  std::string s((std::istreambuf_iterator<char>(f)),
                std::istreambuf_iterator<char>());
  if (!s.empty() && sz > (std::streamoff)max_bytes) {
    size_t nl = s.find('\n');  // drop the partial first line after seek
    if (nl != std::string::npos && nl + 1 < s.size()) s = s.substr(nl + 1);
  }
  return s;
}

static long long steady_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool VmRuntime::spawn(std::string* err) {
  const std::string sock = cfg_.work_dir + "/qmp.sock";
  unlink(sock.c_str());

  pid_t pid = fork();
  if (pid < 0) {
    if (err) *err = std::string("fork failed: ") + strerror(errno);
    return false;
  }
  if (pid == 0) {
    // child: own session, redirect stdio
    setsid();
    // Do NOT PR_SET_PDEATHSIG here: start() forks from a short-lived Kotlin
    // worker thread, and Linux fires the death signal when that *thread* exits
    // (exit.c forget_original_parent → group_send_sig_info), reparenting the
    // child inside the still-alive app — killing qemu milliseconds after
    // "VM started" (observed: SIGKILL, lived 0 s, adj 0, silent stderr).
    // Orphan cleanup on Android: killProcessGroup on app death + stopVm().
    if (getppid() == 1) _exit(1);  // fork raced with app-process death
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, 0); dup2(devnull, 1);
      if (devnull > 2) close(devnull);
    }
    // stderr → work_dir/qemu-stderr.log: linker/exec errors must survive
    // (they used to go to /dev/null, making handshake failures opaque).
    int efd = open((cfg_.work_dir + "/qemu-stderr.log").c_str(),
                   O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (efd >= 0) {
      dup2(efd, 2);
      if (efd > 2) close(efd);
    }
    std::vector<std::string> args_storage = cfg_.to_qemu_args();
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(cfg_.qemu_binary.c_str()));
    for (auto& s : args_storage) argv.push_back(const_cast<char*>(s.c_str()));
    argv.push_back(nullptr);
    execv(cfg_.qemu_binary.c_str(), argv.data());
    dprintf(2, "execv(%s) failed: %s (errno=%d)\n", cfg_.qemu_binary.c_str(),
            strerror(errno), errno);
    _exit(127);  // exec failed
  }
  pid_ = pid;
  return true;
}

bool VmRuntime::qmp_connect(std::string* err) {
  const std::string sock = cfg_.work_dir + "/qmp.sock";
  // QEMU creates the socket early in its init; retry up to ~10 s — a cold
  // first exec on a phone (66 MB binary, page-in) can exceed 3 s.
  for (int i = 0; i < 100; i++) {
    if (qmp_.connect(sock, 500)) return true;
    if (state_ == VmState::Stopped) break;  // child died already
    usleep(100 * 1000);
  }
  if (err) *err = "QMP handshake failed (socket: " + sock + ")";
  return false;
}

bool VmRuntime::start(std::string* err) {
  std::lock_guard<std::mutex> l(mu_);
  VmState s = state_.load();
  if (s == VmState::Running || s == VmState::Paused || s == VmState::Starting) {
    if (err) *err = "VM already active";
    return false;
  }
  std::string verr = cfg_.validate();
  if (!verr.empty()) { if (err) *err = verr; return false; }
  mkdir(cfg_.work_dir.c_str(), 0700);  // app-private; ok if exists

  state_ = VmState::Starting;
  if (monitor_.joinable()) monitor_.join();  // previous session's thread
  { std::lock_guard<std::mutex> e(err_mu_); last_error_.clear(); }
  thermal_paused_ = false;
  thermal_action_.clear();

  if (!spawn(err)) {
    state_ = VmState::Failed;
    std::lock_guard<std::mutex> e(err_mu_);
    last_error_ = err ? *err : "spawn failed";
    return false;
  }
  if (!qmp_connect(err)) {
    // Diagnose before killing: did the child die (exec/linker/arg error) or
    // is it alive with no socket? Append exit status + stderr tail so the
    // failure is self-explaining instead of a bare handshake error.
    int p = pid_.load();
    int st = 0;
    bool exited = false;
    if (p > 0) {
      for (int i = 0; i < 20 && !exited; ++i) {
        if (waitpid(p, &st, WNOHANG) == p) { exited = true; break; }
        usleep(50 * 1000);
      }
      if (!exited) { kill(p, SIGKILL); waitpid(p, &st, 0); }
      pid_ = -1;
    }
    if (state_ != VmState::Failed) state_ = VmState::Failed;
    if (err) {
      std::string msg = *err;
      if (p > 0) {
        if (exited) {
          if (WIFEXITED(st))
            msg += "; qemu exited: code " + std::to_string(WEXITSTATUS(st));
          else if (WIFSIGNALED(st))
            msg += "; qemu killed: signal " + std::to_string(WTERMSIG(st));
        } else {
          msg += "; qemu ran but never opened the socket (killed after timeout)";
        }
      }
      struct stat sb;
      const std::string sock_path = cfg_.work_dir + "/qmp.sock";
      if (stat(sock_path.c_str(), &sb) == 0)
        msg += "; qmp.sock existed (qemu got into init)";
      else
        msg += "; qmp.sock never created (died before/during early init)";
      std::string tail = read_file_tail(cfg_.work_dir + "/qemu-stderr.log", 600);
      if (!tail.empty()) msg += "\nstderr: " + tail;
      std::lock_guard<std::mutex> e(err_mu_);
      last_error_ = msg;
      *err = msg;
    }
    return false;
  }
  state_ = VmState::Running;
  monitor_exit_ = false;
  last_rss_kb_ = 0;
  last_oom_score_ = -1;
  last_oom_adj_ = -10001;
  start_steady_ms_.store(steady_ms());
  monitor_ = std::thread(&VmRuntime::monitor_loop, this);
  log_line(log_, "VM started pid=" + std::to_string(pid_.load()));
  return true;
}

bool VmRuntime::pause(std::string* err) {
  std::lock_guard<std::mutex> l(mu_);
  if (state_ != VmState::Running) { if (err) *err = "VM not running"; return false; }
  std::string qerr;
  if (!qmp_.execute("stop", nullptr, &qerr)) {
    if (err) *err = "QMP stop failed: " + qerr;
    return false;
  }
  state_ = VmState::Paused;
  return true;
}

bool VmRuntime::resume(std::string* err) {
  std::lock_guard<std::mutex> l(mu_);
  if (state_ != VmState::Paused) { if (err) *err = "VM not paused"; return false; }
  std::string qerr;
  if (!qmp_.execute("cont", nullptr, &qerr)) {
    if (err) *err = "QMP cont failed: " + qerr;
    return false;
  }
  state_ = VmState::Running;
  // thermal pause may still be active: monitor will re-pause if needed
  return true;
}

bool VmRuntime::stop(std::string* err) {
  std::lock_guard<std::mutex> l(mu_);
  int pid = pid_.load();
  if (pid <= 0) { state_ = VmState::Stopped; return true; }

  // graceful: ask QEMU to exit
  if (qmp_.connected()) {
    std::string qerr;
    qmp_.execute("quit", nullptr, &qerr);
    qmp_.close();
  }
  // wait up to 3 s, then SIGKILL
  for (int i = 0; i < 30; i++) {
    if (waitpid(pid, nullptr, WNOHANG) == pid) goto stopped;
    usleep(100 * 1000);
  }
  kill(pid, SIGKILL);
  waitpid(pid, nullptr, 0);
stopped:
  pid_ = -1;
  state_ = VmState::Stopped;
  monitor_exit_ = true;
  if (monitor_.joinable()) monitor_.join();   // safe: we hold mu_, monitor doesn't need it for exit
  monitor_exit_ = false;
  log_line(log_, "VM stopped");
  return true;
}

void VmRuntime::reap_child() {
  int pid = pid_.load();
  if (pid <= 0) return;
  int status = 0;
  if (waitpid(pid, &status, WNOHANG) == pid) {
    pid_ = -1;
    qmp_.close();
    if (state_ != VmState::Stopped) {
      state_ = VmState::Failed;
      std::string msg =
          "qemu exited prematurely (status " + std::to_string(status) + ")";
      if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);
        msg += " = signal " + std::to_string(sig);
        if (sig == 9)
            msg += " (SIGKILL delivered from outside qemu: system killer or "
                   "parent-thread death — logcat/dmesg names the sender)";
      } else if (WIFEXITED(status)) {
        msg += " = exit code " + std::to_string(WEXITSTATUS(status));
      }
      long rss = last_rss_kb_.load();
      if (rss > 0) msg += "; last RSS " + std::to_string(rss / 1024) + " MB";
      msg += "; oom_score " + std::to_string(last_oom_score_.load()) +
             " adj " + std::to_string(last_oom_adj_.load());
      long long t0 = start_steady_ms_.load();
      if (t0 > 0)
        msg += "; lived " + std::to_string((steady_ms() - t0) / 1000) + " s";
      if (!cfg_.work_dir.empty()) {
        std::string se = read_file_tail(cfg_.work_dir + "/qemu-stderr.log", 400);
        if (!se.empty()) {
          for (char& c : se)
            if (c == '\n') c = '|';
          msg += "; stderr: " + se;
        }
      }
      std::lock_guard<std::mutex> e(err_mu_);
      last_error_ = msg;
    }
  }
}

void VmRuntime::set_thermal_level(int level) {
  thermal_level_ = level;
  if (level >= kThermalSevere && state_ == VmState::Running && !thermal_paused_) {
    std::lock_guard<std::mutex> l(mu_);
    std::string qerr;
    if (qmp_.connected() && qmp_.execute("stop", nullptr, &qerr)) {
      thermal_paused_ = true;
      thermal_action_ = "paused:thermal";
      log_line(log_, "thermal guard: auto-pause at level " + std::to_string(level));
    }
  } else if (level < kThermalSevere && thermal_paused_) {
    std::lock_guard<std::mutex> l(mu_);
    std::string qerr;
    if (qmp_.connected() && qmp_.execute("cont", nullptr, &qerr)) {
      thermal_paused_ = false;
      thermal_action_.clear();
      log_line(log_, "thermal guard: resumed (level " + std::to_string(level) + ")");
    }
  }
}

void VmRuntime::monitor_loop() {
  while (!monitor_exit_) {
    reap_child();
    VmState s = state_.load();
    if (s == VmState::Failed || s == VmState::Stopped) break;
    int p = pid_.load();
    if (p > 0) {
      // failure forensics: remember the child's last RSS/oom numbers so an
      // external SIGKILL (system/memory killer) is identifiable after death.
      char path[64];
      snprintf(path, sizeof path, "/proc/%d/status", p);
      if (FILE* f = fopen(path, "r")) {
        char buf[256];
        while (fgets(buf, sizeof buf, f)) {
          if (strncmp(buf, "VmRSS:", 6) == 0) {
            long kb = 0;
            if (sscanf(buf + 6, "%ld", &kb) == 1) last_rss_kb_.store(kb);
            break;
          }
        }
        fclose(f);
      }
      snprintf(path, sizeof path, "/proc/%d/oom_score", p);
      if (FILE* f = fopen(path, "r")) {
        int v = -1;
        if (fscanf(f, "%d", &v) == 1) last_oom_score_.store(v);
        fclose(f);
      }
      snprintf(path, sizeof path, "/proc/%d/oom_score_adj", p);
      if (FILE* f = fopen(path, "r")) {
        int v = -10001;
        if (fscanf(f, "%d", &v) == 1) last_oom_adj_.store(v);
        fclose(f);
      }
    }
    // backup boot-key injection: while the Windows ISO's cdboot.efi prompt is
    // up, alternate SPACE down/up every tick so a key is always pending when
    // the prompt reads ConIn (the Kotlin injector may be absent/gated).
    if (!cfg_.iso_image.empty()) {
      long long since = steady_ms() - start_steady_ms_.load();
      if (since >= 0 && since < 180000) {
        std::string fw = read_file_tail(cfg_.work_dir + "/uefi.log", 4096);
        bool cdboot = fw.find("cdboot.efi") != std::string::npos;
        bool done = fw.find("bootmgr") != std::string::npos ||
                    fw.find("winload") != std::string::npos ||
                    fw.find("Internal Shell") != std::string::npos;
        if (cdboot && !done) {
          boot_tap_down_ = !boot_tap_down_;
          send_key("spc", boot_tap_down_, nullptr);
        }
      }
    }
    // keep qmp responsive: query-status doubles as heartbeat
    if (qmp_.connected() && s == VmState::Running) {
      std::string qerr;
      if (!qmp_.execute("query-status", nullptr, &qerr)) {
        // connection lost while running: child likely dying; reap next tick
      }
    }
    usleep(500 * 1000);
  }
}

VmStatus VmRuntime::status() const {
  VmStatus st;
  st.state = state_.load();
  st.pid = pid_.load();
  st.thermal_level = thermal_level_.load();
  st.thermal_pause_active = thermal_paused_.load();
  st.thermal_action = thermal_action_;
  std::lock_guard<std::mutex> e(err_mu_);
  st.last_error = last_error_;
  return st;
}

bool VmRuntime::capture_frame(int timeout_ms, std::string* ppm_path,
                              std::string* err) {
  if (state_ != VmState::Running && state_ != VmState::Paused) {
    if (err) *err = "VM not running";
    return false;
  }
  *ppm_path = cfg_.work_dir + "/frame.ppm";
  unlink(ppm_path->c_str());
  std::string qerr;
  // QMP screendump writes a binary PPM of the VGA console.
  if (!qmp_.execute("screendump", nullptr, &qerr,
                    "{\"filename\":\"" + *ppm_path + "\"}")) {
    if (err) *err = "screendump failed: " + qerr;
    return false;
  }
  struct stat st;
  for (int i = 0; i < timeout_ms / 20 + 1; i++) {
    if (stat(ppm_path->c_str(), &st) == 0 && st.st_size > 0) return true;
    usleep(20 * 1000);
  }
  if (err) *err = "screendump produced no file";
  return false;
}

bool VmRuntime::send_key(const std::string& qcode, bool down, std::string* err) {
  if (state_ != VmState::Running && state_ != VmState::Paused) {
    if (err) *err = "VM not running";
    return false;
  }
  std::string args = "{\"events\":[{\"type\":\"key\",\"data\":{\"down\":" +
                     std::string(down ? "true" : "false") +
                     ",\"key\":{\"type\":\"qcode\",\"data\":\"" + qcode + "\"}}}";
  args += "]}";
  std::string qerr;
  if (!qmp_.execute("input-send-event", nullptr, &qerr, args)) {
    if (err) *err = "input-send-event(key) failed: " + qerr;
    return false;
  }
  return true;
}

bool VmRuntime::send_mouse_rel(int dx, int dy, std::string* err) {
  if (state_ != VmState::Running && state_ != VmState::Paused) {
    if (err) *err = "VM not running";
    return false;
  }
  std::string args =
      "{\"events\":["
      "{\"type\":\"rel\",\"data\":{\"axis\":\"x\",\"value\":" + std::to_string(dx) + "}},"
      "{\"type\":\"rel\",\"data\":{\"axis\":\"y\",\"value\":" + std::to_string(dy) + "}}"
      "]}";
  std::string qerr;
  if (!qmp_.execute("input-send-event", nullptr, &qerr, args)) {
    if (err) *err = "input-send-event(rel) failed: " + qerr;
    return false;
  }
  return true;
}

bool VmRuntime::send_mouse_button(int button, bool down, std::string* err) {
  if (state_ != VmState::Running && state_ != VmState::Paused) {
    if (err) *err = "VM not running";
    return false;
  }
  static const char* names[] = {"left", "right", "middle"};
  const char* b = (button >= 0 && button <= 2) ? names[button] : names[0];
  std::string args = "{\"events\":[{\"type\":\"btn\",\"data\":{\"down\":" +
                     std::string(down ? "true" : "false") +
                     ",\"button\":\"" + std::string(b) + "\"}}]}";
  std::string qerr;
  if (!qmp_.execute("input-send-event", nullptr, &qerr, args)) {
    if (err) *err = "input-send-event(btn) failed: " + qerr;
    return false;
  }
  return true;
}

std::string VmRuntime::block_status_json(std::string* err) {
  if (state_ == VmState::Stopped || state_ == VmState::Failed) {
    if (err) *err = "VM not active";
    return "";
  }
  JsonValue ret;
  std::string qerr;
  if (!qmp_.execute("query-block", &ret, &qerr)) {
    if (err) *err = "query-block failed: " + qerr;
    return "";
  }
  return ret.serialize();
}

std::string VmRuntime::firmware_log_tail(size_t max_bytes) const {
  std::string path = cfg_.work_dir + "/uefi.log";
  std::ifstream f(path, std::ios::binary);
  if (!f) return "";
  f.seekg(0, std::ios::end);
  std::streamoff size = f.tellg();
  std::streamoff from = size > (std::streamoff)max_bytes ? size - max_bytes : 0;
  f.seekg(from);
  std::string out((size_t)(size - from), '\0');
  if (!out.empty()) f.read(out.data(), (std::streamsize)out.size());
  return out;
}

}  // namespace x64vm
