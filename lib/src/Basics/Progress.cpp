#include <CityGrammar/Progress.hpp>

#include <string_view>

namespace CityGrammar {

std::string_view ToString(Step step) noexcept {
    switch (step) {
    case Step::Growth:
        return "Growth";
    case Step::Streets:
        return "Streets";
    case Step::Blocks:
        return "Blocks";
    case Step::Lots:
        return "Lots";
    case Step::Placement:
        return "Placement";
    case Step::Buildings:
        return "Buildings";
    case Step::Ground:
        return "Ground";
    case Step::Encoding:
        return "Encoding";
    case Step::Plan:
        return "Plan";
    case Step::Surroundings:
        return "Surroundings";
    }
    return "Unknown";
}

} // namespace CityGrammar
