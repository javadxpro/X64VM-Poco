#include "vm/vm_config.h"

#include <cstdio>
#include <sys/stat.h>

namespace x64vm {

static bool file_exists(const std::string& p) {
  struct stat st;
  return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string VmConfig::validate() const {
  if (ram_mb < 512)  return "ram_mb must be >= 512";
  if (ram_mb > 6144) return "ram_mb must be <= 6144 (device has 8 GB shared with Android)";
  if (smp < 1) return "smp must be >= 1";
  if (smp > 6) return "smp must be <= 6 (Snapdragon 860: 1 Gold + 3 Silver + 2 Little max useful)";
  if (qemu_binary.empty()) return "qemu_binary path is required";
  if (fw_code.empty())     return "firmware code (OVMF) path is required";
  if (fw_vars.empty())     return "firmware vars (NVRAM) path is required";
  if (work_dir.empty())    return "work_dir is required";
  if (!file_exists(qemu_binary)) return "qemu_binary not found: " + qemu_binary;
  if (!file_exists(fw_code))     return "firmware code not found: " + fw_code;
  if (!disk_image.empty()) {
    if (!file_exists(disk_image))
      return "disk_image not found: " + disk_image;
    if (disk_format != "qcow2" && disk_format != "raw")
      return "disk_format must be qcow2 or raw";
    if (disk_interface != "ide" && disk_interface != "virtio")
      return "disk_interface must be ide or virtio";
  }
  if (!iso_image.empty() && !file_exists(iso_image))
    return "iso_image not found: " + iso_image;
  if (boot_from != "auto" && boot_from != "disk" && boot_from != "cdrom")
    return "boot_from must be auto, disk or cdrom";
  if (max_frame_fps < 0 || max_frame_fps > 30) return "max_frame_fps must be in [0,30]";
  return "";
}

std::vector<std::string> VmConfig::to_qemu_args() const {
  std::vector<std::string> a;
  a = {
    "-machine", "q35",
    "-m", std::to_string(ram_mb),
    "-smp", std::to_string(smp),
    "-display", "none",                 // M1: frames via QMP screendump (frame_sink)
    "-vga", "std",                      // keep a console so screendump works
    "-net", "none",                     // M2: user-mode networking
    "-qmp", "unix:" + work_dir + "/qmp.sock,server,nowait",
    "-D", work_dir + "/qemu.log",
    "-d", "guest_errors",
    "-debugcon", "file:" + work_dir + "/uefi.log",
    "-global", "isa-debugcon.iobase=0x402",
  };
  // Option ROMs (vgabios-stdvga.bin, kvmvapic.bin) live next to the firmware:
  // assets/firmware on device, build/pc-bios on the host. Without -L the
  // Android build has no datadir and dies during machine init with
  // "failed to find romfile".
  std::string bios_dir = fw_code;
  auto slash = bios_dir.find_last_of('/');
  if (slash != std::string::npos) bios_dir = bios_dir.substr(0, slash);
  a.push_back("-L");
  a.push_back(bios_dir);
  // boot order: ISO attached → cdrom first (Windows installer path)
  std::string order = "c";
  if (boot_from == "cdrom" || (boot_from == "auto" && !iso_image.empty()))
    order = "dc";
  else if (boot_from == "disk")
    order = "c";
  a.push_back("-boot");
  a.push_back("order=" + order);

  // pflash: code read-only + writable vars copy
  a.push_back("-drive");
  a.push_back("if=pflash,format=raw,readonly=on,file=" + fw_code);
  a.push_back("-drive");
  a.push_back("if=pflash,format=raw,file=" + fw_vars);
  if (!disk_image.empty()) {
    a.push_back("-drive");
    a.push_back("if=" + disk_interface + ",format=" + disk_format + ",file=" + disk_image);
  }
  if (!iso_image.empty()) {
    a.push_back("-drive");
    a.push_back("if=ide,media=cdrom,readonly=on,file=" + iso_image);
  }
  return a;
}

}  // namespace x64vm
