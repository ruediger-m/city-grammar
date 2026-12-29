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

/// A point or a direction in space, in metres: x to the east, y up and z to the south.
using Space = std::array<double, 3>;

/// A camera that looks at a scene: from `mEye` along `mForward`, with `mRight` and `mUp`, all
/// three of unit length and at right angles to each other. With `mPerspective`, what lies twice as
/// far looks half as large, as to an eye, and a picture of it is in units of the distance ahead;
/// without it, every point is seen along mForward, and a picture is in metres.
struct Camera {
    Space mEye{};
    Space mForward{0.0, 0.0, -1.0};
    Space mRight{1.0, 0.0, 0.0};
    Space mUp{0.0, 1.0, 0.0};
    bool mPerspective = false;
};

/// How near the eye of a camera with perspective a point may come and still be seen, in metres.
inline constexpr double kNearestSeenM = 0.5;

inline double DotOf(const Space& a, const Space& b) {
    return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}

inline Space Minus(const Space& a, const Space& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

/// The unit vector of `vector`.
inline Space Unit(const Space& vector) {
    const double length = std::sqrt(DotOf(vector, vector));
    return {vector[0] / length, vector[1] / length, vector[2] / length};
}

/// A camera at `eye` that looks at `target`, level from side to side, with or without perspective.
inline Camera LookingAt(const Space& eye, const Space& target, bool perspective) {
    const Space forward = Unit(Minus(target, eye));
    const Space right = Unit({-forward[2], 0.0, forward[0]});
    const Space up{(right[1] * forward[2]) - (right[2] * forward[1]),
                   (right[2] * forward[0]) - (right[0] * forward[2]),
                   (right[0] * forward[1]) - (right[1] * forward[0])};
    return {
        .mEye = eye, .mForward = forward, .mRight = right, .mUp = up, .mPerspective = perspective};
}

/// Adds the triangle with the corners `corners`, in metres, the normal `normal` and the colour
/// `colour`, to `seen` as `camera` sees it, when it faces the camera: right and up in the picture,
/// and how near. With perspective, what lies nearer than kNearestSeenM ahead of the eye is cut off.
inline void SeeFrom(const Camera& camera, const std::array<Space, 3>& corners,
                    const std::array<float, 3>& normal, CityGrammar::Rgb8 colour,
                    std::vector<Seen>& seen) {
    const Space normalOf{static_cast<double>(normal[0]), static_cast<double>(normal[1]),
                         static_cast<double>(normal[2])};
    const double facing = camera.mPerspective ? -DotOf(normalOf, Minus(corners[0], camera.mEye))
                                              : -DotOf(normalOf, camera.mForward);
    if (!(facing > 1e-9)) {
        return;
    }
    const CityGrammar::Rgb8 shaded = Shaded(colour, normal);
    if (!camera.mPerspective) {
        Seen one{.mCorners = {}, .mNear = {}, .mColour = shaded};
        for (std::size_t k = 0; k < 3; ++k) {
            const Space relative = Minus(corners.at(k), camera.mEye);
            one.mCorners.at(k) = {.mEast = DotOf(relative, camera.mRight),
                                  .mNorth = DotOf(relative, camera.mUp)};
            one.mNear.at(k) = -DotOf(relative, camera.mForward);
        }
        seen.push_back(one);
        return;
    }
    // The corners in front of the near plane, cut where an edge crosses it.
    std::vector<Space> polygon;
    for (std::size_t k = 0; k < 3; ++k) {
        const Space& from = corners.at(k);
        const Space& to = corners.at((k + 1) % 3);
        const double fromAhead = DotOf(Minus(from, camera.mEye), camera.mForward) - kNearestSeenM;
        const double toAhead = DotOf(Minus(to, camera.mEye), camera.mForward) - kNearestSeenM;
        if (fromAhead >= 0.0) {
            polygon.push_back(from);
        }
        if ((fromAhead >= 0.0) != (toAhead >= 0.0)) {
            const double share = fromAhead / (fromAhead - toAhead);
            polygon.push_back({from[0] + (share * (to[0] - from[0])),
                               from[1] + (share * (to[1] - from[1])),
                               from[2] + (share * (to[2] - from[2]))});
        }
    }
    const auto project = [&](const Space& point, CityGrammar::Point& at, double& near) {
        const Space relative = Minus(point, camera.mEye);
        const double ahead = DotOf(relative, camera.mForward);
        at = {.mEast = DotOf(relative, camera.mRight) / ahead,
              .mNorth = DotOf(relative, camera.mUp) / ahead};
        // 1 / distance changes evenly across the picture, so it can be interpolated there.
        near = 1.0 / ahead;
    };
    for (std::size_t k = 1; k + 1 < polygon.size(); ++k) {
        Seen one{.mCorners = {}, .mNear = {}, .mColour = shaded};
        project(polygon[0], one.mCorners[0], one.mNear[0]);
        project(polygon[k], one.mCorners[1], one.mNear[1]);
        project(polygon[k + 1], one.mCorners[2], one.mNear[2]);
        seen.push_back(one);
    }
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
