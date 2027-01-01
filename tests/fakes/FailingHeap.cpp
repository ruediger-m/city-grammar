#include "fakes/FailingHeap.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace {

// The largest block that isn't counted.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
constexpr std::size_t kUncountedBytes = 16;
#else
constexpr std::size_t kUncountedBytes = 0;
#endif

std::atomic<bool> sCounting{false};
std::atomic<std::size_t> sCount{0};
std::atomic<std::size_t> sFailing{0};

void* Allocate(std::size_t bytes) {
    if (bytes > kUncountedBytes && sCounting.load(std::memory_order_relaxed) &&
        sCount.fetch_add(1, std::memory_order_relaxed) ==
            sFailing.load(std::memory_order_relaxed)) {
        throw std::bad_alloc();
    }
    // A block of 0 bytes still gets an address of its own, as operator new must give.
    if (void* const pointer = std::malloc(bytes == 0 ? 1 : bytes)) {
        return pointer;
    }
    throw std::bad_alloc();
}

} // namespace

namespace CityGrammar::Testing {

void FailAllocation(std::size_t number) noexcept {
    sCount.store(0);
    sFailing.store(number);
    sCounting.store(true);
}

std::size_t StopFailing() noexcept {
    sCounting.store(false);
    return sCount.load();
}

} // namespace CityGrammar::Testing

void* operator new(std::size_t bytes) {
    return Allocate(bytes);
}
void* operator new[](std::size_t bytes) {
    return Allocate(bytes);
}
void* operator new(std::size_t bytes, const std::nothrow_t& /*unused*/) noexcept {
    return std::malloc(bytes == 0 ? 1 : bytes);
}
void* operator new[](std::size_t bytes, const std::nothrow_t& /*unused*/) noexcept {
    return std::malloc(bytes == 0 ? 1 : bytes);
}
void operator delete(void* pointer) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::size_t /*bytes*/) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, std::size_t /*bytes*/) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, const std::nothrow_t& /*unused*/) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t& /*unused*/) noexcept {
    std::free(pointer);
}
