#include "Objects/PartsOfGround.hpp"

#include "Basics/Assert.hpp"
#include "Facades/Facade.hpp"
#include "Objects/PartsOfBuildings.hpp"

#include <CityGrammar/Mesh.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace CityGrammar::Detail {

namespace {

// The bytes of one triangle and of one point, as PartBytesOf counts them.
constexpr std::uint64_t kTriangleBytes = 3 * sizeof(std::uint32_t);
constexpr std::uint64_t kPointBytes = sizeof(MeshPoint);

// No index in the part that is being filled yet.
constexpr std::uint32_t kNotInPart = std::numeric_limits<std::uint32_t>::max();

// Whether the triangles of `mesh` use each of its points.
bool UsesEveryPoint(const FacadeMesh& mesh) {
    std::vector<bool> used(mesh.mPoints.size(), false);
    for (const std::array<std::uint32_t, 3>& triangle : mesh.mTriangles) {
        for (const std::uint32_t index : triangle) {
            used[index] = true;
        }
    }
    for (const bool one : used) {
        if (!one) {
            return false;
        }
    }
    return true;
}

// Fills the parts of CutIntoParts one triangle after the other.
class PartFiller {
public:
    PartFiller(const FacadeMesh& mesh, std::uint64_t mostBytes)
        : mMesh(mesh), mMostBytes(mostBytes), mIndexInPart(mesh.mPoints.size(), kNotInPart) {}

    // Adds triangle `triangle` of the mesh, of colour `colour`, to the part, or to a new one when
    // it doesn't fit.
    void Add(std::size_t triangle, std::size_t colour) {
        const std::array<std::uint32_t, 3>& corners = mMesh.mTriangles[triangle];
        if (!mPart.mTriangles.empty() && mBytes + BytesOf(corners) > mMostBytes) {
            Finish();
        }
        if (mPart.mParts.empty() || mPart.mParts.back().mColour != colour) {
            CloseRun();
            mPart.mParts.push_back({.mColour = colour,
                                    .mFirstPoint = mPart.mPoints.size(),
                                    .mPointCount = 0,
                                    .mFirstTriangle = mPart.mTriangles.size(),
                                    .mTriangleCount = 0});
        }
        mBytes += BytesOf(corners);
        std::array<std::uint32_t, 3> inPart{};
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const std::uint32_t index = corners[corner];
            if (mIndexInPart[index] == kNotInPart) {
                mIndexInPart[index] = static_cast<std::uint32_t>(mPart.mPoints.size());
                mPart.mPoints.push_back(mMesh.mPoints[index]);
                mUsed.push_back(index);
            }
            inPart[corner] = mIndexInPart[index];
        }
        mPart.mTriangles.push_back(inPart);
    }

    // Ends the last part and hands all of them over.
    std::vector<FacadeMesh> Parts() && {
        if (!mPart.mTriangles.empty()) {
            Finish();
        }
        return std::move(mParts);
    }

private:
    // The bytes that `corners` add to the part: the triangle, and each point it doesn't have yet.
    [[nodiscard]] std::uint64_t BytesOf(const std::array<std::uint32_t, 3>& corners) const {
        std::uint64_t bytes = kTriangleBytes;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const std::uint32_t index = corners[corner];
            // A point that the triangle names twice counts once.
            const bool earlier =
                (corner > 0 && corners[0] == index) || (corner > 1 && corners[1] == index);
            if (!earlier && mIndexInPart[index] == kNotInPart) {
                bytes += kPointBytes;
            }
        }
        return bytes;
    }

    // Sets the counts of the run of colour that is open.
    void CloseRun() {
        if (!mPart.mParts.empty()) {
            FacadePart& run = mPart.mParts.back();
            run.mPointCount = mPart.mPoints.size() - run.mFirstPoint;
            run.mTriangleCount = mPart.mTriangles.size() - run.mFirstTriangle;
        }
    }

    // Ends the part that is being filled and begins an empty one.
    void Finish() {
        CloseRun();
        for (const std::uint32_t index : mUsed) {
            mIndexInPart[index] = kNotInPart;
        }
        mUsed.clear();
        mParts.push_back(std::exchange(mPart, FacadeMesh{}));
        mBytes = 0;
    }

    const FacadeMesh& mMesh;
    std::uint64_t mMostBytes;
    // The index in mPart of each point of the mesh, or kNotInPart.
    std::vector<std::uint32_t> mIndexInPart;
    // The points of the mesh that mPart has, so that starting the next part resets only them.
    std::vector<std::uint32_t> mUsed;
    FacadeMesh mPart;
    std::uint64_t mBytes = 0;
    std::vector<FacadeMesh> mParts;
};

} // namespace

std::vector<FacadeMesh> CutIntoParts(FacadeMesh&& mesh, std::uint64_t mostBytes) {
    CITY_GRAMMAR_ASSERT(mostBytes >= kLeastPartBytes, "a part holds at least one triangle");
    std::vector<FacadeMesh> parts;
    if (mesh.mTriangles.empty()) {
        return parts;
    }
    const std::uint64_t bytes =
        (static_cast<std::uint64_t>(mesh.mPoints.size()) * kPointBytes) +
        (static_cast<std::uint64_t>(mesh.mTriangles.size()) * kTriangleBytes);
    if (bytes <= mostBytes && UsesEveryPoint(mesh)) {
        parts.push_back(std::move(mesh));
        return parts;
    }
    PartFiller filler(mesh, mostBytes);
    std::size_t covered = 0;
    for (const FacadePart& run : mesh.mParts) {
        CITY_GRAMMAR_ASSERT(run.mFirstTriangle == covered, "the runs cover the triangles in order");
        for (std::size_t t = run.mFirstTriangle; t < run.mFirstTriangle + run.mTriangleCount; ++t) {
            for (const std::uint32_t index : mesh.mTriangles[t]) {
                CITY_GRAMMAR_ASSERT(index >= run.mFirstPoint &&
                                        index < run.mFirstPoint + run.mPointCount,
                                    "a triangle uses the points of its colour");
            }
            filler.Add(t, run.mColour);
        }
        covered = run.mFirstTriangle + run.mTriangleCount;
    }
    CITY_GRAMMAR_ASSERT(covered == mesh.mTriangles.size(), "the runs cover every triangle");
    return std::move(filler).Parts();
}

} // namespace CityGrammar::Detail
