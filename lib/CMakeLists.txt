# The library. The command-line tool and the Godot app link city-grammar and see only its public
# headers (ADR 0002). Tests and benchmarks link city-grammar-internal, which adds the private ones.
add_library(city-grammar STATIC)
target_sources(
    city-grammar
    PRIVATE
        src/Basics/Assert.cpp
        src/Basics/Assert.hpp
        src/Basics/CopySafeVariant.hpp
        src/Basics/FileLogSink.cpp
        src/Basics/Hash.hpp
        src/Basics/Log.cpp
        src/Basics/Logging.hpp
        src/Basics/LogLine.cpp
        src/Basics/LogLine.hpp
        src/Basics/NotEnoughMemory.hpp
        src/Basics/Progress.cpp
        src/Basics/Result.cpp
        src/Basics/RunTasks.cpp
        src/Basics/RunTasks.hpp
        src/Basics/Stop.hpp
        src/Basics/ThreadPool.cpp
        src/Basics/WordHash.hpp
        src/Blocks/BlockCorners.cpp
        src/Blocks/Blocks.cpp
        src/Blocks/Blocks.hpp
        src/Buildings/BuildingMesh.cpp
        src/Buildings/BuildingMesh.hpp
        src/Buildings/Gables.cpp
        src/Buildings/Gables.hpp
        src/Buildings/Triangulate.cpp
        src/Buildings/Triangulate.hpp
        src/Export/Glb.cpp
        src/Export/Glb.hpp
        src/Export/HostMeshes.cpp
        src/Export/HostMeshes.hpp
        src/Export/LevelOfGlbDetail.hpp
        src/Export/MakeBuildings.cpp
        src/Export/MakeGlb.cpp
        src/Export/MakeGround.cpp
        src/Export/MakeMap.cpp
        src/Export/Map.cpp
        src/Export/Map.hpp
        src/Export/SettlementGlb.cpp
        src/Export/SettlementGlb.hpp
        src/Facades/Bay.cpp
        src/Facades/Bay.hpp
        src/Facades/BuildingAdditions.cpp
        src/Facades/BuildingAdditions.hpp
        src/Facades/Church.cpp
        src/Facades/Church.hpp
        src/Facades/Facade.cpp
        src/Facades/Facade.hpp
        src/Facades/FacadeShapes.cpp
        src/Facades/FacadeShapes.hpp
        src/Facades/FaceMesh.cpp
        src/Facades/FaceMesh.hpp
        src/Facades/GablesAndRoof.cpp
        src/Facades/GablesAndRoof.hpp
        src/Facades/RoofSide.cpp
        src/Facades/RoofSide.hpp
        src/Facades/Solids.cpp
        src/Facades/Solids.hpp
        src/Facades/Station.cpp
        src/Facades/Station.hpp
        src/Facades/SurfaceRules.cpp
        src/Facades/SurfaceRules.hpp
        src/Facades/Turret.cpp
        src/Facades/Turret.hpp
        src/Facades/WallFrame.cpp
        src/Facades/WallFrame.hpp
        src/Facades/WholeBuilding.cpp
        src/Facades/WholeBuilding.hpp
        src/Geometry/Bounds.cpp
        src/Geometry/Bounds.hpp
        src/Geometry/Clipper.cpp
        src/Geometry/Clipper.hpp
        src/Geometry/Grid.cpp
        src/Geometry/Grid.hpp
        src/Geometry/Int128.cpp
        src/Geometry/Int128.hpp
        src/Geometry/Polygon.cpp
        src/Geometry/Polygon.hpp
        src/Geometry/Predicates.cpp
        src/Geometry/Predicates.hpp
        src/Geometry/Rings.cpp
        src/Geometry/Rings.hpp
        src/Ground/FlatArea.cpp
        src/Ground/FlatArea.hpp
        src/Ground/GroundMesh.hpp
        src/Ground/Trees.cpp
        src/Ground/Trees.hpp
        src/Growth/BesideOlderRoads.cpp
        src/Growth/BesideOlderRoads.hpp
        src/Growth/CentreForms.cpp
        src/Growth/CentreForms.hpp
        src/Growth/CentreLand.cpp
        src/Growth/CentreLand.hpp
        src/Growth/CentreSquare.cpp
        src/Growth/CentreSquare.hpp
        src/Growth/ConvexPieces.cpp
        src/Growth/ConvexPieces.hpp
        src/Growth/CutInTwo.cpp
        src/Growth/CutInTwo.hpp
        src/Growth/Directions.cpp
        src/Growth/Directions.hpp
        src/Growth/FillLand.cpp
        src/Growth/FillLand.hpp
        src/Growth/GridStreets.cpp
        src/Growth/GridStreets.hpp
        src/Growth/Growth.cpp
        src/Growth/Growth.hpp
        src/Growth/GrownLanes.cpp
        src/Growth/GrownLanes.hpp
        src/Growth/LanesPhase.cpp
        src/Growth/LanesPhase.hpp
        src/Growth/LaterPhase.cpp
        src/Growth/LaterPhase.hpp
        src/Growth/LongSide.cpp
        src/Growth/LongSide.hpp
        src/Growth/MainStreets.cpp
        src/Growth/MainStreets.hpp
        src/Growth/MainStreetThroughCentre.cpp
        src/Growth/MainStreetThroughCentre.hpp
        src/Growth/ParallelStreets.cpp
        src/Growth/ParallelStreets.hpp
        src/Growth/ParkAndAxis.cpp
        src/Growth/ParkAndAxis.hpp
        src/Growth/PhaseFacts.hpp
        src/Growth/PhaseOutline.cpp
        src/Growth/PhaseOutline.hpp
        src/Growth/PhasePark.cpp
        src/Growth/PhasePark.hpp
        src/Growth/PhaseStreets.cpp
        src/Growth/PhaseStreets.hpp
        src/Growth/Phases.cpp
        src/Growth/Phases.hpp
        src/Growth/PieceStreets.cpp
        src/Growth/PieceStreets.hpp
        src/Growth/PlainRows.cpp
        src/Growth/PlainRows.hpp
        src/Growth/RiverAndRailway.cpp
        src/Growth/RiverAndRailway.hpp
        src/Growth/RiverBank.cpp
        src/Growth/RiverBank.hpp
        src/Growth/SeparateAreas.cpp
        src/Growth/SeparateAreas.hpp
        src/Growth/StationPlace.cpp
        src/Growth/StationPlace.hpp
        src/Growth/StreetNet.cpp
        src/Growth/StreetNet.hpp
        src/Growth/StreetsValues.cpp
        src/Growth/StreetsValues.hpp
        src/Growth/WaysAtLines.cpp
        src/Growth/WaysAtLines.hpp
        src/Layout/Bank.cpp
        src/Layout/Bank.hpp
        src/Layout/BlockSides.cpp
        src/Layout/BlockSides.hpp
        src/Layout/FootprintKinds.cpp
        src/Layout/FootprintKinds.hpp
        src/Layout/Layout.hpp
        src/Layout/LayoutCheck.cpp
        src/Layout/LayoutCheck.hpp
        src/Layout/LayoutHash.cpp
        src/Layout/LayoutHash.hpp
        src/Layout/LayoutMeasures.cpp
        src/Layout/LayoutMeasures.hpp
        src/Layout/LotFrame.cpp
        src/Layout/LotFrame.hpp
        src/Layout/LotsFacts.cpp
        src/Layout/LotsFacts.hpp
        src/Layout/Passages.cpp
        src/Layout/Passages.hpp
        src/Layout/PhaseEnds.cpp
        src/Layout/PhaseEnds.hpp
        src/Layout/Rounding.cpp
        src/Layout/Rounding.hpp
        src/Layout/StreetLand.cpp
        src/Layout/StreetLand.hpp
        src/Layout/Surroundings.cpp
        src/Layout/Surroundings.hpp
        src/Layout/WhatIsHere.cpp
        src/Layout/WhatIsHere.hpp
        src/Lots/Lots.cpp
        src/Lots/Lots.hpp
        src/Objects/AreaPieces.cpp
        src/Objects/AreaPieces.hpp
        src/Objects/BuildingObjects.cpp
        src/Objects/BuildingObjects.hpp
        src/Objects/CutSheet.cpp
        src/Objects/CutSheet.hpp
        src/Objects/GroundObjects.cpp
        src/Objects/GroundObjects.hpp
        src/Objects/LineBeside.cpp
        src/Objects/LineBeside.hpp
        src/Objects/LinesObjects.cpp
        src/Objects/LinesObjects.hpp
        src/Objects/MadeFrom.cpp
        src/Objects/MadeFrom.hpp
        src/Objects/MeshParts.cpp
        src/Objects/MeshParts.hpp
        src/Objects/PartsOfBuildings.cpp
        src/Objects/PartsOfBuildings.hpp
        src/Objects/PartsOfGround.cpp
        src/Objects/PartsOfGround.hpp
        src/Objects/Platforms.cpp
        src/Objects/Platforms.hpp
        src/Objects/SheetFaces.cpp
        src/Objects/SheetFaces.hpp
        src/Objects/SurroundingsObjects.cpp
        src/Objects/SurroundingsObjects.hpp
        src/Placement/Amenities.cpp
        src/Placement/Amenities.hpp
        src/Placement/AmenityLand.cpp
        src/Placement/AmenityLand.hpp
        src/Placement/AmenityLots.cpp
        src/Placement/AmenityLots.hpp
        src/Placement/AmenityValues.cpp
        src/Placement/AmenityValues.hpp
        src/Placement/AxisTrees.cpp
        src/Placement/AxisTrees.hpp
        src/Placement/DistrictPlacement.cpp
        src/Placement/DistrictPlacement.hpp
        src/Placement/JoinLand.cpp
        src/Placement/JoinLand.hpp
        src/Placement/LotAmenities.cpp
        src/Placement/LotAmenities.hpp
        src/Placement/LotPlace.cpp
        src/Placement/LotPlace.hpp
        src/Placement/ParkFacts.cpp
        src/Placement/ParkFacts.hpp
        src/Placement/PhaseAmenities.cpp
        src/Placement/PhaseAmenities.hpp
        src/Placement/PhaseEstimate.cpp
        src/Placement/PhaseEstimate.hpp
        src/Placement/Placement.cpp
        src/Placement/Placement.hpp
        src/Placement/PlantTrees.cpp
        src/Placement/PlantTrees.hpp
        src/Placement/SharedCourtyards.cpp
        src/Placement/SharedCourtyards.hpp
        src/Placement/Station.cpp
        src/Placement/Station.hpp
        src/Placement/TreePlanter.cpp
        src/Placement/TreePlanter.hpp
        src/Plan/DrawLayout.cpp
        src/Plan/DrawLayout.hpp
        src/Plan/DrawSurroundings.cpp
        src/Plan/DrawSurroundings.hpp
        src/Plan/Legend.cpp
        src/Plan/Legend.hpp
        src/Plan/OriginValues.cpp
        src/Plan/OriginValues.hpp
        src/Plan/PlanBuilder.cpp
        src/Plan/PlanBuilder.hpp
        src/Plan/Platforms.cpp
        src/Plan/Platforms.hpp
        src/Plan/Png.cpp
        src/Plan/Raster.cpp
        src/Plan/Raster.hpp
        src/Plan/RasterisePlan.cpp
        src/Plan/ScaleBar.cpp
        src/Plan/ScaleBar.hpp
        src/Plan/Svg.cpp
        src/Plan/SvgShapes.hpp
        src/Roofs/RoofCheck.cpp
        src/Roofs/RoofCheck.hpp
        src/Roofs/RoofProfiles.cpp
        src/Roofs/RoofProfiles.hpp
        src/Roofs/StraightSkeleton.cpp
        src/Roofs/StraightSkeleton.hpp
        src/Rules/BuildingLook.cpp
        src/Rules/BuildingLook.hpp
        src/Rules/BuildingRulesHash.cpp
        src/Rules/BuildingRulesHash.hpp
        src/Rules/PhaseRulesHash.cpp
        src/Rules/PhaseRulesHash.hpp
        src/Rules/BuildingValues.cpp
        src/Rules/BuildingValues.hpp
        src/Rules/CaseValues.hpp
        src/Rules/CheckRuleFile.cpp
        src/Rules/CompleteRuleFile.cpp
        src/Rules/CompleteRuleFile.hpp
        src/Rules/Colours.cpp
        src/Rules/Colours.hpp
        src/Rules/CutSizes.cpp
        src/Rules/CutSizes.hpp
        src/Rules/Evaluation.cpp
        src/Rules/Evaluation.hpp
        src/Rules/Facts.cpp
        src/Rules/Facts.hpp
        src/Rules/Notation.cpp
        src/Rules/Notation.hpp
        src/Rules/RuleFile.cpp
        src/Rules/RuleFile.hpp
        src/Rules/RuleFileContents.cpp
        src/Rules/RulesHasher.cpp
        src/Rules/RulesHasher.hpp
        src/Rules/Sliders.cpp
        src/Rules/Sliders.hpp
        src/Rules/Suggestion.cpp
        src/Rules/Suggestion.hpp
        src/Rules/Techniques.cpp
        src/Rules/Techniques.hpp
        src/Rules/Tokens.cpp
        src/Rules/Tokens.hpp
        src/Rules/TomlInput.cpp
        src/Rules/TomlInput.hpp
        src/Rules/TomlLibrary.cpp
        src/Rules/Utf8.cpp
        src/Rules/Utf8.hpp
        src/Settlement/GrowSurroundings.cpp
        src/Settlement/GrowSurroundings.hpp
        src/Settlement/KeptPhases.cpp
        src/Settlement/KeptPhases.hpp
        src/Settlement/PhaseKeys.cpp
        src/Settlement/PhaseKeys.hpp
        src/Settlement/MakeSettlement.cpp
        src/Settlement/MakeSurroundings.cpp
        src/Settlement/RuleFileTrial.cpp
        src/Settlement/Settlement.cpp
        src/Settlement/SettlementAccess.hpp
        src/Settlement/SurroundingsAccess.hpp
        src/Settlement/TrialSettings.hpp
        src/Settlement/WhatIsHere.cpp
        src/SettlementFile/CompassSides.hpp
        src/SettlementFile/Presets.cpp
        src/SettlementFile/PresetTexts.hpp
        src/SettlementFile/ReadSettlementFile.cpp
        src/SettlementFile/SettlementFile.cpp
        src/SettlementFile/SettlementFileText.hpp
        src/SettlementFile/Version.cpp
        src/SettlementFile/Version.hpp
        src/SettlementFile/WriteSettlementFile.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/CityGrammar/Buildings.hpp
            include/CityGrammar/Colour.hpp
            include/CityGrammar/Executor.hpp
            include/CityGrammar/Export.hpp
            include/CityGrammar/Ground.hpp
            include/CityGrammar/Log.hpp
            include/CityGrammar/Mesh.hpp
            include/CityGrammar/Plan.hpp
            include/CityGrammar/Presets.hpp
            include/CityGrammar/Progress.hpp
            include/CityGrammar/Result.hpp
            include/CityGrammar/RuleFileTrial.hpp
            include/CityGrammar/RuleFiles.hpp
            include/CityGrammar/Settlement.hpp
            include/CityGrammar/SettlementFile.hpp
            include/CityGrammar/SettlementSettings.hpp
            include/CityGrammar/Sliders.hpp
            include/CityGrammar/Surroundings.hpp
            include/CityGrammar/WhatIsHere.hpp
)
# Builds the files that match `pattern` into the library as text, with the script `script`, which
# writes them into the C++ file `output`. A new file is found when CMake configures again, which the
# build does by itself, and a changed one rewrites the C++ file. Configuring writes it too, so that
# clang-tidy finds it in a build that is only configured, as tools/check.sh's is. The script leaves
# the file alone when nothing changed.
function(city_grammar_embed_files pattern script output comment)
    file(GLOB files CONFIGURE_DEPENDS "${pattern}")
    # Apart by `|`: a `;` would split the argument in two.
    list(JOIN files "|" filesArgument)
    set(command "${CMAKE_COMMAND}" "-DOUTPUT=${output}" "-DFILES=${filesArgument}" -P "${script}")
    execute_process(COMMAND ${command} COMMAND_ERROR_IS_FATAL ANY)
    add_custom_command(
        OUTPUT "${output}"
        COMMAND ${command}
        DEPENDS ${files} "${script}" "${PROJECT_SOURCE_DIR}/cmake/EmbedBytes.cmake"
        COMMENT "${comment}"
        VERBATIM
    )
    target_sources(city-grammar PRIVATE "${output}")
