#pragma once

#include "win32_abi.h"
#include <array>
#include <cstddef>

namespace ov {
namespace compat {

using Fn = void (OV_STDCALL *)();

template <typename Signature> struct StdcallFunction;
template <typename Result, typename... Args> struct StdcallFunction<Result (*)(Args...)> {
  using type = Result (OV_STDCALL *)(Args...);
};
#if defined(_WIN32) && !defined(_WIN64)
template <typename Result, typename... Args>
struct StdcallFunction<Result (__stdcall *)(Args...)> {
  using type = Result (__stdcall *)(Args...);
};
#endif
template <typename Signature> using StdcallFunctionT = typename StdcallFunction<Signature>::type;
template <size_t N> using Vtbl = std::array<Fn, N>;
using DrawVtbl = Vtbl<64>;

inline HRESULT OV_STDCALL stub0(void *) { return E_NOTIMPL; }
#define OV_DEFINE_STUB(N, ...)                                                                      \
  inline HRESULT OV_STDCALL stub##N(void *, __VA_ARGS__) { return E_NOTIMPL; }
OV_DEFINE_STUB(1, void *)
OV_DEFINE_STUB(2, void *, void *)
OV_DEFINE_STUB(3, void *, void *, void *)
OV_DEFINE_STUB(4, void *, void *, void *, void *)
OV_DEFINE_STUB(5, void *, void *, void *, void *, void *)
OV_DEFINE_STUB(6, void *, void *, void *, void *, void *, void *)
OV_DEFINE_STUB(7, void *, void *, void *, void *, void *, void *, void *)
OV_DEFINE_STUB(8, void *, void *, void *, void *, void *, void *, void *, void *)
OV_DEFINE_STUB(9, void *, void *, void *, void *, void *, void *, void *, void *, void *)
OV_DEFINE_STUB(10, void *, void *, void *, void *, void *, void *, void *, void *, void *, void *)
#undef OV_DEFINE_STUB

inline Fn stubFor(int argc) {
  switch (argc) {
  case 0: return reinterpret_cast<Fn>(&stub0);
  case 1: return reinterpret_cast<Fn>(&stub1);
  case 2: return reinterpret_cast<Fn>(&stub2);
  case 3: return reinterpret_cast<Fn>(&stub3);
  case 4: return reinterpret_cast<Fn>(&stub4);
  case 5: return reinterpret_cast<Fn>(&stub5);
  case 6: return reinterpret_cast<Fn>(&stub6);
  case 7: return reinterpret_cast<Fn>(&stub7);
  case 8: return reinterpret_cast<Fn>(&stub8);
  case 9: return reinterpret_cast<Fn>(&stub9);
  default: return reinterpret_cast<Fn>(&stub10);
  }
}

template <size_t Index, typename FnPtr, size_t N> void set(Vtbl<N> &table, FnPtr fn) {
  table[Index] = reinterpret_cast<Fn>(fn);
}

template <size_t N> void fillStubs(Vtbl<N> &table, const int *arity, size_t count) {
  for (size_t i = 0; i < count; ++i)
    table[i] = stubFor(arity[i]);
}

} // namespace compat
} // namespace ov
