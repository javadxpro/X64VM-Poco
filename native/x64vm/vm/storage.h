// Storage Engine glue: create/manage disk images via the bundled qemu-img.
// (QCOW2 thin-provisioned images are the M2 default for Windows installs.)
#pragma once
#include <string>

namespace x64vm::storage {

// Runs: <qemu_img> create -f qcow2 <path> <size_gb>G
// Returns true on qemu-img exit 0. Blocks until qemu-img finishes
// (thin qcow2 creation is metadata-only and fast even for 128 GB).
bool create_qcow2(const std::string& qemu_img_binary,
                  const std::string& path,
                  int size_gb,
                  std::string* err);

// Runs: <qemu_img> info -f <path>  → raw output (format/size/disk-size).
// Returns "" on failure.
std::string image_info(const std::string& qemu_img_binary,
                       const std::string& path);

}  // namespace x64vm::storage
