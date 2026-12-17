// M1 display path: convert QMP screendump PPM (P6, binary RGB) into RGBA
// bytes suitable for an Android Bitmap / SurfaceView upload.
// (M4 replaces the capture backend with virtio-gpu + Adreno GL/Vulkan;
//  the consumer side of this interface stays unchanged.)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace x64vm {

struct RgbaFrame {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> rgba;  // width*height*4, row-major, top-down
  bool valid() const { return width > 0 && height > 0 && rgba.size() == (size_t)width * height * 4; }
};

// Parses a binary PPM (P6) file. Returns false on any malformed input.
bool load_ppm_as_rgba(const std::string& path, RgbaFrame* out, std::string* err);

}  // namespace x64vm
