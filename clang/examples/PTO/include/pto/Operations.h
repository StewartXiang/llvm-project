// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "Tile.h"
namespace pto {
template <class V>
[[clang::annotate("pto.load")]] void load(V &, const float *, long);
template <class V>
[[clang::annotate("pto.add")]] void add_into(V &, const V &, const V &);
template <class V>
[[clang::annotate("pto.store")]] void store(float *, const V &, long);
} // namespace pto
