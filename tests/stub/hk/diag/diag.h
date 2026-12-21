#pragma once
#include <cstdlib>
using size = std::size_t;  // (hk/types.h)
namespace hk::diag {
template <typename... T>
void logLine(const char*, T...) {}
}  // namespace hk::diag
#define HK_ABORT(...) std::abort()
