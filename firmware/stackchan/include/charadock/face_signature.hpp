// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>
#include <string_view>

namespace charadock {
struct FaceSignature {
  uint32_t tint;
  uint8_t eyeWidth;
  uint8_t cheekWidth;
  uint8_t cheekHeight;
};

inline FaceSignature faceSignature(std::string_view id) {
  constexpr FaceSignature original{0, 17, 11, 4};
  constexpr FaceSignature sepia{0xe5ad74, 16, 12, 3};
  constexpr FaceSignature towa{0x8ad2d5, 18, 9, 5};
  constexpr FaceSignature sage{0xa2c9ac, 16, 10, 3};
  constexpr FaceSignature nike{0xdba0b8, 17, 10, 5};
  if (id.empty() || id == "amber-avatar") return original;
  if (id == "bronze-avatar") return sepia;
  if (id == "towa-avatar") return towa;
  if (id == "sage-avatar") return sage;
  if (id == "nike-avatar") return nike;
  uint32_t hash = 2166136261u;
  for (unsigned char c : id) hash = (hash ^ c) * 16777619u;
  constexpr FaceSignature variants[]{sepia, towa, sage, nike};
  return variants[hash % 4];
}
} // namespace charadock
