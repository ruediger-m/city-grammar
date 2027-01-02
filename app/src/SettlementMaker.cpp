#include "SettlementMaker.hpp"

#include "GodotLogSink.hpp"
#include "GodotText.hpp"
#include "MeshPart.hpp"
#include "PlanTriangles.hpp"
#include "SettingsOfGodot.hpp"

#include <CityGrammar/Buildings.hpp>
#include <CityGrammar/Executor.hpp>
#include <CityGrammar/Export.hpp>
#include <CityGrammar/Ground.hpp>
#include <CityGrammar/Log.hpp>
#include <CityGrammar/Plan.hpp>
#include <CityGrammar/Progress.hpp>
#include <CityGrammar/Result.hpp>
#include <CityGrammar/RuleFiles.hpp>
#include <CityGrammar/Settlement.hpp>
#include <CityGrammar/SettlementSettings.hpp>

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace CityGrammar::App {

namespace {

// So many corners take Godot about a frame to hand to the graphics card.
constexpr std::size_t kCornersPerPlanMesh = 90'000;

// The steps of each Phase, and those after the last Phase: the Plan, the buildings and the ground.
constexpr int kStepsOfPhase = 5;
constexpr int kStepsAfterPhases = 3;

// One for each thread of the computer but one, which is left to the window.
std::size_t ThreadsForWork() noexcept {
    return std::max<std::size_t>(ThreadPool::HardwareThreadCount(), 2) - 1;
}

godot::Color ColourOf(Rgb8 colour) {
    return godot::Color::from_rgba8(colour.mRed, colour.mGreen, colour.mBlue);
}

// The arrays of a mesh of Godot with these corners: place, way to the stroke's edge, and colour.
godot::Array ArraysOf(const PlanTriangles& corners) {
    const auto count = static_cast<std::int64_t>(corners.size());
    godot::PackedVector2Array places;
    godot::PackedVector2Array toEdges;
    godot::PackedColorArray colours;
    places.resize(count);
    toEdges.resize(count);
    colours.resize(count);
    godot::Vector2* const placesInto = places.ptrw();
    godot::Vector2* const toEdgesInto = toEdges.ptrw();
    godot::Color* const coloursInto = colours.ptrw();
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const PlanCorner& corner = corners[i];
        placesInto[i] = godot::Vector2(corner.mEast, corner.mNorth);
        toEdgesInto[i] = godot::Vector2(corner.mToEdgeEast, corner.mToEdgeNorth);
        coloursInto[i] = godot::Color::from_rgba8(corner.mColour.mRed, corner.mColour.mGreen,
                                                  corner.mColour.mBlue, corner.mColour.mAlpha);
    }
    godot::Array arrays;
    arrays.resize(godot::Mesh::ARRAY_MAX);
    arrays[godot::Mesh::ARRAY_VERTEX] = places;
    arrays[godot::Mesh::ARRAY_TEX_UV] = toEdges;
    arrays[godot::Mesh::ARRAY_COLOR] = colours;
    return arrays;
}

// Something the 3D view shows or hides as one: a District's buildings, or a group of the ground.
template <class Part>
godot::Dictionary GroupOf(const std::string& name, bool changed, const std::vector<Part>& parts,
                          std::span<const MeshColour> colours, const std::atomic<bool>& stop) {
    godot::Dictionary group;
    group["name"] = ToGodot(name);
    group["changed"] = changed;
    if (!changed) {
        return group;
    }
    godot::Array into;
    for (const Part& part : parts) {
        if (stop.load(std::memory_order_relaxed)) {
            break;
        }
        godot::Ref<MeshPart> mesh;
        mesh.instantiate();
        mesh->Fill(part.mZero, part.mPoints, part.mTriangles, part.mColours, colours);
        into.append(mesh);
    }
    group["parts"] = into;
    return group;
}

} // namespace

// The thread that makes the Settlements, and what it shares with the main thread. The thread pool
// runs the library's tasks beside it.
class SettlementMaker::Work {
public:
    // What the main thread tells the scripts, as one signal.
    struct News {
        const char* mSignal = "";
        godot::Dictionary mWhat = {};
        std::uint64_t mNumber = 0;
    };

    Work() : mPool(ThreadsForWork()), mThread([this] { Run(); }) {}

    ~Work() {
        {
            const std::scoped_lock lock(mMutex);
            mClosing = true;
            mStop = true;
        }
        mWake.notify_one();
        mThread.join();
    }

    Work(const Work&) = delete;
    Work(Work&&) = delete;
    Work& operator=(const Work&) = delete;
    Work& operator=(Work&&) = delete;

    // Returns the number of this request.
    std::uint64_t Make(SettlementSettings settings) {
        std::uint64_t number = 0;
        {
            const std::scoped_lock lock(mMutex);
            mWaiting = std::move(settings);
            number = ++mNewest;
            mStop = true;
        }
        mWake.notify_one();
        return number;
    }

