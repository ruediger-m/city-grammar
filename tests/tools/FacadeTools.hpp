#pragma once

#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Rules/Colours.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What the GLB tools of facades and churches share: reading the rules of an example, the materials
// of the colours, areas of a picture, pictures of meshes from the front and the side, writing
// files, and the frame of `main`. The tools beside the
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

/// A view of a mesh: from the south, looking north, from the east, looking west, or from the
/// north, looking south.
enum class View : std::uint8_t { Front, Side, Back };

/// A triangle as a view sees it: its corners right and up, in metres, how near each is, and its
/// colour.
struct Seen {
    std::array<CityGrammar::Point, 3> mCorners{};
    std::array<double, 3> mNear{};
    CityGrammar::Rgb8 mColour{};
};

/// `colour`, lighter where the face with `normal` looks up or to the light.
inline CityGrammar::Rgb8 Shaded(CityGrammar::Rgb8 colour, const std::array<float, 3>& normal) {
    const double light = (0.35 * static_cast<double>(normal[0])) +
                         (0.8 * static_cast<double>(normal[1])) +
                         (0.5 * static_cast<double>(normal[2]));
    const double factor = 0.78 + (0.22 * std::clamp(light, -1.0, 1.0));
    const auto shade = [&](std::uint8_t channel) {
        return static_cast<std::uint8_t>(
            std::clamp(std::lround(static_cast<double>(channel) * factor), 0L, 255L));
    };
    return {
        .mRed = shade(colour.mRed), .mGreen = shade(colour.mGreen), .mBlue = shade(colour.mBlue)};
}

/// Adds the triangle with the corners `positions`, in metres x east, y up and z south, the normal
/// `normal` and the colour `colour`, to `seen` as `view` sees it, moved `offsetM` to the right and
/// `southM` to the south, when it faces the view. From the front, east is to the right; from the
/// side, north; from the back, west. Returns its highest corner, in metres up, or nothing when it
/// doesn't face the view.
inline std::optional<double> See(View view, double offsetM,
                                 const std::array<std::array<float, 3>, 3>& positions,
                                 const std::array<float, 3>& normal, CityGrammar::Rgb8 colour,
                                 std::vector<Seen>& seen, double southM = 0.0) {
    const double facing = view == View::Front  ? static_cast<double>(normal[2])
                          : view == View::Back ? -static_cast<double>(normal[2])
                                               : static_cast<double>(normal[0]);
    if (!(facing > 1e-6)) {
        return std::nullopt;
    }
    Seen one{.mCorners = {}, .mNear = {}, .mColour = Shaded(colour, normal)};
    double highestM = -1e30;
    for (std::size_t k = 0; k < 3; ++k) {
        const double x = static_cast<double>(positions.at(k)[0]);
        const double up = static_cast<double>(positions.at(k)[1]);
        const double z = static_cast<double>(positions.at(k)[2]) + southM;
        switch (view) {
        case View::Front:
            one.mCorners.at(k) = {.mEast = offsetM + x, .mNorth = up};
            one.mNear.at(k) = z;
            break;
        case View::Side:
            one.mCorners.at(k) = {.mEast = offsetM - z, .mNorth = up};
            one.mNear.at(k) = x;
            break;
        case View::Back:
            one.mCorners.at(k) = {.mEast = offsetM - x, .mNorth = up};
            one.mNear.at(k) = -z;
            break;
        }
        highestM = std::max(highestM, up);
    }
    seen.push_back(one);
    return highestM;
}

/// Adds every triangle of `mesh` that faces `view` to `seen`, as See does, moved `offsetM` to the
/// right and `southM` to the south. Returns its highest corner, in metres up, or `highestM` when
/// that is higher.
inline double SeeMesh(View view, double offsetM, const CityGrammar::Detail::FacadeMesh& mesh,
                      std::vector<Seen>& seen, double highestM, double southM = 0.0) {
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            const auto& triangle = mesh.mTriangles[t];
            const std::optional<double> highM =
                See(view, offsetM,
                    {mesh.mPoints[triangle[0]].mPosition, mesh.mPoints[triangle[1]].mPosition,
                     mesh.mPoints[triangle[2]].mPosition},
                    mesh.mPoints[triangle[0]].mNormal,
                    CityGrammar::Detail::Colours()[part.mColour].mRgb, seen, southM);
            highestM = std::max(highestM, highM.value_or(highestM));
        }
    }
    return highestM;
}

/// `mesh` as a mesh of a GLB file called `name`, with a piece for each of its parts, whose
/// material is its colour's, as ColourMaterials() has them.
inline CityGrammar::Detail::GlbMesh GlbMeshOf(const std::string& name,
                                              const CityGrammar::Detail::FacadeMesh& mesh) {
    CityGrammar::Detail::GlbMesh glb{.mName = name};
    glb.mPoints = mesh.mPoints;
    glb.mTriangles = mesh.mTriangles;
    for (const CityGrammar::Detail::FacadePart& part : mesh.mParts) {
        glb.mPieces.push_back({.mFirstPoint = part.mFirstPoint,
                               .mPointCount = part.mPointCount,
                               .mFirstTriangle = part.mFirstTriangle,
                               .mTriangleCount = part.mTriangleCount,
                               .mMaterial = part.mColour});
    }
    return glb;
}

