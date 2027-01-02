find_package(GTest CONFIG REQUIRED)
# A test reads back the PNG it wrote.
find_package(lodepng CONFIG REQUIRED)
include(GoogleTest)

add_executable(
    city-grammar-tests
    fakes/FakeExecutors.hpp
    fakes/RecordingLogSink.hpp
    unit/AssertTest.cpp
    unit/Blocks/BentNet.hpp
    unit/Blocks/BlockCornersPiecesTest.cpp
    unit/Blocks/BlockCornersTest.cpp
    unit/Blocks/BlocksTest.cpp
    unit/Buildings/BuildingMeshTest.cpp
    unit/Buildings/ExampleBuildings.hpp
    unit/Buildings/GablesTest.cpp
    unit/Buildings/MeshChecks.hpp
    unit/Buildings/TriangulateTest.cpp
    unit/DrawLayoutTest.cpp
    unit/ExecutorTest.cpp
    unit/Facades/BayTest.cpp
    unit/Facades/BuildingAdditionsTest.cpp
    unit/Facades/ChurchChecks.hpp
    unit/Facades/ChurchTest.cpp
    unit/Facades/ContemporaryBuildings.hpp
    unit/Facades/ContemporaryBuildingsTest.cpp
    unit/Facades/EraBuildingChecks.hpp
    unit/Facades/EraBuildings.hpp
    unit/Facades/ExampleAdditions.hpp
    unit/Facades/ExampleChurches.hpp
    unit/Facades/ExampleWalls.hpp
    unit/Facades/FacadeChecks.hpp
    unit/Facades/FacadeShapesTest.cpp
    unit/Facades/FacadeTest.cpp
    unit/Facades/FaceMeshTest.cpp
    unit/Facades/GablesAndRoofTest.cpp
    unit/Facades/GruenderzeitBuildings.hpp
    unit/Facades/GruenderzeitBuildingsTest.cpp
    unit/Facades/LookChecks.hpp
    unit/Facades/PreIndustrialBuildings.hpp
    unit/Facades/PreIndustrialBuildingsTest.cpp
    unit/Facades/RoofSideTest.cpp
    unit/Facades/ShippedBuildings.hpp
    unit/Facades/SolidsTest.cpp
    unit/Facades/StationTest.cpp
    unit/Facades/WholeBuildingTest.cpp
    unit/Facades/WholeBuildings.hpp
    unit/Export/GlbChecks.hpp
    unit/Export/GlbChecksTest.cpp
    unit/Export/GlbTest.cpp
    unit/Export/GroundHeaderTest.cpp
    unit/Export/Json.hpp
    unit/Export/ExampleMaps.hpp
    unit/Export/JsonTest.cpp
    unit/Export/BuildingsChecks.hpp
    unit/Export/MakeBuildingsAfterAnEditTest.cpp
    unit/Export/MakeBuildingsTest.cpp
    unit/Export/MakeGroundTest.cpp
    unit/Export/MakeMapTest.cpp
    unit/Export/MapTest.cpp
    unit/Export/SettlementGlbTest.cpp
    unit/Export/StopExportsTest.cpp
    unit/Export/XmlTree.hpp
    unit/Export/XmlTreeTest.cpp
    unit/FloatingPointTest.cpp
    unit/Geometry/BoundsTest.cpp
    unit/Geometry/ClipperTest.cpp
    unit/Geometry/GeometryTestPoints.hpp
    unit/Geometry/GridTest.cpp
    unit/Geometry/Int128Test.cpp
    unit/Geometry/PolygonTest.cpp
    unit/Geometry/PredicatesTest.cpp
    unit/Ground/ExampleAreas.hpp
    unit/Ground/FlatAreaChecks.hpp
    unit/Ground/FlatAreaChecksTest.cpp
    unit/Ground/FlatAreaTest.cpp
    unit/Ground/TreesTest.cpp
    unit/Growth/BesideOlderRoadsTest.cpp
    unit/Growth/CentreFormsTest.cpp
    unit/Growth/CentreLandTest.cpp
    unit/Growth/CentreSquareTest.cpp
    unit/Growth/ContemporaryParkTest.cpp
    unit/Growth/DirectionsTest.cpp
    unit/Growth/FillLandTest.cpp
    unit/Growth/GrowthTest.cpp
    unit/Growth/GrowLaterPhaseTest.cpp
    unit/Growth/GrownLanesTest.cpp
    unit/Growth/GruenderzeitPhasesTest.cpp
    unit/Growth/LanesPhaseTest.cpp
    unit/Growth/LaterPhaseSeedsTest.cpp
    unit/Growth/LaterPhaseTest.cpp
    unit/Growth/LaterPhases.hpp
    unit/Growth/LinesVillages.hpp
    unit/Growth/NewLands.hpp
    unit/Growth/ParallelStreetsTest.cpp
    unit/Growth/ParkAndAxisTest.cpp
    unit/Growth/PhaseParkTest.cpp
    unit/Growth/PhaseStreetsTest.cpp
    unit/Growth/PhasesTest.cpp
    unit/Growth/PieceStreetsTest.cpp
    unit/Growth/PlainRowsTest.cpp
    unit/Growth/RiverAndRailwayTest.cpp
    unit/Growth/RiverBankTest.cpp
    unit/Growth/SeparateAreasTest.cpp
    unit/Growth/StationPlaceTest.cpp
    unit/Growth/StreetPieces.hpp
    unit/Growth/StreetNetTest.cpp
    unit/Growth/VillageEdgePhasesTest.cpp
    unit/Growth/WaysAtLinesTest.cpp
    unit/HashTest.cpp
    unit/Layout/BlockSidesTest.cpp
    unit/Layout/EraNets.hpp
    unit/Layout/ExampleLayout.hpp
    unit/Layout/ExampleLayoutTest.cpp
    unit/Layout/FootprintKindsTest.cpp
    unit/Layout/LayoutCheckTest.cpp
    unit/Layout/LayoutHashTest.cpp
    unit/Layout/LayoutMeasuresTest.cpp
    unit/Layout/LotFrameTest.cpp
    unit/Layout/LotsFactsTest.cpp
    unit/Layout/PassagesTest.cpp
    unit/Layout/PhaseEndsTest.cpp
    unit/Layout/RoundingTest.cpp
    unit/Layout/StoreysCheckTest.cpp
    unit/Layout/StoreysTable.hpp
    unit/Layout/StreetLandTest.cpp
    unit/Layout/WhatIsHereTest.cpp
    unit/LegendTest.cpp
    unit/LinesOnPlanTest.cpp
    unit/LogTest.cpp
    unit/Lots/LotChecks.hpp
    unit/Lots/LotsTest.cpp
    unit/Lots/StripsTest.cpp
    unit/Lots/VillageEdgeTest.cpp
    unit/Objects/AreaPiecesTest.cpp
    unit/Objects/CornerLandLayouts.hpp
    unit/Objects/CutSheetTest.cpp
    unit/Objects/DistrictObjectsTest.cpp
    unit/Objects/GroundChecks.hpp
    unit/Objects/GroundChecksTest.cpp
    unit/Objects/GroundLayouts.hpp
    unit/Objects/GroundObjectsTest.cpp
    unit/Objects/GroundOfCornerLandTest.cpp
    unit/Objects/GroundOfLayoutsTest.cpp
    unit/Objects/HandMadeObjectsTest.cpp
    unit/Objects/LinesChecks.hpp
    unit/Objects/LinesLayouts.hpp
    unit/Objects/LineBesideTest.cpp
    unit/Objects/LinesObjectsTest.cpp
    unit/Objects/MeshKeys.hpp
    unit/Objects/ObjectChecks.hpp
    unit/Objects/ObjectChecksTest.cpp
    unit/Objects/PartChecks.hpp
    unit/Objects/PartsOfBuildingsTest.cpp
    unit/Objects/PartsOfGroundTest.cpp
    unit/Objects/PlatformsTest.cpp
    unit/Objects/SettlementPartsTest.cpp
    unit/Objects/StationObjectsTest.cpp
    unit/Objects/WholeDistricts.hpp
    unit/OriginValuesTest.cpp
    unit/Placement/AmenityLandTest.cpp
    unit/Placement/AmenityLotsTest.cpp
    unit/Placement/AmenityValuesTest.cpp
    unit/Placement/AxisTreesTest.cpp
    unit/Placement/BentNetPlacementTest.cpp
    unit/Placement/ContemporaryPlacementTest.cpp
    unit/Placement/DistrictPlacementTest.cpp
    unit/Placement/GruenderzeitPlacementTest.cpp
    unit/Placement/HandMadeDistricts.hpp
    unit/Placement/HandMadeLots.hpp
    unit/Placement/JoinLandTest.cpp
    unit/Placement/LotAmenitiesPiecesTest.cpp
    unit/Placement/LotAmenitiesTest.cpp
    unit/Placement/LotPlaceTest.cpp
    unit/Placement/ParkFactsTest.cpp
    unit/Placement/PhaseAmenitiesPiecesTest.cpp
    unit/Placement/PhaseAmenitiesTest.cpp
    unit/Placement/PhaseEstimateTest.cpp
    unit/Placement/PieceLayoutsTest.cpp
    unit/Placement/PlacementChecks.hpp
    unit/Placement/PlacementCutSizesTest.cpp
    unit/Placement/PlacementTest.cpp
    unit/Placement/PlantTreesTest.cpp
    unit/Placement/PreIndustrialPlacementTest.cpp
    unit/Placement/RandomLots.hpp
    unit/Placement/RandomLotsTest.cpp
    unit/Placement/SharedCourtyardBlocks.hpp
    unit/Placement/SharedCourtyardsTest.cpp
    unit/Placement/SlantedLotLinesTest.cpp
    unit/Placement/StationLayouts.hpp
    unit/Placement/StationTest.cpp
    unit/PlanTest.cpp
    unit/ResultTest.cpp
    unit/Roofs/ProfiledRoofTest.cpp
    unit/Roofs/RoofCheckTest.cpp
    unit/Roofs/SkeletonChecks.hpp
    unit/Roofs/SkeletonOutlines.hpp
    unit/Roofs/StraightSkeletonPropertiesTest.cpp
    unit/Roofs/StraightSkeletonTest.cpp
    unit/Rules/BuildingLookTest.cpp
    unit/Rules/BuildingValuesTest.cpp
    unit/Rules/BuiltInRuleFilesTest.cpp
    unit/Rules/CheckRuleFileTest.cpp
    unit/Rules/ColoursTest.cpp
    unit/Rules/CompleteRuleFileTest.cpp
    unit/Rules/ContemporaryRuleFileTest.cpp
    unit/Rules/CutSizesTest.cpp
    unit/Rules/EraRuleFilesTest.cpp
    unit/Rules/EvaluationTest.cpp
    unit/Rules/FactsTest.cpp
    unit/Rules/GruenderzeitRuleFileTest.cpp
    unit/Rules/NotationTest.cpp
    unit/Rules/PhaseRulesHashTest.cpp
    unit/Rules/RuleFileChecks.hpp
    unit/Rules/RuleFileGuideTest.cpp
    unit/Rules/RuleFilePromptTest.cpp
    unit/Rules/RuleFileTest.cpp
    unit/Rules/SlidersTest.cpp
    unit/Rules/SuggestionTest.cpp
    unit/Rules/Utf8Test.cpp
    unit/Settlement/AmenitiesTest.cpp
    unit/Settlement/ContemporaryDensityTest.cpp
    unit/Settlement/ExampleSettlementsTest.cpp
    unit/Settlement/GruenderzeitStartTest.cpp
    unit/Settlement/VillageEdgeStartTest.cpp
    unit/Settlement/HostQuestionsTest.cpp
    unit/Settlement/HostSettlements.hpp
    unit/Settlement/IncompleteRuleFileTest.cpp
    unit/Settlement/Edits.hpp
    unit/Settlement/EveryRuleFileEditTest.cpp
    unit/Settlement/KeptHalvesTest.cpp
    unit/Settlement/KeptPhasesTest.cpp
    unit/Settlement/MakePlanTest.cpp
    unit/Settlement/PhaseKeysTest.cpp
    unit/Settlement/MakeSettlementTest.cpp
    unit/Settlement/MakeSurroundingsTest.cpp
    unit/Settlement/NightlyList.hpp
    unit/Settlement/NightlyListTest.cpp
    unit/Settlement/RiverSettlementsTest.cpp
    unit/Settlement/RuleFileEdits.hpp
    unit/Settlement/RuleFileTrialTest.cpp
    unit/Settlement/SettlementList.hpp
    unit/Settlement/SettlementListTest.cpp
    unit/Settlement/WhatIsHereAgreesTest.cpp
    unit/SettlementFile/PresetsTest.cpp
    unit/SettlementFile/SettlementFileTest.cpp
    unit/SpaceVectors.hpp
    unit/Surroundings/GrowSurroundingsTest.cpp
    unit/Surroundings/SurroundingsLayouts.hpp
    unit/Surroundings/SurroundingsObjectsTest.cpp
    unit/Surroundings/SurroundingsPlanTest.cpp
    unit/Surroundings/SurroundingsUnchangedTest.cpp
    unit/SvgTest.cpp
    unit/TempFolder.hpp
    unit/XmlChecks.hpp
)
target_include_directories(city-grammar-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# The Rule Files that tests read.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_TEST_RULES="${CMAKE_CURRENT_SOURCE_DIR}/rules"
)
# The Rule Files that ship, built into the library, which tests compare with their files.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_RULES="${PROJECT_SOURCE_DIR}/rules"
)
# The guide to Rule Files, which a test checks against the code.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_DOCS="${PROJECT_SOURCE_DIR}/docs"
)
# The version of City Grammar, which the library writes into a Settlement File.
target_compile_definitions(
    city-grammar-tests
    PRIVATE
        CITY_GRAMMAR_TEST_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        CITY_GRAMMAR_TEST_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        CITY_GRAMMAR_TEST_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)