    [[nodiscard]] bool IsWorking() const {
        const std::scoped_lock lock(mMutex);
        return mBusy || mWaiting.has_value() || !mNews.empty();
    }

    [[nodiscard]] std::pair<Step, double> HowFar() const {
        const std::scoped_lock lock(mMutex);
        return {mStep, mShare};
    }

    // What has become ready since the last call, in its order. A mistake in settings that have
    // changed since isn't told.
    [[nodiscard]] std::vector<News> TakeNews() {
        std::vector<News> news;
        const std::scoped_lock lock(mMutex);
        news.swap(mNews);
        std::erase_if(news, [this](const News& one) {
            return std::string_view(one.mSignal) == "failed" && one.mNumber != mNewest;
        });
        return news;
    }

private:
    void Run() {
        while (true) {
            SettlementSettings settings;
            std::uint64_t number = 0;
            {
                std::unique_lock lock(mMutex);
                mBusy = false;
                mWake.wait(lock, [this] { return mClosing || mWaiting.has_value(); });
                if (mClosing) {
                    return;
                }
                settings = std::move(*mWaiting);
                mWaiting.reset();
                number = mNewest;
                mBusy = true;
                mStop = false;
                mStep = Step::Growth;
                mShare = 0.0;
            }
            Make(settings, number);
        }
    }

    void Make(const SettlementSettings& settings, std::uint64_t number) {
        std::vector<std::string_view> ruleFiles;
        for (const BuiltInRuleFile& file : BuiltInRuleFiles()) {
            ruleFiles.push_back(file.mText);
        }
        const int stepsOfPhases = kStepsOfPhase * static_cast<int>(settings.mPhases.size());
        int stepsDone = 0;
        const auto hear = [&](const Progress& progress) {
            // Phases that were taken over from the last Settlement had no steps.
            if (progress.mStep == Step::Plan) {
                stepsDone = std::max(stepsDone, stepsOfPhases);
            }
            const std::scoped_lock lock(mMutex);
            mStep = progress.mStep;
            mShare = (stepsDone + progress.mShare) / (stepsOfPhases + kStepsAfterPhases);
            if (progress.mShare >= 1.0) {
                ++stepsDone;
            }
        };

        Result<Settlement> settlement =
            MakeSettlement(settings, ruleFiles, &mPool, &mSink, hear, &mStop,
                           mSettlement.has_value() ? &*mSettlement : nullptr);
        if (settlement.has_value()) {
            mSettlement = std::move(settlement).value();
            mSettlementNumber = number;
            mSeed = settings.mSeed;
            mPlanTold = false;
            mViewTold = false;
        } else {
            Fail(settlement.error(), number);
        }
        // After a mistake the last good Settlement stays. The mistake may have come before all of
        // it was told, and then both views wouldn't show the same one.
        if (mSettlement.has_value() && !mPlanTold) {
            mPlanTold =
                TellPlan(MakePlan(*mSettlement, {.mScaleBar = false}, &mSink, hear, &mStop));
        }
        if (mPlanTold && !mViewTold) {
            mViewTold = MakeView(hear);
        }
    }

    // Returns false, and tells nothing of it, when it was stopped or can't be made.
    bool MakeView(ProgressRef hear) {
        Result<BuildingsOfSettlement> buildings =
            MakeBuildings(*mSettlement, GlbDetail::Simpler, &mPool, &mSink,
                          mBuildings.has_value() ? &*mBuildings : nullptr, hear, &mStop);
        if (!buildings.has_value()) {
            Fail(buildings.error(), mSettlementNumber);
            return false;
        }
        Result<GroundOfSettlement> ground = MakeGround(
            *mSettlement, &mPool, &mSink, mGround.has_value() ? &*mGround : nullptr, hear, &mStop);
        if (!ground.has_value()) {
            Fail(ground.error(), mSettlementNumber);
            return false;
        }
        return TellView(std::move(buildings).value(), std::move(ground).value());
    }

    // Tells that a Settlement and its Plan are ready, or returns false when it was stopped.
    bool TellPlan(const Plan& plan) {
        godot::Array meshes;
        for (const PlanTriangles& corners : TrianglesOfPlan(plan, kCornersPerPlanMesh, mStop)) {
            if (mStop) {
                break;
            }
            meshes.append(ArraysOf(corners));
        }
        godot::Array phases;
        for (const SettlementPhase& phase : mSettlement->Phases()) {
            godot::Dictionary entry;
            entry["era"] = ToGodot(phase.mEra);
            entry["made"] = phase.mMainBuildingsMade;
            phases.append(entry);
        }
        godot::Dictionary made;
        made["plan"] = meshes;
        made["paper"] = ColourOf(plan.mPaper);
        made["area"] = godot::Rect2(
            static_cast<float>(plan.mArea.mEast), static_cast<float>(plan.mArea.mNorth),
            static_cast<float>(plan.mArea.mWidthM), static_cast<float>(plan.mArea.mHeightM));
        made["phases"] = phases;
        made["number"] = static_cast<std::int64_t>(mSettlementNumber);
        made["seed"] = static_cast<std::int64_t>(mSeed);
        // A Plan that was stopped is incomplete, and only the flag tells.
        return Tell("made", std::move(made), mSettlementNumber);
    }

