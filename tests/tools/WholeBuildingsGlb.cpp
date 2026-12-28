// Writes the buildings of tests/unit/Facades/WholeBuildings.hpp into one GLB file, whole, in their
// colours: walls, roof, what stands on the walls, and what stands on the gables and the roof. The
// level `full` stands in a row, and `simpler` in a row 30 m behind it. Not a test: run it by hand,
// with the file to write as its argument.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb
//
// With `pictures` and a beginning of a path after the file, it also draws the buildings side by
// side, with metres to the right and metres up, into PNG files: <beginning>-front-full.png and
// <beginning>-front-simpler.png from the south, <beginning>-side-full.png and
// <beginning>-side-simpler.png from the east, and <beginning>-front-before.png and
// <beginning>-side-before.png in `full` without the gables and the roof's Shapes. With `time`, it
// says how long the gables and roofs of 10,000 buildings of the ticket with 4 dormers and a chimney
// take on one thread.
//
//     out/build/linux/tests/city-grammar-whole-buildings-glb buildings.glb pictures /tmp/buildings
//     time

#include "Buildings/BuildingMesh.hpp"
#include "Export/Glb.hpp"
#include "Facades/Facade.hpp"
#include "Facades/GablesAndRoof.hpp"
#include "Rules/Colours.hpp"
#include "Rules/Evaluation.hpp"
#include "Rules/RuleFile.hpp"
#include "unit/Facades/ExampleWalls.hpp"
#include "unit/Facades/WholeBuildings.hpp"

#include <CityGrammar/Colour.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Result.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using CityGrammar::Detail::Building;
using CityGrammar::Detail::BuildingMesh;
using CityGrammar::Detail::Colours;
using CityGrammar::Detail::FacadeMesh;
using CityGrammar::Detail::FacadePart;
using CityGrammar::Detail::FacadeWall;
using CityGrammar::Detail::GlbMesh;
using CityGrammar::Detail::GlbPiece;
using CityGrammar::Detail::GlbScene;
using CityGrammar::Detail::LevelOfDetail;
using CityGrammar::Detail::MeshPiece;
using CityGrammar::Detail::MeshPoint;
using CityGrammar::Detail::PieceKind;
using CityGrammar::Detail::RuleFile;
using WholeBuildings::Example;

// The gap between two buildings side by side, and between the two rows of the GLB file, in metres.
constexpr double kGapM = 6.0;
constexpr double kRowsApartM = 30.0;
// The buildings the time is taken for, and the pixels along the longer side of each picture.
constexpr std::size_t kTimedBuildings = 10'000;
constexpr std::int32_t kPicturePx = 2400;

// One flat piece of a building, in one colour.
struct Piece {
    std::size_t mColour = 0;
    std::vector<MeshPoint> mPoints;
    std::vector<std::array<std::uint32_t, 3>> mTriangles;
};

// A building made of its example: its pieces in each level, and without what this tool shows new.
struct MadeBuilding {
    Example mExample;
    std::vector<Piece> mFull;
    std::vector<Piece> mSimpler;
    std::vector<Piece> mBefore;
};

RuleFile FileOf(const Example& example) {
    CityGrammar::Result<RuleFile> file =
        CityGrammar::Detail::ReadRuleFile(ExampleWalls::RuleFileText(example.mBuildings));
    if (!file) {
        throw std::runtime_error(example.mName + ": " + file.error().mMessage);
    }
    return std::move(file).value();
}

// The colour of a piece of the building's mesh.
std::size_t ColourOf(const Example& example, PieceKind kind) {
    switch (kind) {
    case PieceKind::FirstSlope:
    case PieceKind::FlatRoof:
        return example.mLook.mRoofColour;
    case PieceKind::SecondSlope:
    case PieceKind::Upright:
        return example.mLook.mUpperRoofColour;
    case PieceKind::WallBelowEaves:
    case PieceKind::WallAboveEaves:
    case PieceKind::Parapet:
        break;
    }
    return example.mLook.mWallColour;
}

void AddBuilding(const Example& example, const BuildingMesh& mesh, std::vector<Piece>& pieces) {
    for (const MeshPiece& piece : mesh.mPieces) {
        Piece made{.mColour = ColourOf(example, piece.mKind), .mPoints = {}, .mTriangles = {}};
        made.mPoints.assign(mesh.mPoints.begin() + static_cast<std::ptrdiff_t>(piece.mFirstPoint),
                            mesh.mPoints.begin() +
                                static_cast<std::ptrdiff_t>(piece.mFirstPoint + piece.mPointCount));
        for (std::size_t t = piece.mFirstTriangle; t < piece.mFirstTriangle + piece.mTriangleCount;
             ++t) {
            std::array<std::uint32_t, 3> triangle = mesh.mTriangles[t];
            for (std::uint32_t& index : triangle) {
                index -= static_cast<std::uint32_t>(piece.mFirstPoint);
            }
            made.mTriangles.push_back(triangle);
        }
        pieces.push_back(std::move(made));
    }
}

