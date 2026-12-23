#pragma once

namespace ruina::platform3ds::tiles {
struct Point { int x, y; };

// Quadrants in row-major order. Corners in the shape mask run clockwise.
constexpr Point quadrant(int id, int q) {
  const int block = (id - 4000) / 50, shape = (id - 4000) % 50;
  const int bx = (block < 4 ? 0 : 6) + block % 2 * 3;
  const int by = block < 4 ? 8 + block / 2 * 4 : (block - 4) / 2 * 4;
  const int dx = q % 2, dy = q / 2;
  constexpr int clockwise[] = {0, 1, 3, 2};
  int cell = 7;
  if (shape < 16) {
    if (shape & (1 << clockwise[q]))
      cell = 2;
  } else if (shape < 32) {
    constexpr int edge[] = {6, 4, 8, 10};
    const int side = (shape - 16) / 4;
    const int corner = (clockwise[q] + 3 - side) % 4;
    cell = corner < 2 && (shape & (1 << corner)) ? 2 : edge[side];
  } else if (shape == 32 || shape == 33) {
    cell = shape == 32 ? 6 + 2 * dx : 4 + 6 * dy;
  } else if (shape < 42) {
    constexpr int outer[] = {3, 5, 11, 9};
    const int side = (shape - 34) / 2;
    cell = (shape & 1) && clockwise[q] == (side + 2) % 4 ? 2 : outer[side];
  } else if (shape < 47) {
    const int col = shape == 43 ? 0 : shape == 45 ? 2 : 2 * dx;
    const int row = shape == 42 ? 1 : shape == 44 ? 3 : 1 + 2 * dy;
    cell = row * 3 + col;
  } else if (shape == 49) {
    cell = 0;
  }
  return {(bx + cell % 3) * 16 + dx * 8, (by + cell / 3) * 16 + dy * 8};
}
} // namespace ruina::platform3ds::tiles