# The tables of values that tests check Layouts against.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_TEST_TABLES="${CMAKE_CURRENT_SOURCE_DIR}/tables"
)
# The example Settlements, with their fingerprints and tables of measures.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_TEST_EXAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/examples"
)
# The test of the examples reads their settings with toml++. It takes only its headers, with the
# settings that the library compiles toml++ with (lib/CMakeLists.txt), and the implementation that
# the library compiles: linking the port's library as well would define it twice.
find_package(tomlplusplus CONFIG REQUIRED)
target_include_directories(
    city-grammar-tests SYSTEM PRIVATE
    $<TARGET_PROPERTY:tomlplusplus::tomlplusplus,INTERFACE_INCLUDE_DIRECTORIES>
)
set_source_files_properties(
    unit/Settlement/ExampleSettlementsTest.cpp
    PROPERTIES
        COMPILE_DEFINITIONS
            "TOML_HEADER_ONLY=0;TOML_EXCEPTIONS=0;TOML_ENABLE_FORMATTERS=0;TOML_MAX_NESTED_VALUES=32"
)
# The list of known mistakes of the 200 Settlements that every build checks.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_TEST_SETTLEMENTS="${CMAKE_CURRENT_SOURCE_DIR}/settlements"
)
# Where tests write the pictures they make, for people to look at.
target_compile_definitions(
    city-grammar-tests PRIVATE CITY_GRAMMAR_TEST_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}"
)
target_link_libraries(
    city-grammar-tests PRIVATE city-grammar-internal GTest::gtest GTest::gtest_main lodepng
)
city_grammar_compiler_settings(city-grammar-tests)
# Each test runs in a process of its own, except those of GrowLaterPhase, of GrowSurroundings, of
# LanesPhase, of ParallelStreets, of SettlementStatistics and of RiverStatistics: each of them
# shares Layouts that take most of their time to make, so one process runs its tests. The list of 200
# Settlements, and that of 240 with a river, run their eight checks in parts, each a test of its
# own, so CTest spreads them over all cores.
#
# The tests in `timedTests` have a limit in wall-clock time, 100 ms from a stop flag to the return.
# They run alone: most presets start all other tests at once, and then a process may wait longer
# than that for its turn on a core, however soon the library stops.
string(
    JOIN
    ":"
    timedTests
    EncodeSvg.StopsSoonFromAnotherThread
    GrowSurroundings.StopsSoonWhenTheFlagIsSetDuringATask
    MakeBuildings.StopsSoonWhenATaskSetsTheFlagAndLeavesTheLastResultUsable
    MakeGlb.StopsSoonWhenATaskSetsTheFlag
    MakeGround.StopsSoonFromAnotherThreadInASettlementOf2000MainBuildings
    MakeMap.StopsSoonFromAnotherThread
    MakePlan.StopsSoonFromAnotherThreadWithTheShapesItHasSoFar
    MakeSettlement.StopsInEveryStepSoonAfterTheFlagIsSet
    MakeSettlement.StopsSoonWhenTheFlagIsSetDuringATask
    MakeSurroundings.StopsSoonWhenATaskSetsTheFlag
    RasterisePlan.StopsSoonInTheWidestPicture
)
gtest_discover_tests(
    city-grammar-tests DISCOVERY_MODE PRE_TEST
    TEST_FILTER "-GrowLaterPhase.*:GrowSurroundings.*:MakeSurroundings.*:LanesPhase.*:ParallelStreets.*:SettlementStatistics.*:RiverStatistics.*:${timedTests}"
)
gtest_discover_tests(
    city-grammar-tests DISCOVERY_MODE PRE_TEST
    TEST_FILTER "${timedTests}"
    TEST_LIST city-grammar-timed-tests
    PROPERTIES RUN_SERIAL TRUE
)
add_test(NAME GrowLaterPhase COMMAND city-grammar-tests --gtest_filter=GrowLaterPhase.*)
add_test(NAME GrowSurroundings
         COMMAND city-grammar-tests
                 --gtest_filter=GrowSurroundings.*-GrowSurroundings.StopsSoonWhenTheFlagIsSetDuringATask)
