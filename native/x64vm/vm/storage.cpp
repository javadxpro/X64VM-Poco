#include "vm/storage.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <ctime>
#include <vector>

namespace x64vm::storage {

// Runs a short-lived helper (qemu-img) and returns its exit status.
// stdout/stderr are piped so callers can surface diagnostics.
static int run_capture(const std::vector<std::string>& args,
                       std::string* out, int timeout_sec) {
  int pipefd[2];
  if (pipe(pipefd) != 0) return -1;
  pid_t pid = fork();
  if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return -1; }
  if (pid == 0) {
    close(pipefd[0]);
    dup2(pipefd[1], 1);
    dup2(pipefd[1], 2);
    close(pipefd[1]);
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& s : args) argv.push_back(const_cast<char*>(s.c_str()));
    argv.push_back(nullptr);
    execv(args[0].c_str(), argv.data());
    _exit(127);
  }
  close(pipefd[1]);
  std::string buf;
  char tmp[512];
  // simple bounded read; qemu-img exits promptly, timeout as a guard
  time_t deadline = time(nullptr) + timeout_sec;
  fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  for (;;) {
    ssize_t n = read(pipefd[0], tmp, sizeof(tmp));
    if (n > 0) {
      buf.append(tmp, (size_t)n);
    } else if (n == 0) {
      break;  // child closed stdout → exited soon
    } else {
      if (time(nullptr) > deadline) {
        kill(pid, SIGKILL);
        break;
      }
      // check for exit while child still running
      int st = 0;
      if (waitpid(pid, &st, WNOHANG) == pid) {
        // drain whatever remains
        fcntl(pipefd[0], F_SETFL, 0);
        while ((n = read(pipefd[0], tmp, sizeof(tmp))) > 0) buf.append(tmp, (size_t)n);
        close(pipefd[0]);
        if (WIFEXITED(st)) {
          if (out) *out = buf;
          return WEXITSTATUS(st);
        }
        return -1;
      }
      usleep(20 * 1000);
    }
  }
  close(pipefd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  if (out) *out = buf;
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

bool create_qcow2(const std::string& qemu_img_binary,
                  const std::string& path,
                  int size_gb,
                  std::string* err) {
  if (qemu_img_binary.empty()) { if (err) *err = "qemu-img path not set"; return false; }
  if (size_gb < 1 || size_gb > 2048) {
    if (err) *err = "size_gb must be in [1, 2048]";
    return false;
  }
  struct stat st;
  if (stat(path.c_str(), &st) == 0) {
    if (err) *err = "image already exists: " + path;
    return false;
  }
  std::string out;
  int rc = run_capture({qemu_img_binary, "create", "-f", "qcow2", path,
                        std::to_string(size_gb) + "G"},
                       &out, 60);
  if (rc != 0) {
    if (err) *err = "qemu-img create failed (rc=" + std::to_string(rc) + "): " + out;
    return false;
  }
  if (stat(path.c_str(), &st) != 0 || st.st_size < 4096) {
    if (err) *err = "image not created: " + path;
    return false;
  }
  return true;
}

std::string image_info(const std::string& qemu_img_binary,
                       const std::string& path) {
  if (qemu_img_binary.empty()) return "";
  std::string out;
  if (run_capture({qemu_img_binary, "info", path}, &out, 30) != 0)
    return "";
  return out;
}

}  // namespace x64vm::storage
