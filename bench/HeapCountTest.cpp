#include "HeapCount.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <new>

// The tests call operator new and operator delete themselves, so that the compiler can't leave out
// a block, and nothing else of the test allocates between StartHeapCount and StopHeapCount.

namespace CityGrammar::Bench {
namespace {

TEST(HeapCount, GivesTheMostBytesHeldAtOnce) {
    StartHeapCount();
    void* const first = ::operator new(1000);
    ::operator delete(first);
    void* const second = ::operator new(600);
    void* const third = ::operator new(300);
    ::operator delete(second);
    ::operator delete(third);
    EXPECT_EQ(StopHeapCount(), 1000);
}

TEST(HeapCount, GivesNothingWhenNothingWasAdded) {
    StartHeapCount();
    EXPECT_EQ(StopHeapCount(), 0);
}

// Before, a block from before the count counted down when it was taken back, so that the bytes held
// went below zero and the most of them came out too small.
TEST(HeapCount, IgnoresABlockFromBeforeTheCountThatIsTakenBack) {
    void* const before = ::operator new(4096);
    StartHeapCount();
    ::operator delete(before);
    void* const during = ::operator new(1000);
    ::operator delete(during);
    EXPECT_EQ(StopHeapCount(), 1000);
}

TEST(HeapCount, IgnoresABlockFromAnEarlierCountThatIsTakenBack) {
    StartHeapCount();
    void* const earlier = ::operator new(2048);
    EXPECT_EQ(StopHeapCount(), 2048);

    StartHeapCount();
    ::operator delete(earlier);
    void* const during = ::operator new(1000);
    ::operator delete(during);
    EXPECT_EQ(StopHeapCount(), 1000);
}

TEST(HeapCount, CountsEveryFormWithoutAnAlignment) {
    StartHeapCount();
    void* const array = ::operator new[](100);
    void* const orNull = ::operator new(200, std::nothrow);
    void* const arrayOrNull = ::operator new[](300, std::nothrow);
    ::operator delete[](array, std::size_t{100});
    ::operator delete(orNull, std::nothrow);
    ::operator delete[](arrayOrNull, std::nothrow);
    // Had one of the three not counted down, this would add to it.
    void* const last = ::operator new(550);
    ::operator delete(last, std::size_t{550});
    EXPECT_EQ(StopHeapCount(), 600);
}

// HeapCount.cpp doesn't replace these forms, so they must go together without its header.
TEST(HeapCount, LeavesTheFormsWithAnAlignmentAlone) {
    constexpr std::size_t kAlignment = 64;
    StartHeapCount();
    void* const block = ::operator new(100, std::align_val_t{kAlignment});
    void* const array = ::operator new[](100, std::align_val_t{kAlignment});
    EXPECT_EQ(StopHeapCount(), 0);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(block) % kAlignment, 0U);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(array) % kAlignment, 0U);
    ::operator delete(block, std::align_val_t{kAlignment});
    ::operator delete[](array, std::size_t{100}, std::align_val_t{kAlignment});
}

TEST(HeapCount, KeepsTheAlignmentThatOperatorNewPromises) {
    for (const std::size_t bytes : {1U, 8U, 24U, 100U}) {
        void* const block = ::operator new(bytes);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(block) % __STDCPP_DEFAULT_NEW_ALIGNMENT__, 0U)
            << bytes << " bytes";
        ::operator delete(block);
    }
}

} // namespace
} // namespace CityGrammar::Bench