    // Tells that the 3D view is ready, or returns false when it was stopped.
    bool TellView(BuildingsOfSettlement buildings, GroundOfSettlement ground) {
        const std::span<const MeshColour> colours = buildings.mColours;
        godot::Array groups;
        const auto add = [&](const std::string& name, const auto& from) {
            groups.append(GroupOf(name, from.mChanged, from.mParts, colours, mStop));
        };
        add("ground", ground.mGround);
        add("walls", ground.mWalls);
        add("river", ground.mRiver);
        add("railway", ground.mRailway);
        for (std::size_t i = 0; i < buildings.mDistricts.size(); ++i) {
            add(std::format("district_{}", i), buildings.mDistricts[i]);
        }
        godot::Dictionary view;
        view["groups"] = groups;
        const auto field = std::ranges::find(colours, "field", &MeshColour::mName);
        if (field != colours.end()) {
            view["field"] = ColourOf(field->mRgb);
        }
        // What changed is counted from the last view that was told, so one that was stopped must
        // not take its place.
        if (!Tell("built", std::move(view), mSettlementNumber)) {
            return false;
        }
        mBuildings = std::move(buildings);
        mGround = std::move(ground);
        return true;
    }

    // Tells a mistake, unless it is only that the work was stopped.
    void Fail(const Error& error, std::uint64_t number) {
        if (error.mCode == ErrorCode::Stopped) {
            return;
        }
        godot::Dictionary mistake;
        mistake["message"] = ToGodot(error.mMessage);
        mistake["key_path"] = ToGodot(error.mKeyPath);
        Tell("failed", std::move(mistake), number);
    }

    // Returns false, and tells nothing, when the work was stopped.
    bool Tell(const char* signal, godot::Dictionary what, std::uint64_t number) {
        const std::scoped_lock lock(mMutex);
        if (mStop) {
            return false;
        }
        mNews.push_back({.mSignal = signal, .mWhat = std::move(what), .mNumber = number});
        return true;
    }

    // Only the thread uses these: the last Settlement, its request and its seed, and what of it was
    // told, and the 3D view that was told last, which may belong to an older one.
    std::optional<Settlement> mSettlement;
    std::uint64_t mSettlementNumber = 0;
    std::uint64_t mSeed = 0;
    bool mPlanTold = false;
    bool mViewTold = false;
    std::optional<BuildingsOfSettlement> mBuildings;
    std::optional<GroundOfSettlement> mGround;
    GodotLogSink mSink;
    ThreadPool mPool;

    std::atomic<bool> mStop = false;
    mutable std::mutex mMutex;
    std::condition_variable mWake;
    // All of these belong to mMutex. Requests are numbered, and mNewest is the last one's.
    std::optional<SettlementSettings> mWaiting;
    std::uint64_t mNewest = 0;
    bool mClosing = false;
    bool mBusy = false;
    Step mStep = Step::Growth;
    double mShare = 0.0;
    std::vector<News> mNews;

    // Last, so that it starts when everything else is there.
    std::thread mThread;
};

SettlementMaker::SettlementMaker() = default;

SettlementMaker::~SettlementMaker() = default;

std::int64_t SettlementMaker::Make(const godot::Dictionary& settings) {
    return mWork == nullptr ? 0 : static_cast<std::int64_t>(mWork->Make(FromGodot(settings)));
}

bool SettlementMaker::IsWorking() const {
    return mWork != nullptr && mWork->IsWorking();
}

godot::Dictionary SettlementMaker::HowFar() const {
    godot::Dictionary far;
    if (IsWorking()) {
        const auto [step, share] = mWork->HowFar();
        far["step"] = ToGodot(ToString(step));
        far["share"] = share;
    }
    return far;
}

void SettlementMaker::_process(double /*delta*/) {
    if (mWork == nullptr) {
        return;
    }
    for (const Work::News& news : mWork->TakeNews()) {
        emit_signal(news.mSignal, news.mWhat);
    }
}

void SettlementMaker::_enter_tree() {
    mWork = std::make_unique<Work>();
}

void SettlementMaker::_exit_tree() {
    mWork.reset();
}

void SettlementMaker::_bind_methods() {
    godot::ClassDB::bind_method(godot::D_METHOD("make", "settings"), &SettlementMaker::Make);
    godot::ClassDB::bind_method(godot::D_METHOD("is_working"), &SettlementMaker::IsWorking);
    godot::ClassDB::bind_method(godot::D_METHOD("how_far"), &SettlementMaker::HowFar);
    for (const char* signal : {"made", "built", "failed"}) {
        godot::MethodInfo info(signal, godot::PropertyInfo(godot::Variant::DICTIONARY, "what"));
        godot::ClassDB::add_signal("SettlementMaker", info);
    }
}

} // namespace CityGrammar::App