endfunction()

# The Rule Files in rules/, for BuiltInRuleFiles().
city_grammar_embed_files(
    "${PROJECT_SOURCE_DIR}/rules/*.toml" "${PROJECT_SOURCE_DIR}/cmake/EmbedRuleFiles.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/RuleFiles.cpp"
    "Building the Rule Files of rules/ into the library"
)
# The Presets in presets/, for Presets(), in the order of their file names.
city_grammar_embed_files(
    "${PROJECT_SOURCE_DIR}/presets/*.citygrammar" "${PROJECT_SOURCE_DIR}/cmake/EmbedPresets.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Presets.cpp"
    "Building the Presets of presets/ into the library"
)
# The prompt that has an AI agent write a Rule File, for RuleFilePrompt(). The pattern is the one
# file, so a missing one leaves the list empty, and the script fails.
city_grammar_embed_files(
    "${PROJECT_SOURCE_DIR}/docs/rule-file-prompt.md"
    "${PROJECT_SOURCE_DIR}/cmake/EmbedRuleFilePrompt.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/RuleFilePrompt.cpp"
    "Building docs/rule-file-prompt.md into the library"
)

# Private headers are included as "Topic/Header.hpp".
target_include_directories(city-grammar PRIVATE src)
city_grammar_compiler_settings(city-grammar)

