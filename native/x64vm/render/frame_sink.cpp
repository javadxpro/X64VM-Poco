#include "render/frame_sink.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace x64vm {

// Reads one PPM "token" (header fields/comments) from a FILE.
static bool read_ppm_token(FILE* f, std::string* tok) {
  tok->clear();
  int c;
  for (;;) {
    c = fgetc(f);
    if (c == EOF) return false;
    if (c == '#') {  // comment to end of line
      while (c != EOF && c != '\n') c = fgetc(f);
      continue;
    }
    if (!isspace(c)) break;
  }
  while (c != EOF && !isspace(c)) {
    tok->push_back((char)c);
    c = fgetc(f);
  }
  return !tok->empty();
}

bool load_ppm_as_rgba(const std::string& path, RgbaFrame* out, std::string* err) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) { if (err) *err = "cannot open " + path; return false; }

  std::string tok;
  if (!read_ppm_token(f, &tok) || tok != "P6") {
    fclose(f);
    if (err) *err = "not a binary PPM (P6)";
    return false;
  }
  int w = 0, h = 0, maxval = 0;
  bool ok = read_ppm_token(f, &tok) && (w = atoi(tok.c_str())) > 0 &&
            read_ppm_token(f, &tok) && (h = atoi(tok.c_str())) > 0 &&
            read_ppm_token(f, &tok) && (maxval = atoi(tok.c_str())) > 0 &&
            maxval <= 255;
  if (!ok) { fclose(f); if (err) *err = "bad PPM header"; return false; }
  // read_ppm_token consumed exactly one whitespace after maxval (PPM spec:
  // single whitespace before raster) — token reader already ate it.

  out->width = w;
  out->height = h;
  out->rgba.resize((size_t)w * h * 4);
  std::vector<uint8_t> row((size_t)w * 3);
  uint8_t* dst = out->rgba.data();
  for (int y = 0; y < h; y++) {
    if (fread(row.data(), 1, row.size(), f) != row.size()) {
      fclose(f);
      if (err) *err = "truncated PPM raster";
      return false;
    }
    uint8_t* d = dst + (size_t)y * w * 4;
    for (int x = 0; x < w; x++) {
      d[x * 4 + 0] = row[x * 3 + 0];
      d[x * 4 + 1] = row[x * 3 + 1];
      d[x * 4 + 2] = row[x * 3 + 2];
      d[x * 4 + 3] = 255;
    }
  }
  fclose(f);
  return true;
}

}  // namespace x64vm
