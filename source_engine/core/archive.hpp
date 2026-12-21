#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ruina {
using Bytes = std::string_view;
using U = uint32_t;
inline void check(bool ok, const char *msg) {
  if (!ok)
    throw std::runtime_error(msg);
}
inline U word(Bytes b, size_t i = 0) {
  check(i <= b.size() && b.size() - i >= 4, "truncated word");
  U x = 0;
  for (int j = 3; j >= 0; --j)
    x = x * 256 + uint8_t(b[i + j]);
  return x;
}
inline U crc(Bytes s) {
  static const auto table = []() {
    std::array<U, 256> t{};
    for (U i = 0; i < 256; i++) {
      U c = i;
      for (int j = 0; j < 8; j++)
        c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
      t[i] = c;
    }
    return t;
  }();
  U c = ~0u;
  for (unsigned char v : s)
    c = (c >> 8) ^ table[(c ^ v) & 255];
  return ~c;
}
// Views borrow immutable storage owned by the platform.
class Archive {
  Bytes bytes;
  U count = 0, pool = 0;

public:
  Archive(Bytes b, Bytes magic, Bytes identity) : bytes(b) {
    check(b.size() >= 124 && b.size() <= UINT32_MAX && magic.size() <= 8,
          "archive size");
    std::string m(magic);
    m.resize(8);
    check(b.substr(0, 8) == m && word(b, 8) == 0x200001 && !word(b, 12),
          "header");
    count = word(b, 16);
    check(word(b, 20) == 3 && word(b, 24) == b.size() &&
              count <= (b.size() - 124) / 12,
          "directory");
    check(word(b, 28) == crc(b.substr(32)), "bad CRC");
    pool = 124 + 12 * count;
    U size = U(b.size()) - pool;
    U dir[] = {1,     92, 32, 1,    32,   2,    124, 12 * count,
               count, 12, 3,  pool, size, size, 1};
    for (U i = 0; i < 15; i++)
      check(word(b, 32 + i * 4) == dir[i], "section layout");
    check(identity.size() == 32 && b.substr(92, 32) == identity,
          "content mismatch");
    U last = 0;
    uint64_t next = 0;
    for (U j = 0; j < count; j++) {
      U i = 124 + j * 12, id = word(b, i), len = word(b, i + 8);
      check(id > last && word(b, i + 4) == next, "invalid index");
      next += len;
      check(next <= size, "record overflow");
      while (next % 4) {
        check(next < size && b[pool + next] == 0, "bad padding");
        ++next;
      }
      last = id;
    }
    check(next == size, "pool length");
  }
  template <class F> void each(F f) const {
    for (U j = 0; j < count; j++) {
      U i = 124 + j * 12;
      f(word(bytes, i),
        bytes.substr(pool + word(bytes, i + 4), word(bytes, i + 8)));
    }
  }
  Bytes get(U id) const {
    U lo = 0, hi = count;
    while (lo < hi) {
      U mid = lo + (hi - lo) / 2, i = 124 + mid * 12, k = word(bytes, i);
      if (k == id)
        return bytes.substr(pool + word(bytes, i + 4), word(bytes, i + 8));
      if (k < id)
        lo = mid + 1;
      else
        hi = mid;
    }
    throw std::runtime_error("unknown record " + std::to_string(id));
  }
};
struct Command {
  U op, depth;
  Bytes text, args;
  int32_t arg(U n) const {
    check(n < args.size() / 4, "missing parameter");
    return int32_t(word(args, n * 4));
  }
};
inline std::vector<Command> parse(Bytes b) {
  std::vector<Command> out;
  while (!b.empty()) {
    check(b.size() >= 16 && out.size() < 65536, "bad page");
    U op = word(b), depth = word(b, 4), len = word(b, 8), n = word(b, 12);
    b.remove_prefix(16);
    check(depth <= 255 && len <= b.size() && n <= (b.size() - len) / 4,
          "bad command");
    out.push_back({op, depth, b.substr(0, len), b.substr(len, n * 4)});
    b.remove_prefix(len + n * 4);
  }
  return out;
}
} // namespace ruina
