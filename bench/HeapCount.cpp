#include "HeapCount.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

// The global operator new and operator delete of the program, which count the bytes they hand out
// while a count runs. Each block carries its size and its count in a header in front of it, so that
// operator delete knows how many bytes to take back, also when the caller doesn't say.
//
// The forms with an alignment aren't replaced: the library asks for no type aligned beyond
// what operator new gives anyway, and they come and go in pairs of their own, so nothing breaks
// when one is used. Its bytes don't count then.

namespace {

// What stands in front of each block: its size, and the number of the count that it counted up in,
// or 0 when none ran. Only a block of the count that runs counts down when it is taken back, so
// that one from before it doesn't take the bytes held below zero.
struct Header {
    std::size_t mBytes = 0;
    std::uint64_t mCount = 0;
};

// The room for the header, as large as the alignment that operator new promises, so the block that
// the caller gets keeps it, as malloc gives it: 16 bytes on x64. That is more than
// alignof(std::max_align_t) with MSVC, which is 8.
constexpr std::size_t kHeaderBytes = __STDCPP_DEFAULT_NEW_ALIGNMENT__;
static_assert(kHeaderBytes >= sizeof(Header));

std::atomic<bool> sCounting{false};
// The number of the count that runs or ran last, from 1.
std::atomic<std::uint64_t> sCountNumber{0};
std::atomic<std::int64_t> sHeldBytes{0};
std::atomic<std::int64_t> sMostHeldBytes{0};

// Counts `bytes` up, and returns the number of the count that runs, or 0 when none does.
std::uint64_t CountUp(std::size_t bytes) noexcept {
    if (!sCounting.load(std::memory_order_relaxed)) {
        return 0;
    }
    const std::int64_t held =
        sHeldBytes.fetch_add(static_cast<std::int64_t>(bytes), std::memory_order_relaxed) +
        static_cast<std::int64_t>(bytes);
    std::int64_t most = sMostHeldBytes.load(std::memory_order_relaxed);
    while (held > most &&
           !sMostHeldBytes.compare_exchange_weak(most, held, std::memory_order_relaxed)) {
    }
    return sCountNumber.load(std::memory_order_relaxed);
}

// Counts down a block that counted up in the count that runs. One from before it would lower the
// bytes of this count below what was held when it started.
void CountDown(const Header& header) noexcept {
    if (header.mCount != 0 && sCounting.load(std::memory_order_relaxed) &&
        header.mCount == sCountNumber.load(std::memory_order_relaxed)) {
        sHeldBytes.fetch_sub(static_cast<std::int64_t>(header.mBytes), std::memory_order_relaxed);
    }
}

// A block of `bytes` with its header in front, or null when there is no memory for it.
void* Allocate(std::size_t bytes) noexcept {
    if (bytes > SIZE_MAX - kHeaderBytes) {
        return nullptr;
    }
    // A block of 0 bytes still gets an address of its own, as operator new must give.
    auto* const block = static_cast<std::byte*>(std::malloc(kHeaderBytes + bytes));
    if (block == nullptr) {
        return nullptr;
    }
    ::new (block) Header{.mBytes = bytes, .mCount = CountUp(bytes)};
    return block + kHeaderBytes;
}

void Free(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    std::byte* const block = static_cast<std::byte*>(pointer) - kHeaderBytes;
    CountDown(*std::launder(reinterpret_cast<const Header*>(block)));
    std::free(block);
}

// What operator new does when there is no memory: the new-handler may free some, and without one
// it throws, as the standard asks of it.
void* AllocateOrThrow(std::size_t bytes) {
    for (;;) {
        if (void* const pointer = Allocate(bytes)) {
            return pointer;
        }
        const std::new_handler handler = std::get_new_handler();
        if (handler == nullptr) {
            throw std::bad_alloc();
        }
        handler();
    }
}

void* AllocateOrNull(std::size_t bytes) noexcept {
    try {
        return AllocateOrThrow(bytes);
    } catch (...) {
        return nullptr;
    }
}

} // namespace

namespace CityGrammar::Bench {

void StartHeapCount() noexcept {
    sHeldBytes.store(0, std::memory_order_relaxed);
    sMostHeldBytes.store(0, std::memory_order_relaxed);
    sCountNumber.fetch_add(1, std::memory_order_relaxed);
    sCounting.store(true, std::memory_order_seq_cst);
}

std::int64_t StopHeapCount() noexcept {
    sCounting.store(false, std::memory_order_seq_cst);
    return sMostHeldBytes.load(std::memory_order_relaxed);
}

} // namespace CityGrammar::Bench

void* operator new(std::size_t bytes) {
    return AllocateOrThrow(bytes);
}
void* operator new[](std::size_t bytes) {
    return AllocateOrThrow(bytes);
}
void* operator new(std::size_t bytes, const std::nothrow_t& /*unused*/) noexcept {
    return AllocateOrNull(bytes);
}
void* operator new[](std::size_t bytes, const std::nothrow_t& /*unused*/) noexcept {
    return AllocateOrNull(bytes);
}
void operator delete(void* pointer) noexcept {
    Free(pointer);
}
void operator delete[](void* pointer) noexcept {
    Free(pointer);
}
void operator delete(void* pointer, std::size_t /*bytes*/) noexcept {
    Free(pointer);
}
void operator delete[](void* pointer, std::size_t /*bytes*/) noexcept {
    Free(pointer);
}
void operator delete(void* pointer, const std::nothrow_t& /*unused*/) noexcept {
    Free(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t& /*unused*/) noexcept {
    Free(pointer);
}