# ThreadPool uses std::thread, which some systems link from a library of its own.
find_package(Threads REQUIRED)
# Clipper2 joins, cuts and offsets polygons. Only src/Geometry/Clipper.cpp includes it.
find_package(Clipper2 CONFIG REQUIRED)
# earcut cuts flat areas into triangles. Only src/Ground/FlatArea.cpp includes it. It is
# header-only.
find_package(earcut_hpp CONFIG REQUIRED)
# lodepng writes PNGs. Only src/Plan/Png.cpp includes it.
find_package(lodepng CONFIG REQUIRED)
# toml++ reads Rule Files and Settlement Files. Only the files in toml_sources and
# src/Rules/TomlLibrary.cpp include it, all with the same settings. Errors come back as values,
# never as exceptions (ADR 0002). The port's library is built with exceptions, so TomlLibrary.cpp
# compiles toml++'s implementation itself, without them, once: the port's target sets
# TOML_HEADER_ONLY=0, so TOML_IMPLEMENTATION may stand in one file only. TOML_MAX_NESTED_VALUES
# keeps tables in braces and lists from nesting so deep that they overflow the stack.
# src/Rules/TomlInput.hpp does the same for keys with many parts.
find_package(tomlplusplus CONFIG REQUIRED)
set(toml_definitions TOML_EXCEPTIONS=0 TOML_ENABLE_FORMATTERS=0 TOML_MAX_NESTED_VALUES=32)
set(toml_sources src/Rules/RuleFile.cpp src/SettlementFile/ReadSettlementFile.cpp)
set_source_files_properties(${toml_sources} PROPERTIES COMPILE_DEFINITIONS "${toml_definitions}")
set_source_files_properties(
    src/Rules/TomlLibrary.cpp
    PROPERTIES COMPILE_DEFINITIONS "${toml_definitions};TOML_IMPLEMENTATION"
)
# The version of City Grammar, from project() at the top, which a Settlement File keeps as
# `made_with`, and a GLB file among its values.
set(version_definitions
    CITY_GRAMMAR_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    CITY_GRAMMAR_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    CITY_GRAMMAR_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)
set_source_files_properties(
    src/SettlementFile/Version.cpp PROPERTIES COMPILE_DEFINITIONS "${version_definitions}"
)
target_link_libraries(
    city-grammar PRIVATE Threads::Threads Clipper2::Clipper2 earcut_hpp::earcut_hpp lodepng
        tomlplusplus::tomlplusplus
)

add_library(city-grammar-internal INTERFACE)
target_include_directories(city-grammar-internal INTERFACE src)
target_link_libraries(city-grammar-internal INTERFACE city-grammar)
