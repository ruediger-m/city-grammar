#pragma once

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <cstdint>
#include <memory>

namespace CityGrammar::App {

/// Makes Settlements for the window, on threads of its own, so that the window never stands still.
/// The scripts hand it settings with `make`. What it made comes back as signals, always on the main
/// thread:
///
/// - `made(settlement: Dictionary)`: a new Settlement is ready, and its Plan. "plan" is a list of
///   meshes' arrays, drawn one after another, each corner with the way to its stroke's edge as UV
///   (PlanTriangles.hpp); "paper" is the colour below them, "area" the Rect2 that the Plan shows,
///   in metres east and north; "phases" has for each Phase its "era" and how many Main Buildings
///   were "made"; "seed" is its seed, and
///   "number" the request that it was made for, as `make` returned it.
/// - `built(view: Dictionary)`: the 3D view of that Settlement is ready. "groups" lists everything
///   it shows, each with a "name" that stays the same from one Settlement to the next, whether it
///   has "changed" since the last `built`, and if so its "parts", MeshParts. What the last one
///   showed and this one doesn't name is gone. "field" is the colour of the fields.
/// - `failed(mistake: Dictionary)`: the settings can't be made. "message" is the library's message,
///   "key_path" the setting it is about, or empty. It comes only for the last request.
///
/// Each `built` belongs to the last `made` before it. After a `failed`, those of the last good
/// Settlement may still come.
class SettlementMaker final : public godot::Node {
    GDCLASS(SettlementMaker, godot::Node)

public:
    SettlementMaker();
    ~SettlementMaker() override;

    /// Makes the Settlement of `settings`, as SettingsOfGodot.hpp has them. It drops what it is
    /// making for an earlier call. The last Settlement that was ready stays, and what didn't
    /// change since is taken over from it. Returns the number of this request: 1 for the first one,
    /// then 2. Outside the scene tree it does nothing and returns 0.
    std::int64_t Make(const godot::Dictionary& settings);

    /// Whether it is making something, or has something that it hasn't told yet.
    [[nodiscard]] bool IsWorking() const;

    /// How far it is: the name of the "step" and the "share" of the whole work, from 0 to 1. Empty
    /// while it isn't working.
    [[nodiscard]] godot::Dictionary HowFar() const;

    /// Tells what has become ready since the last frame.
    void _process(double delta) override;

    /// Starts the threads.
    void _enter_tree() override;

    /// Ends the work and its threads, such as when the window closes. That takes about 0.1 s.
    void _exit_tree() override;

protected:
    static void _bind_methods();

private:
    class Work;

    std::unique_ptr<Work> mWork;
};

} // namespace CityGrammar::App
