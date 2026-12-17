// X64VM-Poco: validated virtual machine configuration.
// All guest-visible resources are bounded by safe limits for the Poco X3 Pro
// (8 GB RAM, Snapdragon 860) — see docs/architecture.md "Safety limits".
#pragma once
#include <string>
#include <vector>

namespace x64vm {

struct VmConfig {
  // guest resources (validated)
  int ram_mb = 1024;        // [512 .. 6144]
  int smp = 2;              // [1 .. 6]  (big.LITTLE aware scheduling later)
  // host-side paths
  std::string qemu_binary;   // path to qemu-system-x86_64 (executable .so trick or /data/local/tmp)
  std::string fw_code;       // edk2-x86_64-code.fd (read-only pflash)
  std::string fw_vars;       // writable NVRAM copy (created from template on first start)
  std::string work_dir;      // app-private dir: qmp socket, debugcon, disk images
  std::string disk_image;    // optional qcow2/raw path ("" = no disk)
  std::string disk_format = "qcow2";  // "qcow2" | "raw" (validated when disk set)
  // "ide" (default; q35 maps to AHCI — Windows has built-in storahci drivers,
  // so the installer sees the disk) or "virtio" (Linux guests, needs drivers).
  std::string disk_interface = "ide";
  std::string iso_image;     // optional ISO path     ("" = none)
  // "auto" → cdrom-first when an ISO is attached (Windows install), else disk;
  // "disk" / "cdrom" force the order.
  std::string boot_from = "auto";
  std::string qemu_img_binary;  // for storage::create_qcow2 ("" = cannot create)
  int max_frame_fps = 4;     // screendump-based frame capture rate (M1 display path)

  // Returns "" if valid, otherwise a human-readable error.
  std::string validate() const;

  // Full QEMU argument vector for this configuration (no shell involved).
  std::vector<std::string> to_qemu_args() const;
};

}  // namespace x64vm
