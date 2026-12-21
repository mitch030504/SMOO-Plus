#pragma once
#include <cstdint>
#include <cstring>
namespace nn::account {
struct Uid {
    uint64_t m_Storage[2] = {};
    bool operator==(const Uid&) const = default;
};
}  // namespace nn::account