void AddFacade(const FacadeMesh& mesh, std::vector<Piece>& pieces) {
    for (const FacadePart& part : mesh.mParts) {
        Piece made{.mColour = part.mColour, .mPoints = {}, .mTriangles = {}};
        made.mPoints.assign(mesh.mPoints.begin() + static_cast<std::ptrdiff_t>(part.mFirstPoint),
                            mesh.mPoints.begin() +
                                static_cast<std::ptrdiff_t>(part.mFirstPoint + part.mPointCount));
        for (std::size_t t = part.mFirstTriangle; t < part.mFirstTriangle + part.mTriangleCount;
             ++t) {
            std::array<std::uint32_t, 3> triangle = mesh.mTriangles[t];
            for (std::uint32_t& index : triangle) {
                index -= static_cast<std::uint32_t>(part.mFirstPoint);
            }
            made.mTriangles.push_back(triangle);
        }
        pieces.push_back(std::move(made));
    }
}

template <class T>
T Checked(CityGrammar::Result<T> made, const std::string& name) {
    if (!made) {
        throw std::runtime_error(name + ": " + made.error().mMessage);
    }
    return std::move(made).value();
}

// The pieces of `example` in `detail`: its walls and roof, what stands on its walls, and with
// `withRoof` what stands on its gables and roof.
std::vector<Piece> PiecesOf(const Example& example, const RuleFile& file, LevelOfDetail detail,
                            bool withRoof) {
    const Building& building = example.mBuilding;
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(building);
    const auto facts = ExampleWalls::BuildingFacts(example.mHeights);
    std::vector<Piece> pieces;
    AddBuilding(example, mesh, pieces);
    for (std::size_t edge = 0; edge < building.mOutline.size(); ++edge) {
        const FacadeWall wall{.mStart = building.mOutline[edge],
                              .mEnd = building.mOutline[(edge + 1) % building.mOutline.size()],
                              .mZero = building.mZero,
                              .mEavesM = building.mEavesM,
                              .mSide = building.mSides[edge]};
        AddFacade(Checked(ExampleWalls::FacadeOf(file, wall, facts, example.mLook, detail,
                                                 ExampleWalls::WallPlace(edge)),
                          example.mName),
                  pieces);
    }
    if (withRoof) {
        AddFacade(Checked(WholeBuildings::GablesAndRoofOf(file, building, mesh, facts,
                                                          example.mLook, detail),
                          example.mName),
                  pieces);
    }
    return pieces;
}

std::vector<MadeBuilding> MakeBuildings() {
    std::vector<MadeBuilding> buildings;
    for (const Example& example : WholeBuildings::All()) {
        const RuleFile file = FileOf(example);
        buildings.push_back({.mExample = example,
                             .mFull = PiecesOf(example, file, LevelOfDetail::Full, true),
                             .mSimpler = PiecesOf(example, file, LevelOfDetail::Simpler, true),
                             .mBefore = PiecesOf(example, file, LevelOfDetail::Full, false)});
    }
    return buildings;
}

// How wide a building is, east, and how deep, north, in metres.
std::pair<double, double> SizeOf(const Building& building) {
    double east = 0.0;
    double north = 0.0;
    for (const auto& point : building.mOutline) {
        east = std::max(east, CityGrammar::Detail::GuToMetres(point.mEast));
        north = std::max(north, CityGrammar::Detail::GuToMetres(point.mNorth));
    }
    return {east, north};
}

GlbMesh MeshOf(const std::string& name, const std::vector<Piece>& pieces) {
    GlbMesh mesh{.mName = name};
    for (const Piece& piece : pieces) {
        const auto first = static_cast<std::uint32_t>(mesh.mPoints.size());
        mesh.mPieces.push_back(GlbPiece{.mFirstPoint = mesh.mPoints.size(),
                                        .mPointCount = piece.mPoints.size(),
                                        .mFirstTriangle = mesh.mTriangles.size(),
                                        .mTriangleCount = piece.mTriangles.size(),
                                        .mMaterial = piece.mColour});
        mesh.mPoints.insert(mesh.mPoints.end(), piece.mPoints.begin(), piece.mPoints.end());
        for (std::array<std::uint32_t, 3> triangle : piece.mTriangles) {
            for (std::uint32_t& index : triangle) {
                index += first;
            }
            mesh.mTriangles.push_back(triangle);
        }
    }
    return mesh;
}

