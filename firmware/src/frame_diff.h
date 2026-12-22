// Finds what changed between two pictures of the screen, so only that is sent to the panel.
// A full picture is 300 kB and takes about 65 ms over SPI at 40 MHz; a new value on the
// overview is a few thousand pixels.
#pragma once
#include <stdint.h>
#include <string.h>

namespace framediff {

constexpr int BAND = 8;   // rows compared together
constexpr int BLOCK = 16; // pixels across

// a and b are w x h pictures of 16-bit pixels (w a multiple of BLOCK). For every band of rows
// that differs, out(x, y, w, h) is called with the changed part: changed blocks next to each
// other, or with one unchanged block between them, go in one piece. Returns the pixels given.
template <typename Out>
uint32_t changes(const uint16_t* a, const uint16_t* b, int w, int h, Out out) {
  const int nb = w / BLOCK;
  bool ch[64];
  uint32_t px = 0;
  for (int y0 = 0; y0 < h; y0 += BAND) {
    const int y1 = y0 + BAND < h ? y0 + BAND : h;
    bool any = false;
    for (int k = 0; k < nb; k++) ch[k] = false;
    for (int y = y0; y < y1; y++) {
      const uint16_t *ra = a + (size_t)y * w, *rb = b + (size_t)y * w;
      if (!memcmp(ra, rb, (size_t)w * 2)) continue;
      for (int k = 0; k < nb; k++)
        if (!ch[k] && memcmp(ra + k * BLOCK, rb + k * BLOCK, BLOCK * 2)) ch[k] = any = true;
    }
    if (!any) continue;
    for (int k = 0; k < nb;) {
      if (!ch[k]) {
        k++;
        continue;
      }
      int e = k;
      while (e + 1 < nb && (ch[e + 1] || (e + 2 < nb && ch[e + 2]))) e++;
      out(k * BLOCK, y0, (e - k + 1) * BLOCK, y1 - y0);
      px += (uint32_t)(e - k + 1) * BLOCK * (y1 - y0);
      k = e + 1;
    }
  }
  return px;
}

}  // namespace framediff
