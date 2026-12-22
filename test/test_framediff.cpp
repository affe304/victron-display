// g++ -std=c++17 -I../firmware/src test_framediff.cpp -o /tmp/td && /tmp/td
// What frame_diff.h sends: after sending, the panel equals the picture; nothing when nothing changed
#include <cstdio>
#include <vector>
#include <cstdlib>
#include "frame_diff.h"
int main() {
  const int W = 480, H = 320;
  std::vector<uint16_t> a(W * H, 7), b(W * H, 7);
  int bad = 0, calls = 0;
  auto apply = [&](void) {  // after sending, b must equal a
    framediff::changes(a.data(), b.data(), W, H, [&](int x, int y, int w, int h) {
      calls++;
      for (int r = y; r < y + h; r++) for (int c = x; c < x + w; c++) b[r * W + c] = a[r * W + c];
    });
    if (a != b) { printf("FAIL: not equal after sending\n"); bad++; }
  };
  uint32_t px = framediff::changes(a.data(), b.data(), W, H, [&](int, int, int, int) { calls++; });
  if (px || calls) { printf("FAIL: equal pictures sent something\n"); bad++; }
  a[0] = 1; a[W * H - 1] = 2; a[100 * W + 250] = 3;
  calls = 0; apply();
  if (calls != 3) { printf("FAIL: %d pieces, wanted 3\n", calls); bad++; }
  // two blocks with one between: one piece; with two between: two pieces
  a[200 * W + 16 * 3] = 9; a[200 * W + 16 * 5] = 9; a[200 * W + 16 * 8 + 5] = 9;
  calls = 0; apply();
  if (calls != 2) { printf("FAIL: %d pieces, wanted 2\n", calls); bad++; }
  srand(1);
  for (int k = 0; k < 200; k++) { for (int i = 0; i < 50; i++) a[rand() % (W * H)] = rand(); apply(); }
  px = framediff::changes(a.data(), b.data(), W, H, [&](int, int, int, int) {});
  if (px) { printf("FAIL: left over\n"); bad++; }
  printf(bad ? "framediff: %d failed\n" : "framediff: OK\n", bad);
  return bad;
}