GlbScene SceneOf(const std::vector<MadeBuilding>& buildings) {
    GlbScene scene;
    for (const auto& colour : Colours()) {
        scene.mMaterials.push_back({.mName = std::string(colour.mName),
                                    .mColour = colour.mRgb,
                                    .mRoughness = colour.mName == "glass" ? 0.2 : 0.85});
    }
    scene.mObjects.push_back({.mName = "buildings"});
    scene.mExtras = {
        {.mName = "generator", .mValue = std::string("city-grammar-whole-buildings-glb")}};
    double eastM = 0.0;
    for (const MadeBuilding& building : buildings) {
        for (const LevelOfDetail detail : {LevelOfDetail::Full, LevelOfDetail::Simpler}) {
            const bool full = detail == LevelOfDetail::Full;
            const std::string name = building.mExample.mName + (full ? ", full" : ", simpler");
            scene.mObjects.push_back({.mName = name,
                                      .mMesh = scene.mMeshes.size(),
                                      .mParent = std::size_t{0},
                                      .mPositionM = {eastM, 0.0, full ? 0.0 : -kRowsApartM}});
            scene.mMeshes.push_back(MeshOf(name, full ? building.mFull : building.mSimpler));
        }
        eastM += SizeOf(building.mExample.mBuilding).first + kGapM;
    }
    return scene;
}

// A view of the buildings: from the south, or from the east.
enum class View : std::uint8_t { Front, Side };

// A triangle as the view sees it: its corners right and up, how near each is, and its colour.
struct Seen {
    std::array<CityGrammar::Point, 3> mCorners{};
    std::array<double, 3> mNear{};
    CityGrammar::Rgb8 mColour{};
};

// `colour`, lighter where the face looks up or to the light.
CityGrammar::Rgb8 Shaded(CityGrammar::Rgb8 colour, const std::array<float, 3>& normal) {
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

// The buildings side by side, as `view` sees them, with metres to the right and up: each pixel
// takes the colour of the nearest triangle that faces the view, from 2 x 2 samples. Sorting whole
// triangles from back to front can't do, because solar panels and dormers lie over triangles of
// the roof that are far larger than they.
CityGrammar::PlanImage PictureOf(const std::vector<MadeBuilding>& buildings, View view,
                                 const std::vector<Piece> MadeBuilding::* pieces) {
    std::vector<Seen> seen;
    double offsetM = 0.0;
    double highestM = 0.0;
    for (const MadeBuilding& building : buildings) {
        const auto [widthM, depthM] = SizeOf(building.mExample.mBuilding);
        for (const Piece& piece : building.*pieces) {
            for (const auto& triangle : piece.mTriangles) {
                const std::array<float, 3>& normal = piece.mPoints[triangle[0]].mNormal;
                // From the south the view looks north, along -z; from the east, west, along -x.
                const double facing = view == View::Front ? static_cast<double>(normal[2])
                                                          : static_cast<double>(normal[0]);
                if (!(facing > 1e-6)) {
                    continue;
                }
                Seen one{.mCorners = {},
                         .mNear = {},
                         .mColour = Shaded(Colours()[piece.mColour].mRgb, normal)};
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto& position = piece.mPoints[triangle[k]].mPosition;
                    const double x = static_cast<double>(position[0]);
                    const double up = static_cast<double>(position[1]);
                    const double z = static_cast<double>(position[2]);
                    one.mCorners[k] = view == View::Front
                                          ? CityGrammar::Point{.mEast = offsetM + x, .mNorth = up}
                                          : CityGrammar::Point{.mEast = offsetM - z, .mNorth = up};
                    one.mNear[k] = view == View::Front ? z : x;
                    highestM = std::max(highestM, up);
                }
                seen.push_back(one);
            }
        }
        offsetM += (view == View::Front ? widthM : depthM) + kGapM;
    }
    const double westM = -kGapM / 2.0;
    const double southM = -1.0;
    const double widthM = offsetM;
    const double heightM = highestM + 2.0;
    const double pixelM = std::max(widthM, heightM) / static_cast<double>(kPicturePx);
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
            xs[k] = (one.mCorners[k].mEast - westM) / sampleM;
            ys[k] = (southM + heightM - one.mCorners[k].mNorth) / sampleM;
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

void WritePicture(const CityGrammar::PlanImage& image, const std::string& path) {
    const CityGrammar::Result<std::vector<std::uint8_t>> png = CityGrammar::EncodePng(image);
    if (!png) {
        throw std::runtime_error("Can't encode " + path + ": " + png.error().mMessage);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(png->data()),
               static_cast<std::streamsize>(png->size()));
    if (!file.flush()) {
        throw std::runtime_error("Can't write " + path);
    }
    std::cout << "Wrote " << path << "\n";
}

// Makes the gables and roofs of 10,000 buildings of the ticket with 4 dormers at the street and a
// chimney behind, each with an Evaluator of its own as each building would have, and says how long
// that took. The mesh of the walls and the roof is made once, before the clock starts.
void TimeBuildings() {
    const Example example{.mName = "building of the ticket",
                          .mBuilding = WholeBuildings::TicketBuilding(1.05),
                          .mBuildings = WholeBuildings::DormersAndChimney(),
                          .mHeights = WholeBuildings::TicketHeights(),
                          .mLook = ExampleWalls::Look()};
    const RuleFile file = FileOf(example);
    const BuildingMesh mesh = CityGrammar::Detail::MakeBuildingMesh(example.mBuilding);
    const auto facts = ExampleWalls::BuildingFacts(example.mHeights);
    std::size_t triangles = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < kTimedBuildings; ++i) {
        CityGrammar::Detail::Evaluator evaluator(file, 0, ExampleWalls::kSeed);
        const CityGrammar::Result<FacadeMesh> made = CityGrammar::Detail::MakeGablesAndRoof(
            example.mBuilding, mesh, evaluator, file.mDistrictKinds.at(0), facts, example.mLook,
            WholeBuildings::BuildingPlace(i), LevelOfDetail::Full);
        triangles += made ? made->mTriangles.size() : 0;
    }
    const auto end = std::chrono::steady_clock::now();
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    std::cout << "Made the gables and roofs of " << kTimedBuildings
              << " buildings of the ticket with 4 dormers and a chimney, with " << triangles
              << " triangles, in " << milliseconds.count() << " ms on one thread\n";
}

