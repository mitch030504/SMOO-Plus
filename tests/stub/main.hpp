#pragma once
#include <cstdlib>
#include <new>
struct TestHeap {
    void* alloc(std::size_t size) { return std::malloc(size); }
    void free(void* ptr) { std::free(ptr); }
};
inline TestHeap* gHeap = new TestHeap;
inline void* operator new(std::size_t size, TestHeap*) { return ::operator new(size); }