/// A picture of `seen` over the area that begins `westM` to the right and `southM` up and is
/// `widthM` wide and `heightM` high, all in metres, with `longestPx` pixels along its longer side:
/// each pixel takes the colour of the nearest triangle, from 2 x 2 samples, or that of the paper.
/// Sorting whole triangles from back to front can't do, because a small face, such as a solar
/// panel or the window in the side of a bay, lies over a face far larger than it.
inline CityGrammar::PlanImage DrawSeen(const std::vector<Seen>& seen, double westM, double southM,
                                       double widthM, double heightM, std::int32_t longestPx) {
    const double pixelM = std::max(widthM, heightM) / static_cast<double>(longestPx);
    const auto width = static_cast<std::int32_t>(std::ceil(widthM / pixelM));
    const auto height = static_cast<std::int32_t>(std::ceil(heightM / pixelM));
    const std::int32_t samplesWide = 2 * width;
    const std::int32_t samplesHigh = 2 * height;
    const double sampleM = pixelM / 2.0;
    const CityGrammar::Rgb8 paper{.mRed = 0xEE, .mGreen = 0xEE, .mBlue = 0xEA};
    const auto count =
        static_cast<std::size_t>(samplesWide) * static_cast<std::size_t>(samplesHigh);
    std::vector<CityGrammar::Rgb8> colours(count, paper);
    std::vector<double> nearest(count, -1e30);
    for (const Seen& one : seen) {
        // Corners in samples, x to the right and y down.
        std::array<double, 3> xs{};
        std::array<double, 3> ys{};
        for (std::size_t k = 0; k < 3; ++k) {
            xs.at(k) = (one.mCorners.at(k).mEast - westM) / sampleM;
            ys.at(k) = (southM + heightM - one.mCorners.at(k).mNorth) / sampleM;
        }
        const double area =
            ((xs[1] - xs[0]) * (ys[2] - ys[0])) - ((xs[2] - xs[0]) * (ys[1] - ys[0]));
        if (area == 0.0) {
            continue;
        }
        const auto low = [](double a, double b, double c, std::int32_t most) {
            return std::clamp(static_cast<std::int32_t>(std::floor(std::min({a, b, c}))), 0, most);
        };
        const auto high = [](double a, double b, double c, std::int32_t most) {
            return std::clamp(static_cast<std::int32_t>(std::ceil(std::max({a, b, c}))), 0, most);
        };
        for (std::int32_t row = low(ys[0], ys[1], ys[2], samplesHigh);
             row < high(ys[0], ys[1], ys[2], samplesHigh); ++row) {
            for (std::int32_t column = low(xs[0], xs[1], xs[2], samplesWide);
                 column < high(xs[0], xs[1], xs[2], samplesWide); ++column) {
                const double px = static_cast<double>(column) + 0.5;
                const double py = static_cast<double>(row) + 0.5;
                const double w0 =
                    (((xs[1] - px) * (ys[2] - py)) - ((xs[2] - px) * (ys[1] - py))) / area;
                const double w1 =
                    (((xs[2] - px) * (ys[0] - py)) - ((xs[0] - px) * (ys[2] - py))) / area;
                const double w2 = 1.0 - w0 - w1;
                if (w0 < 0.0 || w1 < 0.0 || w2 < 0.0) {
                    continue;
                }
                const double near = (w0 * one.mNear[0]) + (w1 * one.mNear[1]) + (w2 * one.mNear[2]);
                const std::size_t at =
                    (static_cast<std::size_t>(row) * static_cast<std::size_t>(samplesWide)) +
                    static_cast<std::size_t>(column);
                if (near > nearest[at]) {
                    nearest[at] = near;
                    colours[at] = one.mColour;
                }
            }
        }
    }
    CityGrammar::PlanImage image{.mWidth = width, .mHeight = height, .mPixels = {}};
    for (std::int32_t row = 0; row < height; ++row) {
        for (std::int32_t column = 0; column < width; ++column) {
            std::array<int, 3> sum{};
            for (std::int32_t dy = 0; dy < 2; ++dy) {
                for (std::int32_t dx = 0; dx < 2; ++dx) {
                    const CityGrammar::Rgb8& colour =
                        colours[(static_cast<std::size_t>((2 * row) + dy) *
                                 static_cast<std::size_t>(samplesWide)) +
                                static_cast<std::size_t>((2 * column) + dx)];
                    sum[0] += colour.mRed;
                    sum[1] += colour.mGreen;
                    sum[2] += colour.mBlue;
                }
            }
            image.mPixels.push_back({.mRed = static_cast<std::uint8_t>(sum[0] / 4),
                                     .mGreen = static_cast<std::uint8_t>(sum[1] / 4),
                                     .mBlue = static_cast<std::uint8_t>(sum[2] / 4),
                                     .mAlpha = 255});
        }
    }
    return image;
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