int Run(const std::vector<std::string>& arguments) {
    const std::vector<MadeBuilding> buildings = MakeBuildings();
    const GlbScene scene = SceneOf(buildings);
    const CityGrammar::Result<std::vector<std::uint8_t>> bytes =
        CityGrammar::Detail::EncodeGlb(scene);
    if (!bytes) {
        std::cerr << "Can't write the GLB file: " << bytes.error().mMessage << "\n";
        return 1;
    }
    std::ofstream file(arguments[1], std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes->data()),
               static_cast<std::streamsize>(bytes->size()));
    if (!file.flush()) {
        std::cerr << "Can't write " << arguments[1] << "\n";
        return 1;
    }
    std::size_t triangles = 0;
    for (const GlbMesh& mesh : scene.mMeshes) {
        triangles += mesh.mTriangles.size();
    }
    std::cout << "Wrote " << scene.mMeshes.size() << " buildings, " << triangles
              << " triangles, to " << arguments[1] << "\n";
    for (std::size_t i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == "pictures" && i + 1 < arguments.size()) {
            const std::string& beginning = arguments[++i];
            for (const auto& [view, name] :
                 {std::pair{View::Front, "-front"}, std::pair{View::Side, "-side"}}) {
                WritePicture(PictureOf(buildings, view, &MadeBuilding::mBefore),
                             beginning + name + "-before.png");
                WritePicture(PictureOf(buildings, view, &MadeBuilding::mFull),
                             beginning + name + "-full.png");
                WritePicture(PictureOf(buildings, view, &MadeBuilding::mSimpler),
                             beginning + name + "-simpler.png");
            }
        } else if (arguments[i] == "time") {
            TimeBuildings();
        } else {
            std::cerr << "Unknown argument: " << arguments[i] << "\n";
            return 2;
        }
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::vector<std::string> arguments(argv, argv + argc);
        if (arguments.size() < 2) {
            std::cerr << "Usage: city-grammar-whole-buildings-glb <file.glb> [pictures "
                         "<beginning>] [time]\n";
            return 2;
        }
        return Run(arguments);
    } catch (const std::exception& error) {
        std::cerr << "city-grammar-whole-buildings-glb: " << error.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "city-grammar-whole-buildings-glb: failed\n";
        return 1;
    }
}
