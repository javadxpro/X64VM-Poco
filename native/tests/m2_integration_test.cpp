// M2 integration test (host): exercises the real code paths end-to-end —
//   storage::create_qcow2 → VmConfig(disk+iso) → VmRuntime start (QMP) →
//   query-block → input-send-event → screendump/frame_sink → stop/reap.
// Build+run via scripts/run-m2-test.sh. Exit 0 = PASS.
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "render/frame_sink.h"
#include "vm/storage.h"
#include "vm/vm_config.h"
#include "vm/vm_runtime.h"

using namespace x64vm;

static int failures = 0;
#define CHECK(cond, msg)                                        \
  do {                                                          \
    if (cond) { printf("  \xe2\x9c\x93 %s\n", msg); }           \
    else { printf("  \xe2\x9c\x97 FAIL: %s\n", msg); failures++; } \
  } while (0)

static std::string read_file(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)),
                     std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
  if (argc < 5) {
    fprintf(stderr, "usage: %s <qemu> <qemu-img> <bios-dir> <work-dir>\n", argv[0]);
    return 2;
  }
  const std::string qemu = argv[1], qimg = argv[2], bios = argv[3], work = argv[4];
  mkdir(work.c_str(), 0700);

  printf("[1] storage: create_qcow2\n");
  std::string err;
  std::string disk = work + "/disk.qcow2";
  unlink(disk.c_str());
  CHECK(storage::create_qcow2(qimg, disk, 1, &err), "create 1 GB qcow2");
  std::string info = storage::image_info(qimg, disk);
  CHECK(info.find("qcow2") != std::string::npos, "qemu-img info reports qcow2");
  CHECK(info.find("virtual size") != std::string::npos, "image has virtual size");

  printf("[2] fixtures: dummy ISO + vars copy\n");
  std::string iso = work + "/install.iso";
  {
    std::ofstream o(iso, std::ios::binary);
    std::vector<char> junk(64 * 1024, 0);
    for (size_t i = 0; i < junk.size(); i++) junk[i] = (char)(i * 31 + 7);
    o.write(junk.data(), (std::streamsize)junk.size());
  }
  CHECK(read_file(iso).size() == 64 * 1024, "dummy ISO written");
  std::string vars = work + "/vars.fd";
  {
    std::string v = read_file(bios + "/edk2-i386-vars.fd");
    CHECK(!v.empty(), "OVMF vars template readable");
    std::ofstream o(vars, std::ios::binary);
    o.write(v.data(), (std::streamsize)v.size());
  }

  printf("[3] VmConfig(disk + ISO) validate\n");
  VmConfig cfg;
  cfg.qemu_binary = qemu;
  cfg.fw_code = bios + "/edk2-x86_64-code.fd";
  cfg.fw_vars = vars;
  cfg.work_dir = work;
  cfg.qemu_img_binary = qimg;
  cfg.disk_image = disk;
  cfg.disk_format = "qcow2";
  cfg.iso_image = iso;
  cfg.boot_from = "auto";
  cfg.ram_mb = 512;
  cfg.smp = 2;
  cfg.max_frame_fps = 2;
  std::string verr = cfg.validate();
  CHECK(verr.empty(), ("validate: " + (verr.empty() ? std::string("ok") : verr)).c_str());
  if (!verr.empty()) return 1;

  // boot order must resolve to cdrom-first when ISO attached
  {
    auto args = cfg.to_qemu_args();
    bool saw = false;
    for (size_t i = 0; i + 1 < args.size(); i++)
      if (args[i] == "-boot" && args[i + 1] == "order=dc") saw = true;
    CHECK(saw, "boot order=dc (ISO attached → Windows-install path)");
    saw = false;
    for (size_t i = 0; i + 1 < args.size(); i++)
      if (args[i] == "-drive" && args[i + 1].find("if=ide,format=qcow2") == 0) saw = true;
    CHECK(saw, "AHCI (if=ide) disk drive arg present — Windows-compatible");
    saw = false;
    for (size_t i = 0; i + 1 < args.size(); i++)
      if (args[i] == "-drive" && args[i + 1].find("media=cdrom") != std::string::npos) saw = true;
    CHECK(saw, "ide cdrom drive arg present");
  }

  printf("[4] VmRuntime start (QMP handshake)\n");
  VmRuntime rt(cfg);
  rt.set_logger([](const std::string& m) { printf("    [vm] %s\n", m.c_str()); });
  CHECK(rt.start(&err), ("start: " + (err.empty() ? std::string("ok") : err)).c_str());
  if (!err.empty() && failures) return 1;
  int pid = rt.status().pid;

  printf("[5] firmware + state\n");
  bool log_ok = false, running = false;
  for (int i = 0; i < 60; i++) {           // up to ~12 s
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (rt.status().state == VmState::Running) running = true;
    if (rt.firmware_log_tail(4096).size() > 32) { log_ok = true; break; }
  }
  CHECK(running, "state == running");
  CHECK(log_ok, "firmware debugcon log produced output");

  printf("[6] query-block (disk + cdrom visible to guest)\n");
  std::string blocks = rt.block_status_json(&err);
  CHECK(blocks.find("disk.qcow2") != std::string::npos, "qcow2 listed in query-block");
  CHECK(blocks.find("install.iso") != std::string::npos, "ISO listed in query-block");

  printf("[7] input: QMP input-send-event\n");
  err.clear();
  CHECK(rt.send_key("a", true, &err) && rt.send_key("a", false, &err),
        ("key events accepted" + (err.empty() ? std::string() : " — " + err)).c_str());
  err.clear();
  CHECK(rt.send_mouse_rel(12, -4, &err), "relative mouse motion accepted");
  err.clear();
  CHECK(rt.send_mouse_button(0, true, &err) && rt.send_mouse_button(0, false, &err),
        "mouse button events accepted");

  printf("[8] display: screendump → frame_sink RGBA\n");
  std::string ppm;
  err.clear();
  bool got = rt.capture_frame(3000, &ppm, &err);
  CHECK(got, ("screendump" + (err.empty() ? std::string() : " — " + err)).c_str());
  if (got) {
    RgbaFrame f;
    std::string ferr;
    CHECK(load_ppm_as_rgba(ppm, &f, &ferr) && f.width > 0 && f.height > 0,
          "PPM parsed to RGBA");
  }

  printf("[9] stop + reap\n");
  CHECK(rt.stop(&err), "stop");
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(kill(pid, 0) != 0 && errno == ESRCH, "qemu process reaped (ESRCH)");
  CHECK(rt.status().state == VmState::Stopped, "state == stopped");

  if (failures == 0) {
    printf("\nM2 INTEGRATION TEST: ALL PASS\n");
    return 0;
  }
  printf("\nM2 INTEGRATION TEST: %d FAILURES\n", failures);
  return 1;
}
