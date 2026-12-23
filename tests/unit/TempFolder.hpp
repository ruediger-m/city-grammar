#pragma once

// A scratch folder for tests that write files.

#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <system_error>

namespace CityGrammar::Testing {

/// An empty folder of the running test's own, named after its suite and test, and removed with
/// everything in it afterwards.
class TempFolder {
public:
    TempFolder()
        : mPath(std::filesystem::path(::testing::TempDir()) /
                std::format(
                    "CityGrammar_{}_{}",
                    ::testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(),
                    ::testing::UnitTest::GetInstance()->current_test_info()->name())) {
        std::filesystem::remove_all(mPath);
        std::filesystem::create_directories(mPath);
    }
    ~TempFolder() {
        std::error_code error;
        std::filesystem::remove_all(mPath, error);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;

    /// The folder.
    [[nodiscard]] const std::filesystem::path& Path() const { return mPath; }

private:
    std::filesystem::path mPath;
};

} // namespace CityGrammar::Testing