add_test(NAME MakeSurroundings
         COMMAND city-grammar-tests
                 --gtest_filter=MakeSurroundings.*-MakeSurroundings.StopsSoonWhenATaskSetsTheFlag)
add_test(NAME LanesPhase COMMAND city-grammar-tests --gtest_filter=LanesPhase.*)
add_test(NAME ParallelStreets COMMAND city-grammar-tests --gtest_filter=ParallelStreets.*)
add_test(NAME SettlementStatistics COMMAND city-grammar-tests --gtest_filter=SettlementStatistics.*)
add_test(NAME RiverStatistics COMMAND city-grammar-tests --gtest_filter=RiverStatistics.*)

# What a host gets when memory runs out. fakes/FailingHeap.cpp replaces operator new, so these tests
# are a program of their own.
add_executable(
    city-grammar-memory-tests
    fakes/FailingHeap.cpp
    fakes/FailingHeap.hpp
    unit/CopySafeVariantTest.cpp
    unit/Export/NotEnoughMemoryTest.cpp
    unit/Growth/LinesVillages.hpp
    unit/Objects/GroundChecks.hpp
    unit/Settlement/HostSettlements.hpp
    unit/Surroundings/SurroundingsLayouts.hpp
)
target_include_directories(city-grammar-memory-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-memory-tests PRIVATE city-grammar-internal GTest::gtest_main)
city_grammar_compiler_settings(city-grammar-memory-tests)
# Clipper2 leaks what it holds in raw pointers when a block fails inside it: Clipper2Leaks.supp says
# where, and keeps LeakSanitizer to the blocks of our own code.
gtest_discover_tests(
    city-grammar-memory-tests DISCOVERY_MODE PRE_TEST
    PROPERTIES ENVIRONMENT "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/Clipper2Leaks.supp"
)

