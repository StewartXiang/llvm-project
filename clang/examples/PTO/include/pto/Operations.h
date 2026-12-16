// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "Tile.h"
namespace pto {
template <class V, class T>
[[clang::annotate("pto.load")]] void load(V &, const T *, long);
template <class V>
[[clang::annotate("pto.add")]] void add_into(V &, const V &, const V &);
template <class V>
[[clang::annotate("pto.sub")]] void sub_into(V &, const V &, const V &);
template <class V> [[clang::annotate("pto.neg")]] void neg_into(V &, const V &);
template <class V, class T>
[[clang::annotate("pto.store")]] void store(T *, const V &, long);
} // namespace pto
