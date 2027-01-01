#pragma once

#include <utility>
#include <variant>

namespace CityGrammar::Detail {

/// A std::variant that can be copied when memory runs out. Use it where a text is one of several
/// plain values.
///
/// libstdc++ takes a variant of std::string and plain values for one that always holds a value.
/// When the copy constructor of such a variant can't get memory for the text, the variant that was
/// never filled is destroyed as if it held one, which ends the program or worse (GCC 14 to 16).
/// Assigning a copy has no such gap, so copies are made that way here.
template <class... Types>
class CopySafeVariant : public std::variant<Types...> {
public:
    using std::variant<Types...>::variant;

    CopySafeVariant() = default;
    /// Throws std::bad_alloc when there isn't enough memory, as a std::variant should.
    CopySafeVariant(const CopySafeVariant& other) : std::variant<Types...>(Copied(other)) {}
    CopySafeVariant(CopySafeVariant&&) noexcept = default;
    CopySafeVariant& operator=(const CopySafeVariant&) = default;
    CopySafeVariant& operator=(CopySafeVariant&&) noexcept = default;
    ~CopySafeVariant() = default;

private:
    [[nodiscard]] static std::variant<Types...> Copied(const std::variant<Types...>& other) {
        std::variant<Types...> copy;
        copy = other;
        return copy;
    }
};

} // namespace CityGrammar::Detail