# Dependencies inside the library go one way, and the tool and the app use only public headers
# (ADR 0002).
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME dependencies
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_dependencies.py"
)
add_test(
    NAME dependencies.self-test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_dependencies.py" --self-test
)
# The prompt that has an AI agent write a Rule File is what the guide, its template and the Rule File
# of the Pre-industrial Era give.
add_test(
    NAME rule-file-prompt
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/make_rule_file_prompt.py" --check
)
add_test(
    NAME rule-file-prompt.self-test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/make_rule_file_prompt.py" --self-test
)
# GitHub runs the check of GLB files itself, because it needs the official glTF checker.
add_test(
    NAME glb-check.self-test
    COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tools/check_glb.py" --self-test
)

# Checks a GLB file or the XML of a Map that the command-line tool wrote, for its tests below:
# city-grammar-check-export <glb|xml> <file>.
add_executable(
    city-grammar-check-export tools/CheckExport.cpp unit/Export/GlbChecks.hpp unit/Export/Json.hpp
        unit/Export/XmlTree.hpp
)
target_include_directories(city-grammar-check-export PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
city_grammar_compiler_settings(city-grammar-check-export)

# The command-line tool, run as a program.
foreach(
    case
    version
    help
    no-arguments
    unknown-option
    generate-village
    generate-phase
    generate-example-3
    generate-example-4
    generate-gruenderzeit-start
    generate-broken-rules
    generate-out-of-range
    generate-bad-phase
    generate-plan-not-written
    generate-plan-gone
    generate-every-export
    generate-export-mistakes
    generate-export-over-input
    generate-export-not-made
    generate-no-private-names
    generate-save-open
    generate-open-mistakes
    generate-save-no-folder
    generate-lines-not-yet
    generate-river
    generate-bad-lines
    generate-preset
    generate-preset-mistakes
    generate-preset-save-open
    generate-surroundings
    presets
    rules
    rules-unknown
    check-accepts
    check-mistakes
    check-trial
    check-hints
    check-fails
    check-export-rejects
    umlaut-paths
)
    add_test(
        NAME cli.${case}
        COMMAND
            "${CMAKE_COMMAND}" -DTOOL=$<TARGET_FILE:city-grammar-cli> -DVERSION=${PROJECT_VERSION}
            -DCASE=${case} -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli
            -DCHECK_EXPORT=$<TARGET_FILE:city-grammar-check-export>
            -DRULES=${PROJECT_SOURCE_DIR}/rules -DTEST_RULES=${CMAKE_CURRENT_SOURCE_DIR}/rules -P
            "${CMAKE_CURRENT_SOURCE_DIR}/cli/CheckTool.cmake"
    )
endforeach()

# Writes the buildings of the tests side by side into one OBJ file, to look at by hand. Not a test:
# city-grammar-buildings-obj <file.obj>.
add_executable(
    city-grammar-buildings-obj tools/BuildingsObj.cpp tools/ObjWriter.hpp
        unit/Buildings/ExampleBuildings.hpp
)
target_include_directories(city-grammar-buildings-obj PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-buildings-obj PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-buildings-obj)

# Writes the flat areas and both trees of the tests side by side into one OBJ file, to look at by
# hand. Not a test: city-grammar-ground-obj <file.obj>.
add_executable(
    city-grammar-ground-obj tools/GroundObj.cpp tools/ObjWriter.hpp unit/Ground/ExampleAreas.hpp
)
target_include_directories(city-grammar-ground-obj PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-ground-obj PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-ground-obj)

# Writes the buildings of the tests side by side into one GLB file, to look at by hand, or with
# `large` a file as large as the largest real one, and says how long that took. Not a test:
# city-grammar-buildings-glb <file.glb> [large].
add_executable(city-grammar-buildings-glb tools/BuildingsGlb.cpp unit/Buildings/ExampleBuildings.hpp)
target_include_directories(city-grammar-buildings-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-buildings-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-buildings-glb)

# Writes the walls of the tests of facades into one GLB file, each in front of a plain wall, to look
# at by hand, and with `pictures` draws them from the front as PNG files. With `time`, it says how
# long 10,000 walls take. Not a test: city-grammar-facades-glb <file.glb> [pictures <beginning>]
# [time].
add_executable(
    city-grammar-facades-glb tools/FacadesGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        unit/Facades/ExampleWalls.hpp
)
target_include_directories(city-grammar-facades-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-facades-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-facades-glb)

# Writes a Map of the example Layout as an HTML file, in a style and on a paper, to look at in a
# browser or print. Not a test: city-grammar-map <file.html> <coloured|black-plan|by-era>
# <A4|A3|A2|A1|A0> [full].
add_executable(
    city-grammar-map tools/MapHtml.cpp unit/Export/ExampleMaps.hpp unit/Layout/ExampleLayout.hpp
)
target_include_directories(city-grammar-map PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-map PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-map)

# Writes the buildings of the tests of whole buildings into one GLB file, each made whole, to look
# at by hand, and with `pictures` draws them from the front and the side as PNG files. With `time`,
# it says how long 10,000 tenements take, each made whole. Not a test:
# city-grammar-whole-buildings-glb <file.glb> [pictures <beginning>] [time].
add_executable(
    city-grammar-whole-buildings-glb tools/WholeBuildingsGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        unit/Facades/WholeBuildings.hpp
        unit/Facades/ExampleWalls.hpp unit/Buildings/ExampleBuildings.hpp
)
target_include_directories(city-grammar-whole-buildings-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-whole-buildings-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-whole-buildings-glb)

# Writes a whole Layout into one GLB file: the ground, the walls on open land, the trees and the
# buildings of one of the four Settlements, or of a bent net of another District Kind, to look at by
# hand, or a village with a river and a railway. With `pictures` it draws them from above and from a
# street as PNG files, and the river and the railway where they are crossed, and with `stats` it says
# how many triangles the ground, the walls, the river and the railway have and how long they take.
# Not a test: city-grammar-ground-of-layout-glb <file.glb> [<settlement>] [pictures <beginning>]
# [stats].
add_executable(
    city-grammar-ground-of-layout-glb tools/GroundOfLayoutGlb.cpp tools/FacadeTools.hpp
        tools/LayoutTools.hpp unit/SpaceVectors.hpp unit/Objects/GroundLayouts.hpp
        unit/Objects/WholeDistricts.hpp unit/Blocks/BentNet.hpp unit/Growth/LinesVillages.hpp
        unit/Objects/LinesLayouts.hpp unit/Objects/CornerLandLayouts.hpp
        unit/Placement/StationLayouts.hpp
)
target_include_directories(city-grammar-ground-of-layout-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-ground-of-layout-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-ground-of-layout-glb)

# Writes the ground of a Borough made by hand with its Surroundings into one GLB file, as
# MakeGroundObjects and SettlementScene make them, so that tools/check_glb.py runs the official glTF
# checker over the object `surroundings_01`. With `pictures` it draws the ground from above, and the
# Plan without and with the Surroundings, as PNG files. Not a test:
# city-grammar-surroundings-glb <file.glb> [pictures <beginning>].
add_executable(
    city-grammar-surroundings-glb tools/SurroundingsGlb.cpp tools/FacadeTools.hpp
        tools/LayoutTools.hpp unit/SpaceVectors.hpp unit/Surroundings/SurroundingsLayouts.hpp
)
target_include_directories(city-grammar-surroundings-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-surroundings-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-surroundings-glb)

# Writes a village of 60 into one GLB file by the public function MakeGlb alone, so that
# tools/check_glb.py runs the official glTF checker over what MakeGlb writes. With `stats` it says
# for a grown_town of 200 and a village of 350 how large the file is in each detail, how many triangles it has, how long
# it takes and how soon it stops, and with `pictures` it draws the village and the town from above as
# PNG files. Not a test: city-grammar-settlement-glb <file.glb> [stats] [pictures <beginning>].
add_executable(
    city-grammar-settlement-glb tools/SettlementGlb.cpp tools/FacadeTools.hpp tools/LayoutTools.hpp
        unit/SpaceVectors.hpp unit/Export/GlbChecks.hpp unit/Export/Json.hpp
)
target_include_directories(city-grammar-settlement-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-settlement-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-settlement-glb)

# Writes the buildings of a whole District of a Rule File that ships into one GLB file, each Main
# Building with what belongs to it as one object, over its streets and Blocks, to look at by hand.
# With `pictures` it draws the District from above and from a street as PNG files, and with `stats`
# it says how many objects and triangles each level has and how long they take. Not a test:
# city-grammar-district-glb <file.glb> [<district kind>] [pictures <beginning>] [stats].
add_executable(
    city-grammar-district-glb tools/DistrictGlb.cpp tools/FacadeTools.hpp tools/LayoutTools.hpp
        unit/SpaceVectors.hpp unit/Objects/WholeDistricts.hpp unit/Blocks/BentNet.hpp
)
target_include_directories(city-grammar-district-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-district-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-district-glb)

# Writes the churches of the tests, each with each top, and a town hall with its turret into one
# GLB file, to look at by hand, and with `pictures` draws them from the front and the side as PNG
# files. Not a test: city-grammar-churches-glb <file.glb> [pictures <beginning>].
add_executable(
    city-grammar-churches-glb tools/ChurchesGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        unit/Facades/ExampleChurches.hpp unit/Facades/ExampleWalls.hpp
)
target_include_directories(city-grammar-churches-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-churches-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-churches-glb)

# Runs the eight checks over the 2,000 Settlements of the nightly run, .github/workflows/nightly.yml,
# and says which of them fail that weren't known to. The top of SettlementChecks.cpp has its options.
# Not a test.
add_executable(
    city-grammar-settlement-checks
    tools/SettlementChecks.cpp unit/Settlement/NightlyList.hpp unit/Settlement/SettlementList.hpp
    unit/Layout/StoreysTable.hpp fakes/RecordingLogSink.hpp
)
target_include_directories(city-grammar-settlement-checks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(
    city-grammar-settlement-checks
    PRIVATE
        CITY_GRAMMAR_TEST_TABLES="${CMAKE_CURRENT_SOURCE_DIR}/tables"
        CITY_GRAMMAR_TEST_SETTLEMENTS="${CMAKE_CURRENT_SOURCE_DIR}/settlements"
)
target_link_libraries(city-grammar-settlement-checks PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-settlement-checks)

# Says how long Placement takes on one thread for 5,000 random Lots and Blocks of each of the four
# Rule Files of the Eras. Not a test: city-grammar-placement-speed.
add_executable(
    city-grammar-placement-speed speed/PlacementSpeed.cpp unit/Placement/RandomLots.hpp
)
target_include_directories(city-grammar-placement-speed PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(
    city-grammar-placement-speed PRIVATE CITY_GRAMMAR_TEST_RULES="${CMAKE_CURRENT_SOURCE_DIR}/rules"
)
target_link_libraries(city-grammar-placement-speed PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-placement-speed)

# Says how long one call of FindWhatIsHere takes on a Layout of 5,000 Main Buildings. Not a test:
# city-grammar-what-is-here-speed.
add_executable(
    city-grammar-what-is-here-speed speed/WhatIsHereSpeed.cpp unit/Blocks/BentNet.hpp
        unit/Layout/EraNets.hpp
)
target_include_directories(city-grammar-what-is-here-speed PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-what-is-here-speed PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-what-is-here-speed)

# Says how long each export of the Plan takes for the largest Settlement of one Phase, and how long
# it takes at most from setting the flag `stop` until it returns. Not a test:
# city-grammar-export-speed.
add_executable(city-grammar-export-speed speed/ExportSpeed.cpp)
target_link_libraries(city-grammar-export-speed PRIVATE city-grammar)
city_grammar_compiler_settings(city-grammar-export-speed)

# Writes the buildings of the tests of eaves, plinths and floors that are set back into one GLB
# file, whole, to look at by hand, and with `pictures` draws them from the front and the side as PNG
# files. With `time`, it says how long the additions of 10,000 houses take. Not a test:
# city-grammar-additions-glb <file.glb> [pictures <beginning>] [time].
add_executable(
    city-grammar-additions-glb tools/AdditionsGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        unit/Facades/ExampleAdditions.hpp unit/Facades/ExampleWalls.hpp
)
target_include_directories(city-grammar-additions-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-additions-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-additions-glb)

# Writes the buildings of villages and old town centres, as the Rule File of the Pre-industrial Era
# that ships says they look, into one GLB file, to look at by hand, and with `pictures` draws them
# from the street and from the courtyard as PNG files. Not a test:
# city-grammar-old-houses-glb <file.glb> [pictures <beginning>].
add_executable(
    city-grammar-old-houses-glb tools/OldHousesGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        tools/BuildingRows.hpp
        unit/Facades/PreIndustrialBuildings.hpp unit/Facades/EraBuildings.hpp
        unit/Facades/ShippedBuildings.hpp
        unit/Facades/WholeBuildings.hpp
        unit/Facades/ExampleChurches.hpp unit/Buildings/ExampleBuildings.hpp
)
target_include_directories(city-grammar-old-houses-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-old-houses-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-old-houses-glb)

# Writes the buildings of the Gründerzeit, as the Rule File that ships says they look, into one GLB
# file, to look at by hand, and with `pictures` draws them from the street and from the courtyard as
# PNG files. Not a test: city-grammar-gruenderzeit-houses-glb <file.glb> [pictures <beginning>].
add_executable(
    city-grammar-gruenderzeit-houses-glb tools/GruenderzeitHousesGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        tools/BuildingRows.hpp unit/Facades/GruenderzeitBuildings.hpp
        unit/Facades/EraBuildings.hpp unit/Facades/ShippedBuildings.hpp
        unit/Facades/WholeBuildings.hpp unit/Facades/ExampleChurches.hpp
        unit/Buildings/ExampleBuildings.hpp
)
target_include_directories(city-grammar-gruenderzeit-houses-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-gruenderzeit-houses-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-gruenderzeit-houses-glb)

# Writes the buildings of apartment estates, the inner city and the village edge, as the Rule File
# of the Contemporary Era that ships says they look, into one GLB file, to look at by hand, and with
# `pictures` draws them from the street and from the courtyard as PNG files. Not a test:
# city-grammar-contemporary-houses-glb <file.glb> [pictures <beginning>].
add_executable(
    city-grammar-contemporary-houses-glb tools/ContemporaryHousesGlb.cpp tools/FacadeTools.hpp unit/SpaceVectors.hpp
        tools/BuildingRows.hpp unit/Facades/ContemporaryBuildings.hpp
        unit/Facades/ShippedBuildings.hpp unit/Buildings/ExampleBuildings.hpp
)
target_include_directories(city-grammar-contemporary-houses-glb PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(city-grammar-contemporary-houses-glb PRIVATE city-grammar-internal)
city_grammar_compiler_settings(city-grammar-contemporary-houses-glb)
