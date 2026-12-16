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
template <class V>
[[clang::annotate("pto.mul")]] void mul_into(V &, const V &, const V &);
template <class V>
[[clang::annotate("pto.div")]] void div_into(V &, const V &, const V &);
template <class V> [[clang::annotate("pto.exp")]] void exp_into(V &, const V &);
template <int R, class V>
[[clang::annotate("pto.row_max")]] void row_max(RowValues<R> &, const V &);
template <int R, class V>
[[clang::annotate("pto.row_sum")]] void row_sum(RowValues<R> &, const V &);
template <int R, class V>
[[clang::annotate("pto.row_sub")]] void row_sub(V &, const V &,
                                                const RowValues<R> &);
template <int R, class V>
[[clang::annotate("pto.row_div")]] void row_div(V &, const V &,
                                                const RowValues<R> &);
} // namespace pto
