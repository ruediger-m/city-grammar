#pragma once

#include "Export/Glb.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the GLB tools of facades and churches share: reading the rules of an example, the materials
// of the colours, areas of a picture, writing files, and the frame of `main`. The tools beside the
// tests use it, never the library. A failure throws, and RunTool ends the program with it.
namespace FacadeTools {

using CityGrammar::Detail::GlbMaterial;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::RuleFile;

/// The Rule File with the rules `buildings` of the example called `name`. Throws on a mistake.
inline RuleFile ReadExample(const std::string& name, std::string_view buildings) {
    CityGrammar::Result<RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(ExampleWalls::RuleFileText(buildings));
    if (!file) {
        throw std::runtime_error(name + ": " + file.error().mMessage);
    }
    return std::move(file).value();
}

/// A material for each of Colours(), in their order. Glass shines a little.
inline std::vector<GlbMaterial> ColourMaterials() {
    std::vector<GlbMaterial> materials;
    for (const auto& colour : CityGrammar::Detail::Colours()) {
        materials.push_back({.mName = std::string(colour.mName),
                             .mColour = colour.mRgb,
                             .mRoughness = colour.mName == "glass" ? 0.2 : 0.85});
    }
    return materials;
}

/// Adds an area of `colour` with the ring `points` to `plan`.
inline void AddArea(CityGrammar::Plan& plan, CityGrammar::Rgb8 colour,
                    const std::vector<CityGrammar::Point>& points) {
    const auto line = static_cast<std::uint32_t>(plan.mLines.size());
    plan.mLines.push_back({.mFirst = static_cast<std::uint32_t>(plan.mPoints.size()),
                           .mCount = static_cast<std::uint32_t>(points.size())});
    plan.mPoints.insert(plan.mPoints.end(), points.begin(), points.end());
    plan.mShapes.push_back({.mKind = CityGrammar::ShapeKind::Area,
                            .mColour = colour,
                            .mLines = {.mFirst = line, .mCount = 1}});
}

/// Writes `bytes` to the file at `path`. Throws when it can't.
inline void WriteBytes(std::span<const std::uint8_t> bytes, const std::string& path) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!file.flush()) {
        throw std::runtime_error("Can't write " + path);
    }
}

/// Writes `scene` as a GLB file to `path`, and returns how many triangles it has. Throws when it
/// can't.
inline std::size_t WriteGlb(const GlbScene& scene, const std::string& path) {
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes =
        CityGrammar::Detail::EncodeGlb(scene);
    if (!bytes) {
        throw std::runtime_error("Can't write the GLB file: " + bytes.error().mMessage);
    }
    WriteBytes(*bytes, path);
    std::size_t triangles = 0;
    for (const auto& mesh : scene.mMeshes) {
        triangles += mesh.mTriangles.size();
    }
    return triangles;
}

/// Writes `image` as a PNG file to `path`, and says so. Throws when it can't.
inline void WritePng(const CityGrammar::PlanImage& image, const std::string& path) {
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    if (!png) {
        throw std::runtime_error("Can't encode " + path + ": " + png.error().mMessage);
    }
    WriteBytes(*png, path);
    std::cout << "Wrote " << path << "\n";
}

/// The `main` of the tool called `name`, whose first argument is the GLB file to write and which
/// takes `options` after it: calls `run` with the arguments, and returns its exit code. Says on
/// stderr what went wrong, and returns 1, when it throws, and 2 without a file.
template <class Run>
int RunTool(std::string_view name, int argc, char** argv, const Run& run,
            std::string_view options = "[pictures <beginning>] [time]") {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() < 2) {
            std::cerr << "Usage: " << name << " <file.glb> " << options << "\n";
            return 2;
        }
        return run(arguments);
    } catch (const std::exception& error) {
        std::cerr << name << ": " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << name << ": failed\n";
        return 1;
    }
}

} // namespace FacadeTools
