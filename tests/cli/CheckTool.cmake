# Runs the command-line tool once and checks what it prints and how it exits. CTest calls it as
#
#   cmake -DTOOL=<program> -DVERSION=<version> -DCASE=<case> -DWORK_DIR=<folder>
#         -DCHECK_EXPORT=<program> -DRULES=<rules/> -DTEST_RULES=<tests/rules/> -P CheckTool.cmake
#
# with CASE one of version, help, no-arguments, unknown-option; the cases of the command generate:
# generate-village, generate-phase, generate-example-3, generate-example-4,
# generate-gruenderzeit-start, generate-broken-rules, generate-out-of-range,
# generate-bad-phase, generate-plan-not-written, generate-plan-gone, generate-every-export,
# generate-export-mistakes, generate-export-over-input, generate-export-not-made,
# generate-no-private-names, generate-save-open, generate-open-mistakes, generate-save-no-folder,
# generate-lines-not-yet, generate-river, generate-bad-lines, generate-preset,
# generate-preset-mistakes, generate-preset-save-open and generate-surroundings; presets, of the command presets; those of
# the command rules: rules and rules-unknown; those of the command check: check-accepts,
# check-mistakes, check-trial, check-hints and check-fails; check-export-rejects, for the program
# that checks the exports; and umlaut-paths.
# WORK_DIR is a folder for the files the cases write; each case empties its own folder in it first.
# CHECK_EXPORT is the program city-grammar-check-export, which checks a GLB file and the XML of a
# Map. RULES is the folder of the Rule Files that ship, TEST_RULES that of the tests' own. CTest
# alone cannot tell stdout from stderr, which most cases need.

# Writes `text` into the file `path` with line feeds as line ends. file(WRITE) would write them as
# carriage returns and line feeds on Windows, and the tool keeps a Rule File's own line ends.
function(write_text path text)
    file(CONFIGURE OUTPUT "${path}" CONTENT "${text}" @ONLY NEWLINE_STYLE LF)
endfunction()

# Runs the tool. It prints UTF-8, which CMake would otherwise read in the code page of the console
# on Windows.
function(run_tool)
    execute_process(
        COMMAND "${TOOL}" ${ARGN}
        RESULT_VARIABLE exitCode
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        ENCODING UTF-8
    )
    set(exitCode "${exitCode}" PARENT_SCOPE)
    set(out "${out}" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

function(fail message)
    message(FATAL_ERROR "${message}\nexit code: ${exitCode}\nstdout:\n${out}\nstderr:\n${err}")
endfunction()

function(check_help)
    if(NOT exitCode STREQUAL "0")
        fail("Help has to exit with 0.")
    endif()
    if(NOT err STREQUAL "")
        fail("Help prints nothing to stderr.")
    endif()
    string(FIND "${out}" "Generates Settlements from rules that differ by Era." found)
    if(found EQUAL -1)
        fail("Help says in one sentence what the tool does.")
    endif()
    foreach(option --help --version)
        string(FIND "${out}" "${option}" found)
        if(found EQUAL -1)
            fail("Help names the option ${option}.")
        endif()
    endforeach()
endfunction()

# Runs the tool like run_tool, but through a shell that reads `line`, the rest of its command line:
# PowerShell on Windows, and sh elsewhere.
function(run_in_shell line)
    if(CMAKE_HOST_WIN32)
        set(shell powershell -NoProfile -NonInteractive -Command)
        set(command "& '${TOOL}' ${line}; exit $LASTEXITCODE")
    else()
        set(shell sh -c)
        set(command "'${TOOL}' ${line}")
    endif()
    execute_process(
        COMMAND ${shell} "${command}"
        RESULT_VARIABLE exitCode
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
        ENCODING UTF-8
    )
    set(exitCode "${exitCode}" PARENT_SCOPE)
    set(out "${out}" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

# Runs the tool like run_tool, but writes what it prints on stdout into the file `outFile`, byte for
# byte.
function(run_tool_into outFile)
    execute_process(
        COMMAND "${TOOL}" ${ARGN}
        RESULT_VARIABLE exitCode
        OUTPUT_FILE "${outFile}"
        ERROR_VARIABLE err
        ENCODING UTF-8
    )
    set(exitCode "${exitCode}" PARENT_SCOPE)
    set(out "(in ${outFile})" PARENT_SCOPE)
    set(err "${err}" PARENT_SCOPE)
endfunction()

# Fails unless the files `a` and `b` hold the same bytes.
function(expect_same_bytes a b why)
    file(SHA256 "${a}" hashA)
    file(SHA256 "${b}" hashB)
    if(NOT hashA STREQUAL hashB)
        fail("${why}\n${a} and ${b} differ.")
    endif()
endfunction()

# Sets `outVar` to `text` with its first `from` replaced by `to`, and `lineVar` to the line that
# `from` starts on, counted from 1. Fails when `text` lacks it.
function(replace_first text from to outVar lineVar)
    string(FIND "${text}" "${from}" at)
    if(at EQUAL -1)
        fail("The text lacks '${from}'.")
    endif()
    string(SUBSTRING "${text}" 0 ${at} before)
    string(LENGTH "${from}" length)
    math(EXPR afterStart "${at} + ${length}")
    string(SUBSTRING "${text}" ${afterStart} -1 after)
    string(REGEX MATCHALL "\n" lineEnds "${before}")
    list(LENGTH lineEnds lineCount)
    math(EXPR line "${lineCount} + 1")
    set(${outVar} "${before}${to}${after}" PARENT_SCOPE)
    set(${lineVar} ${line} PARENT_SCOPE)
endfunction()

# Fails unless the tool printed nothing to stderr; printed first one line that says that a
# Settlement can be made with the Rule File, then a line for each of the six Settlements it tries it
# out on, and at the end how many of them passed; and exited with 0 when all six passed and with 1
# when one didn't.
function(expect_checked)
    if(NOT err STREQUAL "")
        fail("check prints nothing to stderr for a Rule File without a mistake.")
    endif()
    set(line "A Settlement can be made with it: the Era [^\n]+, with the District Kinds? [^\n]+")
    if(NOT out MATCHES "^${line}\\.\n")
        fail("check prints first one line with the Era and its District Kinds.")
    endif()
    string(REGEX MATCHALL "\nSettlement [1-6] of 6, [^\n]+: --seed [1-6] --phase " settlements
                          "${out}"
    )
    list(LENGTH settlements count)
    if(NOT count EQUAL 6)
        fail("check prints a line with the options of generate for each of six Settlements.")
    endif()
    if(NOT out MATCHES "\n([0-6]) of the 6 Settlements passed\\.\n$")
        fail("check ends with how many of the six Settlements passed.")
    endif()
    if(CMAKE_MATCH_1 EQUAL 6 AND NOT exitCode STREQUAL "0")
        fail("check exits with 0 when all six Settlements pass.")
    endif()
    if(NOT CMAKE_MATCH_1 EQUAL 6 AND NOT exitCode STREQUAL "1")
        fail("check exits with 1 when a Settlement fails.")
    endif()
endfunction()

# Fails unless `text` holds `part`.
function(expect_in text part why)
    string(FIND "${text}" "${part}" found)
    if(found EQUAL -1)
        fail("${why}")
    endif()
endfunction()

# Fails unless the tool exited with 1, printed nothing to stdout and printed `part` on stderr.
function(expect_mistake part why)
    if(NOT exitCode STREQUAL "1")
        fail("A mistake exits with 1.")
    endif()
    if(NOT out STREQUAL "")
        fail("A mistake prints nothing to stdout.")
    endif()
    expect_in("${err}" "${part}" "${why}")
endfunction()

# Fails unless the folder of the case is empty: `who` wrote no file.
function(expect_no_files who)
    file(GLOB_RECURSE left LIST_DIRECTORIES true "${caseDir}/*")
    if(left)
        fail("${who} writes no file, but there is ${left}")
    endif()
endfunction()

# Fails unless the tool exited with 0, printed nothing to stderr, or at most warnings when WARNINGS
# follows `rows`, and printed a table of as many Phases as `rows` has, each row reading like the
# regular expression of its place in `rows`: the Era, the District Kinds, the Rank, and the Main
# Buildings asked and made.
function(expect_phases rows)
    if(ARGN STREQUAL "WARNINGS")
        if(NOT err MATCHES "^(city-grammar: warning: [^\n]*\n)*$")
            fail("generate prints at most warnings on stderr when it makes the Settlement.")
        endif()
    elseif(NOT err STREQUAL "")
        fail("generate prints nothing to stderr when all goes well.")
    endif()
    if(NOT exitCode STREQUAL "0")
        fail("generate exits with 0 when it makes the Settlement.")
    endif()
    set(table "^Phase +Era +District Kinds +Rank +Asked +Made\n")
    set(number 0)
    foreach(row IN LISTS rows)
        math(EXPR number "${number} + 1")
        string(APPEND table " +${number} +${row} *\n")
    endforeach()
    if(NOT out MATCHES "${table}$")
        fail("generate prints a table of ${number} Phases, with rows matching\n${rows}")
    endif()
endfunction()

# Fails unless the PNG file `plan` is written and is a PNG.
function(expect_png plan)
    if(NOT EXISTS "${plan}")
        fail("--png ${plan} writes the Plan.")
    endif()
    file(READ "${plan}" signature LIMIT 8 HEX)
    if(NOT signature STREQUAL "89504e470d0a1a0a")
        fail("${plan} is a PNG file.")
    endif()
endfunction()

set(caseDir "${WORK_DIR}/${CASE}")
file(REMOVE_RECURSE "${caseDir}")
file(MAKE_DIRECTORY "${caseDir}")
# The settings of the village that the cases save and open.
set(village --era Pre-industrial --main-buildings 60 --seed 2)
# The District Kinds of a Gründerzeit Phase in the table: those of its Rule File, separated by
# commas.
set(gruenderzeitKinds "(tenements|rows|villas)(, (tenements|rows|villas))*")

if(CASE STREQUAL "version")
    run_tool(--version)
    if(NOT exitCode STREQUAL "0")
        fail("--version has to exit with 0.")
    endif()
    if(NOT out STREQUAL "city-grammar ${VERSION}\n")
        fail("--version prints 'city-grammar ${VERSION}'.")
    endif()
elseif(CASE STREQUAL "help")
    run_tool(--help)
    check_help()
elseif(CASE STREQUAL "no-arguments")
    run_tool(--help)
    set(help "${out}")
    run_tool()
    check_help()
    if(NOT out STREQUAL help)
        fail("Without arguments the tool prints the same as --help:\n${help}")
    endif()
elseif(CASE STREQUAL "unknown-option")
    run_tool(--no-such-option)
    if(NOT exitCode STREQUAL "1")
        fail("An unknown option exits with 1.")
    endif()
    if(NOT out STREQUAL "")
        fail("An unknown option prints nothing to stdout.")
    endif()
    string(FIND "${err}" "--no-such-option" found)
    if(found EQUAL -1)
        fail("The error on stderr names the unknown option.")
    endif()
elseif(CASE STREQUAL "generate-village")
    foreach(ending png svg)
        set(plan "${caseDir}/village.${ending}")
        run_tool(generate --era Pre-industrial --main-buildings 150 --seed 1 --${ending} "${plan}")
        # The number made depends on the rules, so only its form is checked.
        expect_phases("Pre-industrial +village +village +150 +[1-9][0-9]*")
        if(NOT EXISTS "${plan}")
            fail("--${ending} ${plan} writes the Plan.")
        endif()
        file(SIZE "${plan}" size)
        if(size LESS 1000)
            fail("The Plan ${plan} has only ${size} bytes.")
        endif()
    endforeach()
    file(READ "${caseDir}/village.png" signature LIMIT 8 HEX)
    if(NOT signature STREQUAL "89504e470d0a1a0a")
        fail("village.png is a PNG file.")
    endif()
    # kDefaultPlanSidePx along the longer side: the PNG's width and height, in its IHDR chunk.
    file(READ "${caseDir}/village.png" size OFFSET 16 LIMIT 8 HEX)
    if(NOT size MATCHES "^(00001000........|........00001000)$")
        fail("The PNG's longer side has 4096 pixels, not as in ${size}.")
    endif()
    file(READ "${caseDir}/village.svg" start LIMIT 300)
    expect_in("${start}" "<svg " "village.svg is an SVG file.")
    expect_in("${start}" "width=\"" "village.svg has a width.")
    # kDefaultPlanSidePx along the longer side.
    if(NOT start MATCHES "(width|height)=\"4096\"")
        fail("The SVG's longer side has 4096 pixels:\n${start}")
    endif()
elseif(CASE STREQUAL "generate-phase")
    run_tool(generate --phase "Pre-industrial:130:grown_town:small_town" --seed 3)
    expect_phases("Pre-industrial +grown_town +small_town +130 +[1-9][0-9]*")
    run_tool(generate --phase "Pre-industrial:130:planned_town:middle_sized_town" --seed 3)
    expect_phases("Pre-industrial +planned_town +middle_sized_town +130 +[1-9][0-9]*")
    # An empty District Kind leaves it to the Rule File.
    run_tool(generate --phase "Pre-industrial:30::village" --seed 3)
    expect_phases("Pre-industrial +village +village +30 +[1-9][0-9]*")
    # The library makes the same old town centre as a Borough: the Borough rule raises the Rank
    # only of a later Phase.
    run_tool(generate --phase "Pre-industrial:130:grown_town:small_town" --seed 3 --borough)
    expect_phases("Pre-industrial +grown_town +small_town +130 +[1-9][0-9]*")
    # Each --phase is a Phase of its own: the library sees the second, and refuses a village as it.
    run_tool(generate --phase "Pre-industrial:30" --phase "Pre-industrial:60" --seed 1)
    expect_mistake("phases[1]" "The second --phase is the Settlement's second Phase.")
    run_tool(generate --phase "Pre-industrial:130:no_such_kind")
    expect_mistake("no_such_kind" "An unknown District Kind is named in the message.")
elseif(CASE STREQUAL "generate-example-3")
    # An old town centre with a Gründerzeit Phase round it: the Preset Small town.
    set(plan "${caseDir}/example-3.png")
    run_tool(generate --seed 1 --phase "Pre-industrial:130:grown_town:small_town" --phase
             Gründerzeit:900 --png "${plan}"
    )
    expect_phases(
        "Pre-industrial +grown_town +small_town +130 +[1-9][0-9]*;Gründerzeit +${gruenderzeitKinds} +small_town +900 +[1-9][0-9]*"
    )
    expect_png("${plan}")
elseif(CASE STREQUAL "generate-example-4")
    # A planned town with five Gründerzeit Phases round it, each grown round the ones before: the
    # Preset Planned town.
    set(plan "${caseDir}/example-4.png")
    set(rows "Pre-industrial +planned_town +small_town +130 +[1-9][0-9]*")
    set(later)
    foreach(index RANGE 1 5)
        list(APPEND later --phase Gründerzeit:140)
        list(APPEND rows "Gründerzeit +${gruenderzeitKinds} +small_town +140 +[1-9][0-9]*")
    endforeach()
    run_tool(generate --seed 1 --phase "Pre-industrial:130:planned_town:small_town" ${later} --png
             "${plan}"
    )
    # The Amenity court of each Gründerzeit Phase may find no room, and the tool warns of it.
    expect_phases("${rows}" WARNINGS)
    expect_png("${plan}")
elseif(CASE STREQUAL "generate-gruenderzeit-start")
    # A Settlement whose first Phase is of the Gründerzeit, round a square at the Centre.
    set(plan "${caseDir}/gruenderzeit.png")
    run_tool(generate --seed 1 --phase Gründerzeit:150 --png "${plan}")
    expect_phases("Gründerzeit +${gruenderzeitKinds} +village +150 +[1-9][0-9]*")
    expect_png("${plan}")
elseif(CASE STREQUAL "generate-broken-rules")
    # The built-in Rule File with a mistake on line 3.
    set(rules "${caseDir}/broken.toml")
    write_text("${rules}" "format = 1\nera = \"Pre-industrial\"\nthis is no TOML\n")
    run_tool(generate --rules "${rules}" --era Pre-industrial --main-buildings 150)
    expect_mistake("${rules}:3:" "The message names the Rule File and the line of its mistake.")
    run_tool(generate --rules "${caseDir}/missing.toml" --era Pre-industrial --main-buildings 150)
    expect_mistake("missing.toml" "A Rule File that can't be read is named in the message.")
    # An empty file can be read, and is a Rule File with mistakes.
    set(empty "${caseDir}/empty.toml")
    write_text("${empty}" "")
    run_tool(generate --rules "${empty}" --era Pre-industrial --main-buildings 150)
    expect_mistake("${empty}:1:" "An empty Rule File is named with the line of its mistake.")
    # A Rule File that can be read but isn't complete: a District Kind without `storeys`, at its
    # name, as check names it.
    file(READ "${TEST_RULES}/fifties.toml" fifties)
    replace_first("${fifties}" "storeys = 3\n" "" text ignored)
    replace_first("${text}" "[housing]" "[housing]" text line)
    set(incomplete "${caseDir}/incomplete.toml")
    write_text("${incomplete}" "${text}")
    run_tool(generate --rules "${incomplete}" --era 1950s --main-buildings 100)
    expect_mistake("${incomplete}:${line}:2: housing.placement.storeys: "
                   "An incomplete Rule File is named with the line of what is missing."
    )
elseif(CASE STREQUAL "generate-out-of-range")
    run_tool(generate --era Pre-industrial --main-buildings 5)
    expect_mistake("5 Main Buildings" "The message says which setting is out of range.")
    run_tool(generate --era Nowhere --main-buildings 150)
    expect_mistake("Nowhere" "An Era without a Rule File is named in the message.")
    run_tool(generate --seed 1)
    expect_mistake("--era" "Without a Phase, the message says how to give one.")
elseif(CASE STREQUAL "generate-bad-phase")
    run_tool(generate --phase "Pre-industrial:130:grown_town:town")
    expect_mistake("\"town\" is not a Rank" "An unknown Rank is named in the message.")
    run_tool(generate --phase "Pre-industrial:many")
    expect_mistake("\"many\" is not a whole number" "The message says which part is wrong.")
    run_tool(generate --phase "Pre-industrial")
    expect_mistake("Era:Main Buildings" "The message says how a Phase is written.")
    run_tool(generate --phase "Pre-industrial:150" --era Pre-industrial)
    expect_mistake("--era" "--phase and --era together are a mistake that names them.")
    # Mistakes that CLI11 finds exit with 1 too.
    run_tool(generate --era Pre-industrial --main-buildings many)
    expect_mistake("--main-buildings" "A --main-buildings that is no number is named.")
    run_tool(generate --era Pre-industrial --main-buildings 150 --seed -1)
    expect_mistake("--seed" "A negative --seed is named.")
elseif(CASE STREQUAL "generate-plan-not-written")
    set(plan "${caseDir}/no-such-folder/village.png")
    run_tool(generate --era Pre-industrial --main-buildings 20 --png "${plan}")
    if(NOT exitCode STREQUAL "1")
        fail("A Plan that can't be written exits with 1.")
    endif()
    expect_in("${err}" "${plan}" "The message names the Plan that can't be written.")
    # The Settlement is made before its Plan, so its table is there.
    expect_in("${out}" "Pre-industrial" "The table of the Phases comes before the Plan.")
elseif(CASE STREQUAL "generate-plan-gone")
    set(plan "${caseDir}/village.png")
    run_tool(generate --era Pre-industrial --main-buildings 150 --plan "${plan}")
    expect_mistake("--plan is gone" "--plan says that it is gone.")
    expect_in("${err}" "--png" "The message names --png.")
    expect_in("${err}" "--svg" "The message names --svg.")
    expect_no_files("--plan")
elseif(CASE STREQUAL "generate-every-export")
    # The option says what a file is, whatever the ending of its name.
    set(svg "${caseDir}/drawing.txt")
    set(png "${caseDir}/picture")
    set(map "${caseDir}/sheet.xml")
    set(glb "${caseDir}/model.bin")
    run_tool(
        generate --era Pre-industrial --main-buildings 60 --seed 12345 --svg "${svg}" --png
        "${png}" --map "${map}" --glb "${glb}" --style by_era --no-scale-bar --title "Old Town"
        --paper A4 --detail walls_and_roofs
    )
    expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
    foreach(file "${svg}" "${png}" "${map}" "${glb}")
        if(NOT EXISTS "${file}")
            fail("generate writes ${file}.")
        endif()
    endforeach()
    # The SVG, with the seed among its origin values, in the colours of the Eras and without a
    # scale bar.
    file(READ "${svg}" svgText)
    expect_in("${svgText}" "<svg " "--svg writes an SVG.")
    expect_in("${svgText}" "<value name=\"Seed\">12345</value>" "The SVG holds the seed.")
    if(svgText MATCHES "id=\"scale-bar\"")
        fail("--no-scale-bar leaves the scale bar out of the SVG.")
    endif()
    if(svgText MATCHES "#8c3f2f")
        fail("--style by_era draws no building in the colour of the coloured style.")
    endif()
    # The PNG, with the seed in an iTXt chunk: the keyword Seed, its zero byte, no compression, no
    # language and no translated keyword, then the value.
    file(READ "${png}" pngHex HEX)
    string(SUBSTRING "${pngHex}" 0 16 signature)
    if(NOT signature STREQUAL "89504e470d0a1a0a")
        fail("--png writes a PNG.")
    endif()
    string(FIND "${pngHex}" "695458745365656400000000003132333435" at)
    math(EXPR odd "${at} % 2")
    if(at EQUAL -1 OR odd)
        fail("The PNG holds the seed in an iTXt chunk.")
    endif()
    # The Map, well-formed XML, with its title, paper and seed.
    execute_process(COMMAND "${CHECK_EXPORT}" xml "${map}" RESULT_VARIABLE xmlResult
                    ERROR_VARIABLE xmlErr)
    if(NOT xmlResult STREQUAL "0")
        fail("The Map is well-formed XML:\n${xmlErr}")
    endif()
    file(READ "${map}" mapText)
    expect_in("${mapText}" "<title>Old Town</title>" "The Map has the title of --title.")
    expect_in("${mapText}" " on A4<" "The Map is laid out on the paper of --paper.")
    expect_in("${mapText}" "Seed: 12345" "The Map holds the seed.")
    # The GLB file, which passes the library's checks.
    execute_process(COMMAND "${CHECK_EXPORT}" glb "${glb}" RESULT_VARIABLE glbResult
                    ERROR_VARIABLE glbErr)
    if(NOT glbResult STREQUAL "0")
        fail("The GLB file passes the checks of GlbChecks.hpp:\n${glbErr}")
    endif()
    file(READ "${glb}" glbMagic LIMIT 4 HEX)
    # glTF
    if(NOT glbMagic STREQUAL "676c5446")
        fail("--glb writes a GLB file.")
    endif()
    file(STRINGS "${glb}" glbSeed REGEX "\"Seed\":\"12345\"")
    if(NOT glbSeed)
        fail("The GLB file holds the seed.")
    endif()
elseif(CASE STREQUAL "generate-export-mistakes")
    set(village150 --era Pre-industrial --main-buildings 150)
    set(png "${caseDir}/village.png")
    # An option without the file it is for names the file's option.
    run_tool(generate ${village150} --style black_plan)
    expect_mistake("--style is for the Plan and the Map, but --svg, --png or --map is missing."
                   "--style without a file names the options it is for."
    )
    run_tool(generate ${village150} --no-scale-bar --map "${caseDir}/village.html")
    expect_mistake("--no-scale-bar is for the Plan, but --svg or --png is missing."
                   "--no-scale-bar without a Plan names --svg and --png."
    )
    run_tool(generate ${village150} --title "Old Town" --png "${png}")
    expect_mistake("--title is for the Map, but --map is missing." "--title names --map.")
    run_tool(generate ${village150} --paper A3)
    expect_mistake("--paper is for the Map, but --map is missing." "--paper names --map.")
    run_tool(generate ${village150} --detail full --png "${png}")
    expect_mistake("--detail is for the GLB file, but --glb is missing." "--detail names --glb.")
    # A word that doesn't exist, and those that do.
    run_tool(generate ${village150} --style sepia --png "${png}")
    expect_mistake(
        "--style \"sepia\": there is no such style. The styles are coloured, black_plan and by_era."
        "An unknown style is named, with the styles there are."
    )
    run_tool(generate ${village150} --paper Letter --map "${caseDir}/village.html")
    expect_mistake(
        "--paper \"Letter\": there is no such paper. The papers are A4, A3, A2, A1 and A0."
        "An unknown paper is named, with the papers there are."
    )
    run_tool(generate ${village150} --detail most --glb "${caseDir}/village.glb")
    expect_mistake(
        "--detail \"most\": there is no such detail. The details are simpler, walls_and_roofs and full."
        "An unknown detail is named, with the details there are."
    )
    # Two exports into the same file, also when it is spelt in two ways.
    run_tool(generate ${village150} --png "${png}" --svg "${png}")
    expect_mistake("--svg \"${png}\" and --png \"${png}\" are the same file"
                   "Two exports into the same file name both options."
    )
    run_tool(generate ${village150} --map "${caseDir}/a.html" --glb "${caseDir}/./a.html")
    expect_mistake("are the same file" "The same file spelt in two ways is the same file.")
    run_tool(generate ${village150} --save "${caseDir}/a.html" --map "${caseDir}/a.html")
    expect_mistake("are the same file" "An export can't go into the Settlement File.")
    # expect_mistake has found stdout empty, so no Settlement was made, and no file is written.
    expect_no_files("A mistake in the exports")
    # Windows tells no capitals from small letters in a file name, and Linux does.
    if(CMAKE_HOST_WIN32)
        run_tool(generate ${village150} --png "${caseDir}/Same.png" --svg "${caseDir}/same.png")
        expect_mistake("are the same file" "On Windows, Same.png and same.png are the same file.")
        run_tool(generate ${village150} --png "${caseDir}/Größe-Ä.png" --svg "${caseDir}/GRÖßE-ä.png")
        expect_mistake("are the same file" "On Windows, that holds for Ä and ä too.")
        expect_no_files("A mistake in the exports")
    else()
        run_tool(generate ${village} --png "${caseDir}/Same.png" --svg "${caseDir}/same.png")
        expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
        foreach(file "${caseDir}/Same.png" "${caseDir}/same.png")
            if(NOT EXISTS "${file}")
                fail("On Linux, Same.png and same.png are two files, and generate writes ${file}.")
            endif()
        endforeach()
    endif()
elseif(CASE STREQUAL "generate-export-over-input")
    # A file that the tool reads is never replaced by one that it writes.
    set(rules "${caseDir}/my_rules.toml")
    set(saved "${caseDir}/village.citygrammar")
    configure_file("${RULES}/pre_industrial.toml" "${rules}" COPYONLY)
    run_tool(generate ${village} --rules "${rules}" --save "${saved}")
    expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
    file(SHA256 "${rules}" rulesBefore)
    file(SHA256 "${saved}" savedBefore)
    foreach(option svg png map glb save)
        run_tool(generate ${village} --rules "${rules}" --${option} "${caseDir}/./my_rules.toml")
        expect_mistake(
            "--${option} \"${caseDir}/./my_rules.toml\" would replace the file of --rules, \"${rules}\"."
            "--${option} can't go into the Rule File."
        )
    endforeach()
    # --save may replace the file of --open, as the case generate-save-open shows.
    foreach(option svg png map glb)
        run_tool(generate --open "${saved}" --${option} "${saved}")
        expect_mistake("--${option} \"${saved}\" would replace the file of --open, \"${saved}\"."
                       "--${option} can't go into the Settlement File that is opened."
        )
    endforeach()
    file(SHA256 "${rules}" rulesAfter)
    file(SHA256 "${saved}" savedAfter)
    if(NOT rulesAfter STREQUAL rulesBefore OR NOT savedAfter STREQUAL savedBefore)
        fail("The files of --rules and --open stay as they are.")
    endif()
elseif(CASE STREQUAL "generate-export-not-made")
    # A title too long for the column of the Map, which shows only when the Map is made. The other
    # files could be made, but none is written.
    string(REPEAT "Old Town " 2000 title)
    run_tool(
        generate ${village} --save "${caseDir}/village.citygrammar" --svg "${caseDir}/village.svg"
        --map "${caseDir}/village.html" --paper A4 --title "${title}"
    )
    if(NOT exitCode STREQUAL "1")
        fail("A Map that can't be made exits with 1.")
    endif()
    expect_in("${err}" "The column of a Map on A4 can't hold its title"
              "The message says why the Map can't be made."
    )
    # The Settlement is made before its files, so its table is there.
    expect_in("${out}" "Pre-industrial" "The table of the Phases comes before the exports.")
    expect_no_files("A run whose Map can't be made")
elseif(CASE STREQUAL "generate-save-open")
    file(READ "${RULES}/pre_industrial.toml" builtIn)
    replace_first("${builtIn}" "\nlane = 9\n" "\nlane = 12\n" changedText changedLine)
    set(changed "${caseDir}/wider_lanes.toml")
    write_text("${changed}" "${changedText}")
    # Once with the built-in Rule File, given and not, and once with the changed one.
    foreach(variant built-in given changed)
        set(rules)
        if(variant STREQUAL "given")
            set(rules --rules "${RULES}/pre_industrial.toml")
        elseif(variant STREQUAL "changed")
            set(rules --rules "${changed}")
        endif()
        set(saved "${caseDir}/${variant}.citygrammar")
        run_tool(generate ${village} ${rules} --save "${saved}" --svg "${caseDir}/${variant}.svg")
        expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
        set(table "${out}")
        if(NOT EXISTS "${saved}")
            fail("--save ${saved} writes the Settlement File.")
        endif()
        file(READ "${saved}" savedText)
        if(variant STREQUAL "changed")
            expect_in("${savedText}"
                      "[[rule_files]]\nera = \"Pre-industrial\"\ntext = '''\n${changedText}'''"
                      "The Settlement File holds the changed Rule File:\n${savedText}")
        elseif(savedText MATCHES "rule_files")
            fail("The Settlement File holds no Rule File that is the built-in one:\n${savedText}")
        endif()
        # Opened, and saved again to the same file, which is allowed.
        run_tool(generate --open "${saved}" --save "${saved}" --svg
                 "${caseDir}/${variant}-opened.svg"
        )
        expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
        if(NOT out STREQUAL table)
            fail("The opened village has the same table as the one saved:\n${table}")
        endif()
        expect_same_bytes("${caseDir}/${variant}.svg" "${caseDir}/${variant}-opened.svg"
                          "The opened village has the same Plan as the one saved."
        )
        file(READ "${saved}" savedAgain)
        if(NOT savedAgain STREQUAL savedText)
            fail("Saving the opened village again gives the same Settlement File:\n${savedAgain}")
        endif()
    endforeach()
    # The changed Rule File counts: its wider lanes give another Plan.
    file(SHA256 "${caseDir}/built-in.svg" builtInPlan)
    file(SHA256 "${caseDir}/changed-opened.svg" changedPlan)
    if(builtInPlan STREQUAL changedPlan)
        fail("The changed Rule File, with wider lanes, gives another Plan.")
    endif()
elseif(CASE STREQUAL "generate-open-mistakes")
    run_tool(generate ${village} --save "${caseDir}/village.citygrammar")
    run_tool(generate --open "${caseDir}/village.citygrammar" --seed 3)
    expect_mistake("--seed" "--open and --seed together are a mistake that names --seed.")
    expect_in("${err}" "--open" "--open and --seed together are a mistake that names --open.")
    run_tool(generate --open "${caseDir}/missing.citygrammar")
    expect_mistake("--open \"${caseDir}/missing.citygrammar\"" "A missing file is named.")
    set(broken "${caseDir}/broken.citygrammar")
    write_text("${broken}" "format = 1\nmade_with = \"0.1.0\"\nthis is no TOML\n")
    run_tool(generate --open "${broken}")
    expect_mistake("${broken}:3:" "A broken line is named with the file and its line.")
    set(later "${caseDir}/later.citygrammar")
    write_text("${later}" "format = 2\nmade_with = \"99.0.0\"\nseed = 1\n")
    run_tool(generate --open "${later}")
    expect_mistake("${later}:2:" "A file from a later version is named with its line.")
    expect_in("${err}" "99.0.0" "The message says which version made the file.")
    # A Settlement File whose Rule File has a mistake on the line of the first `leftover`.
    file(READ "${RULES}/pre_industrial.toml" builtIn)
    replace_first("${builtIn}" "\nlane = 9\n" "\nlane = 12\n" changedText ignored)
    replace_first("${changedText}" "leftover = \"green\"" "leftover = \"meadow\"" brokenRules
                  brokenLine
    )
    set(changed "${caseDir}/wider_lanes.toml")
    write_text("${changed}" "${changedText}")
    set(saved "${caseDir}/broken-rules.citygrammar")
    run_tool(generate ${village} --rules "${changed}" --save "${saved}")
    file(READ "${saved}" savedText)
    replace_first("${savedText}" "${changedText}" "${brokenRules}" brokenSaved ignored)
    write_text("${saved}" "${brokenSaved}")
    run_tool(generate --open "${saved}")
    expect_mistake(
        "${saved}: the Rule File of the Era \"Pre-industrial\" in it, at line ${brokenLine}, column 12, counted within that Rule File: village.lots.leftover: "
        "A mistake in a Rule File of the Settlement File names its Era, and its line within it."
    )
    # The same for a rule that calls itself without end, which only shows when it is carried out.
    replace_first("${changedText}" "Garden = [" "Garden = \"across { rest: Garden }\" # ["
                  endlessRules endlessLine
    )
    replace_first("${savedText}" "${changedText}" "${endlessRules}" endlessSaved ignored)
    write_text("${saved}" "${endlessSaved}")
    run_tool(generate --open "${saved}")
    expect_mistake(
        "${saved}: the Rule File of the Era \"Pre-industrial\" in it, at line ${endlessLine}, column 11, counted within that Rule File: village.placement.Garden: "
        "A mistake that only Placement finds names the Era of its Rule File too."
    )
elseif(CASE STREQUAL "generate-lines-not-yet")
    set(saved "${caseDir}/railway.citygrammar")
    set(png "${caseDir}/railway.png")
    set(notYet "but a Settlement with a railway can't be made yet")
    # Alone, with values in any order, and with a river, each gets as far as the message, and no
    # file is written.
    foreach(
        lines
        "--railway"
        "--railway=distance=430,side=east"
        "--river;--railway=side=south"
        "--river=width=8,side=north,distance=1500;--railway"
    )
        run_tool(generate ${village} ${lines} --save "${saved}" --png "${png}")
        expect_mistake("${notYet}" "${lines} gets as far as the message that it can't be made yet.")
        expect_no_files("${lines}")
    endforeach()
    run_tool(generate ${village} --railway --save "${saved}")
    expect_mistake("city-grammar: railway: The settings have a railway, ${notYet}"
                   "The message names the railway by its key path."
    )
    expect_no_files("--railway")
    # A river with a first Phase of another Era.
    run_tool(generate --phase Gründerzeit:600 --river --save "${saved}")
    set(otherEra "city-grammar: river: The settings have a river, but a Settlement with a river")
    string(APPEND otherEra " can be made yet only of one Phase of the Era Pre-industrial, not of")
    string(APPEND otherEra " the Era Gründerzeit")
    expect_mistake("${otherEra}" "The message names the river by its key path, and the Era.")
    expect_no_files("--river with a Phase of another Era")
    # A value out of range is named with its key path first.
    run_tool(generate ${village} --river width=101 --railway distance=20)
    expect_mistake("river.width: The width of the river's water must be from 8 to 100 m, not 101"
                   "A width out of range is named with its limits."
    )
    run_tool(generate ${village} --railway distance=149.5)
    expect_mistake("railway.distance: The distance of the railway must be from 150 to 1500 m"
                   "A distance out of range is named with its limits."
    )
    # A Settlement File with [railway] through --open.
    set(withRailway "${caseDir}/with-railway.citygrammar")
    write_text(
        "${withRailway}"
        "format = 1\nmade_with = \"0.1.0\"\nseed = 2\n\n[railway]\nside = \"west\"\ndistance = 280\n\n[[phases]]\nera = \"Pre-industrial\"\nmain_buildings = 60\n"
    )
    run_tool(generate --open "${withRailway}" --png "${png}")
    expect_mistake("city-grammar: railway: The settings have a railway, ${notYet}"
                   "A Settlement File with [railway] gets as far as the message too."
    )
    file(GLOB left "${caseDir}/*.png")
    if(left)
        fail("A Settlement File with [railway] writes no file, but there is ${left}")
    endif()
    # Neither goes together with --open.
    foreach(line --river --railway)
        run_tool(generate --open "${withRailway}" ${line})
        expect_mistake("${line}" "--open and ${line} together are a mistake that names ${line}.")
        expect_in("${err}" "--open" "--open and ${line} together are a mistake that names --open.")
    endforeach()
    # The help says what each does, its values with their limits, and what can be made yet.
    run_tool(generate --help)
    string(REGEX REPLACE "[ \n]+" " " help "${out}")
    foreach(
        part
        "--river"
        "north, east, south or west"
        "150 to 1500 m"
        "8 to 100 m"
        "Only a Settlement of one Phase of the Era Pre-industrial can have a river yet"
        "which no street crosses."
        "--railway"
        "A Settlement with a railway can't be made yet."
    )
        expect_in("${help}" "${part}" "The help of generate says '${part}'.")
    endforeach()
elseif(CASE STREQUAL "generate-river")
    # A village with a river, alone and with values in any order, is made and saved, and opening
    # the Settlement File gives the same Plan.
    set(index 0)
    foreach(river "--river" "--river=width=8,side=north,distance=150"
                  "--river=side=west,distance=280,width=50" "--river=distance=1500"
    )
        math(EXPR index "${index} + 1")
        set(saved "${caseDir}/river-${index}.citygrammar")
        set(svg "${caseDir}/river-${index}.svg")
        run_tool(generate ${village} ${river} --save "${saved}" --svg "${svg}")
        expect_phases("Pre-industrial +village +village +60 +[0-9]+")
        file(READ "${saved}" savedText)
        expect_in("${savedText}" "[river]" "The Settlement File of ${river} holds the river.")
        run_tool(generate --open "${saved}" --svg "${caseDir}/river-${index}-opened.svg")
        expect_phases("Pre-industrial +village +village +60 +[0-9]+")
        expect_same_bytes("${caseDir}/river-${index}.svg" "${caseDir}/river-${index}-opened.svg"
                          "${river}: the opened village has the same Plan as the one saved."
        )
    endforeach()
    # The river shows in the Plan: without it, the Plan of the same village differs.
    run_tool(generate ${village} --svg "${caseDir}/without.svg")
    file(SHA256 "${caseDir}/without.svg" without)
    file(SHA256 "${caseDir}/river-3.svg" with)
    if(with STREQUAL without)
        fail("The village with a river has another Plan than the one without.")
    endif()
elseif(CASE STREQUAL "generate-bad-lines")
    set(riverTakes "It takes side=north|east|south|west, distance=metres from 150 to 1500 and")
    set(railwayTakes "It takes side=north|east|south|west and distance=metres from 150 to 1500")
    # Each mistake: the option, what is wrong, and what it takes.
    foreach(
        mistake
        "--river|side=west,depth=3|--river \"side=west,depth=3\": there is no value called \"depth\"."
        "--railway|width=30|--railway \"width=30\": there is no value called \"width\"."
        "--river|side=west,side=east|--river \"side=west,side=east\": \"side\" stands twice."
        "--railway|distance=300,distance=400|\"distance\" stands twice."
        "--river|west|--river \"west\": \"west\" has no \"=\" between a name and its value."
        "--river|side=west,|\"\" has no \"=\""
        "--river|distance=far|--river \"distance=far\": the distance \"far\" is not a number of metres."
        "--river|width=4m|the width \"4m\" is not a number of metres."
        "--river|width=inf|the width \"inf\" is not a number of metres."
        "--railway|distance=|the distance \"\" is not a number of metres."
        "--river|side=wset|--river \"side=wset\": there is no side \"wset\"."
        "--railway|side=up|--railway \"side=up\": there is no side \"up\"."
    )
        string(REPLACE "|" ";" mistake "${mistake}")
        list(GET mistake 0 option)
        list(GET mistake 1 text)
        list(GET mistake 2 message)
        run_tool(generate ${village} ${option} "${text}" --save "${caseDir}/lines.citygrammar")
        expect_mistake("${message}" "${option} ${text}: the message says what is wrong.")
        if(option STREQUAL "--river")
            expect_in("${err}" "${riverTakes}" "The message of --river says what it takes.")
            expect_in("${err}" "width=metres from 8 to 100" "--river takes a width.")
        else()
            expect_in("${err}" "${railwayTakes}" "The message of --railway says what it takes.")
        endif()
        expect_no_files("${option} ${text}")
    endforeach()
elseif(CASE STREQUAL "generate-no-private-names")
    # A changed Rule File in a folder with a made-up name, as a person's might be: the name is
    # in none of the files written from it.
    set(name "Wendelgard-Quixley")
    set(folder "${caseDir}/${name}")
    file(MAKE_DIRECTORY "${folder}")
    file(READ "${RULES}/pre_industrial.toml" builtIn)
    replace_first("${builtIn}" "\nlane = 9\n" "\nlane = 12\n" changedText ignored)
    set(rules "${folder}/${name}.toml")
    write_text("${rules}" "${changedText}")
    run_tool(
        generate ${village} --rules "${rules}" --svg "${folder}/${name}.svg" --png
        "${folder}/${name}.png" --map "${folder}/${name}.html" --glb "${folder}/${name}.glb"
        --save "${folder}/${name}.citygrammar"
    )
    expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
    foreach(ending svg png html glb citygrammar)
        set(file "${folder}/${name}.${ending}")
        if(NOT EXISTS "${file}")
            fail("generate writes ${file}.")
        endif()
        # file(STRINGS) reads the runs of text out of a binary file too.
        file(STRINGS "${file}" found REGEX "${name}")
        if(found)
            fail("${file} holds the name of its folder: ${found}")
        endif()
    endforeach()
    # The files say that the Rule File was changed, and nothing more about it.
    file(READ "${folder}/${name}.svg" svgText)
    expect_in("${svgText}" "<value name=\"Phase 1 Rule File\">changed</value>"
              "The SVG says that the Rule File was changed."
    )
elseif(CASE STREQUAL "generate-save-no-folder")
    set(saved "${caseDir}/no-such-folder/village.citygrammar")
    run_tool(generate ${village} --save "${saved}")
    if(NOT exitCode STREQUAL "1")
        fail("A Settlement File that can't be written exits with 1.")
    endif()
    expect_in("${err}" "--save \"${saved}\"" "The message names the file that can't be written.")
    file(GLOB_RECURSE left LIST_DIRECTORIES true "${caseDir}/*")
    if(left)
        fail("A Settlement File that can't be written leaves nothing behind: ${left}")
    endif()
    # A folder where the file would go: the file beside it is written, but can't take its place.
    set(folder "${caseDir}/folder.citygrammar")
    file(MAKE_DIRECTORY "${folder}")
    run_tool(generate ${village} --save "${folder}")
    if(NOT exitCode STREQUAL "1")
        fail("A Settlement File that can't take the place of a folder exits with 1.")
    endif()
    file(GLOB_RECURSE left LIST_DIRECTORIES true "${caseDir}/*")
    if(NOT left STREQUAL folder)
        fail("A Settlement File that can't be written leaves only what was there: ${left}")
    endif()
elseif(CASE STREQUAL "rules")
    run_tool(rules)
    if(NOT exitCode STREQUAL "0" OR NOT err STREQUAL "")
        fail("rules exits with 0 and prints nothing to stderr.")
    endif()
    if(NOT out STREQUAL "Contemporary\nGründerzeit\nPre-industrial\n")
        fail("rules lists the Eras whose Rule Files ship, one on each line.")
    endif()
    foreach(era gruenderzeit Gründerzeit GRÜNDERZEIT GRUENDERZEIT)
        run_tool_into("${caseDir}/${era}.toml" rules ${era})
        if(NOT exitCode STREQUAL "0" OR NOT err STREQUAL "")
            fail("rules ${era} exits with 0 and prints nothing to stderr.")
        endif()
        expect_same_bytes("${caseDir}/${era}.toml" "${RULES}/gruenderzeit.toml"
                          "rules ${era} prints the Rule File byte for byte."
        )
    endforeach()
    run_tool_into("${caseDir}/pre.toml" rules pre-INDUSTRIAL)
    expect_same_bytes("${caseDir}/pre.toml" "${RULES}/pre_industrial.toml"
                      "rules pre-INDUSTRIAL prints the Rule File of Pre-industrial."
    )
elseif(CASE STREQUAL "rules-unknown")
    run_tool(rules Gothic)
    expect_mistake("\"Gothic\"" "An unknown Era is named in the message.")
    foreach(known "Contemporary (contemporary)" "Gründerzeit (gruenderzeit)"
                  "Pre-industrial (pre_industrial)"
    )
        expect_in("${err}" "${known}" "The message lists the Eras there are.")
    endforeach()
elseif(CASE STREQUAL "check-accepts")
    file(GLOB shipped "${RULES}/*.toml")
    list(LENGTH shipped count)
    if(count LESS 3)
        fail("rules/ has the three Rule Files that ship, not ${shipped}.")
    endif()
    foreach(rules IN LISTS shipped)
        run_tool(check "${rules}")
        expect_checked()
    endforeach()
    run_tool(check "${RULES}/pre_industrial.toml")
    expect_in("${out}" "the Era Pre-industrial, with the District Kinds village, grown_town"
              "check names the Era and the District Kinds."
    )
    if(NOT exitCode STREQUAL "0")
        fail("All six Settlements of the Pre-industrial Rule File pass.")
    endif()
elseif(CASE STREQUAL "check-trial")
    # A path with a space and a sign that each shell would read, so check has to quote it.
    set(rules "${caseDir}/my $era.toml")
    file(COPY_FILE "${TEST_RULES}/fifties_grid.toml" "${rules}")
    run_tool(check "${rules}")
    expect_checked()
    if(NOT exitCode STREQUAL "0")
        fail("All six Settlements of the made-up Era of the 1950s pass.")
    endif()
    # Each line, pasted after `city-grammar generate` in a shell of this system, makes the same
    # Settlement again. The tool prints nothing else of a Layout, so the Main Buildings of each
    # Phase stand for it: the same settings always give the same Layout (ADR 0001).
    set(count "([0-9]+) of ([0-9]+)")
    set(line "housing: (--seed [1-6] [^\n]+)\n  Main Buildings made: ${count}( and ${count})?\n")
    string(REGEX MATCHALL "${line}" settlements "${out}")
    list(LENGTH settlements tried)
    if(NOT tried EQUAL 6)
        fail("check prints the options and the Main Buildings of each of the six Settlements.")
    endif()
    foreach(settlement IN LISTS settlements)
        string(REGEX MATCH "${line}" ignored "${settlement}")
        set(options "${CMAKE_MATCH_1}")
        set(rows " +1 [^\n]* ${CMAKE_MATCH_3} +${CMAKE_MATCH_2} *\n")
        if(CMAKE_MATCH_4)
            string(APPEND rows " +2 +1950s [^\n]* ${CMAKE_MATCH_6} +${CMAKE_MATCH_5} *\n")
        endif()
        run_in_shell("generate ${options}")
        if(NOT exitCode STREQUAL "0" OR NOT out MATCHES "${rows}$")
            fail("generate makes the Settlement of the options that check prints: ${settlement}")
        endif()
    endforeach()
elseif(CASE STREQUAL "check-hints")
    # Far too few Main Buildings for the Main Buildings asked for give hints, and no mistake.
    file(READ "${TEST_RULES}/fifties_grid.toml" grid)
    replace_first("${grid}" "main_buildings_per_100_m = 5.5" "main_buildings_per_100_m = 12"
                  text ignored
    )
    write_text("${caseDir}/few.toml" "${text}")
    run_tool(check "${caseDir}/few.toml")
    expect_checked()
    if(NOT exitCode STREQUAL "0")
        fail("Hints alone exit with 0.")
    endif()
    expect_in("${out}" "\nHint for Settlement 1: Phase 1 made "
              "check gives a hint when the Main Buildings are far off."
    )
elseif(CASE STREQUAL "check-fails")
    file(READ "${TEST_RULES}/fifties_grid.toml" grid)
    # A width of 0 at the Rank village, which only making a Settlement finds.
    replace_first("${grid}" "width = 14"
                  "width = [ { when = \"rank is village\", do = \"0 * phase.main_buildings\" }, { do = 14 } ]"
                  text ignored
    )
    write_text("${caseDir}/zero.toml" "${text}")
    run_tool(check "${caseDir}/zero.toml")
    expect_checked()
    expect_in("${out}" "\n  not made: The width of the lots of the District Kind housing"
              "check says why a Settlement can't be made."
    )
    # Blocks that stay larger than 5 ha, which a check refuses.
    replace_first("${grid}" "block_length = 110" "block_length = 400" text ignored)
    replace_first("${text}" "block_depth = 64" "block_depth = 200" text ignored)
    replace_first("${text}" "main_buildings_per_100_m = 5.5" "main_buildings_per_100_m = 2.9"
                  text ignored
    )
    write_text("${caseDir}/large.toml" "${text}")
    run_tool(check "${caseDir}/large.toml")
    expect_checked()
    expect_in("${out}" " is larger than 50000 m²." "check says what a check found.")
elseif(CASE STREQUAL "check-mistakes")
    file(READ "${TEST_RULES}/fifties.toml" fifties)
    # A mistake in the language, at the word.
    replace_first("${fifties}" "leftover = \"green\"" "leftover = \"meadow\"" text line)
    write_text("${caseDir}/language.toml" "${text}")
    run_tool(check "${caseDir}/language.toml")
    expect_mistake("${caseDir}/language.toml:${line}:12: housing.lots.leftover: "
                   "A mistake in the language is named with its line, column and key path."
    )
    # A missing value of a technique, at its `technique`.
    replace_first("${fifties}" "street = 9\n" "" text ignored)
    replace_first("${text}" "technique = \"plain_rows\"" "technique = \"plain_rows\"" text line)
    write_text("${caseDir}/technique.toml" "${text}")
    run_tool(check "${caseDir}/technique.toml")
    expect_mistake("${caseDir}/technique.toml:${line}:1: housing.streets.street: "
                   "A missing value of a technique is named at the line of its technique."
    )
    # A District Kind without `storeys`, at its name.
    replace_first("${fifties}" "storeys = 3\n" "" text ignored)
    replace_first("${text}" "[housing]" "[housing]" text line)
    write_text("${caseDir}/storeys.toml" "${text}")
    run_tool(check "${caseDir}/storeys.toml")
    expect_mistake("${caseDir}/storeys.toml:${line}:2: housing.placement.storeys: "
                   "A District Kind without storeys is named at the line of its name."
    )
    run_tool(check "${caseDir}/missing.toml")
    expect_mistake("check \"${caseDir}/missing.toml\"" "A file that can't be read is named.")
elseif(CASE STREQUAL "check-export-rejects")
    # city-grammar-check-export is a check of our own, so it has to reject a known mistake: a file
    # that starts like a GLB file and like XML, but is neither.
    set(broken "${caseDir}/broken")
    write_text("${broken}" "glTF<map>")
    foreach(kind glb xml)
        execute_process(COMMAND "${CHECK_EXPORT}" ${kind} "${broken}" RESULT_VARIABLE checkResult
                        ERROR_VARIABLE checkErr)
        if(NOT checkResult STREQUAL "1")
            fail("The check of ${kind} exits with 1 for a broken file, not ${checkResult}.")
        endif()
        expect_in("${checkErr}" "${broken}: " "The check of ${kind} names the broken file.")
        if(checkErr MATCHES "can't be read")
            fail("The check of ${kind} reads the broken file: ${checkErr}")
        endif()
    endforeach()
elseif(CASE STREQUAL "umlaut-paths")
    set(folder "${caseDir}/Gründerzeit-Straße")
    file(MAKE_DIRECTORY "${folder}")
    set(saved "${folder}/Dörfchen.citygrammar")
    run_tool(generate ${village} --save "${saved}")
    expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
    set(table "${out}")
    if(NOT EXISTS "${saved}")
        fail("--save writes to a path with an umlaut: ${saved}")
    endif()
    run_tool(generate --open "${saved}")
    expect_phases("Pre-industrial +village +village +60 +[1-9][0-9]*")
    if(NOT out STREQUAL table)
        fail("--open reads from a path with an umlaut: ${saved}")
    endif()
    file(COPY_FILE "${TEST_RULES}/fifties_grid.toml" "${folder}/Ära.toml")
    run_tool(check "${folder}/Ära.toml")
    expect_checked()
elseif(CASE STREQUAL "presets")
    run_tool(presets)
    if(NOT exitCode STREQUAL "0" OR NOT err STREQUAL "")
        fail("presets exits with 0 and prints nothing to stderr.")
    endif()
    set(expected
        "Village round a green: 20 Main Buildings\n"
        "Village with new houses at its edge: 370 Main Buildings\n"
        "Small town: 1030 Main Buildings\n"
        "Planned town: 830 Main Buildings\n"
        "Borough: 1072 Main Buildings\n"
        "Large town: 5000 Main Buildings\n"
        "Town on a river: 2330 Main Buildings\n"
    )
    string(CONCAT expected ${expected})
    if(NOT out STREQUAL expected)
        fail("presets lists the Presets in order, with the Main Buildings they ask for:\n${expected}")
    endif()
    # The help of the tool and of generate names both.
    run_tool(--help)
    expect_in("${out}" "presets" "The help of the tool names the command presets.")
    expect_in("${out}" "--preset" "The help of the tool names generate --preset.")
    run_tool(generate --help)
    expect_in("${out}" "--preset" "The help of generate names --preset.")
    expect_in("${out}" "city-grammar presets" "The help of generate names the command presets.")
elseif(CASE STREQUAL "generate-preset")
    # Small and capital letters make no difference, and every export goes with it.
    set(svg "${caseDir}/green.svg")
    set(png "${caseDir}/green.png")
    set(map "${caseDir}/green.html")
    set(glb "${caseDir}/green.glb")
    run_tool(generate --preset "village ROUND a Green" --svg "${svg}" --png "${png}" --map "${map}"
             --glb "${glb}" --style black_plan --paper A4 --detail full
    )
    expect_phases("Pre-industrial +green_village +village +20 +[1-9][0-9]*")
    foreach(file "${svg}" "${png}" "${map}" "${glb}")
        if(NOT EXISTS "${file}")
            fail("generate --preset writes ${file}.")
        endif()
    endforeach()
    file(READ "${svg}" svgText)
    expect_in("${svgText}" "<value name=\"Seed\">1</value>" "The SVG holds the Preset's seed.")
    execute_process(COMMAND "${CHECK_EXPORT}" glb "${glb}" RESULT_VARIABLE glbResult
                    ERROR_VARIABLE glbErr)
    if(NOT glbResult STREQUAL "0")
        fail("The GLB file passes the checks of GlbChecks.hpp:\n${glbErr}")
    endif()
    execute_process(COMMAND "${CHECK_EXPORT}" xml "${map}" RESULT_VARIABLE xmlResult
                    ERROR_VARIABLE xmlErr)
    if(NOT xmlResult STREQUAL "0")
        fail("The Map is well-formed XML:\n${xmlErr}")
    endif()
    # With --rules: a Preset holds no rules, so the Rule File given applies to it.
    run_tool(generate --preset "Village round a green" --svg "${caseDir}/built-in.svg")
    expect_phases("Pre-industrial +green_village +village +20 +[1-9][0-9]*")
    file(READ "${RULES}/pre_industrial.toml" builtIn)
    replace_first("${builtIn}" "\nlane = 9\n" "\nlane = 12\n" changedText ignored)
    set(changed "${caseDir}/wider_lanes.toml")
    write_text("${changed}" "${changedText}")
    run_tool(generate --preset "Village round a green" --rules "${changed}" --svg
             "${caseDir}/changed.svg"
    )
    expect_phases("Pre-industrial +green_village +village +20 +[1-9][0-9]*")
    file(READ "${caseDir}/changed.svg" changedSvg)
    expect_in("${changedSvg}" "<value name=\"Phase 1 Rule File\">changed</value>"
              "The SVG says that the Rule File of --rules was used."
    )
    file(SHA256 "${caseDir}/built-in.svg" builtInPlan)
    file(SHA256 "${caseDir}/changed.svg" changedPlan)
    if(builtInPlan STREQUAL changedPlan)
        fail("The Rule File of --rules, with wider lanes, gives the Preset another Plan.")
    endif()
elseif(CASE STREQUAL "generate-preset-mistakes")
    run_tool(generate --preset "Small village")
    expect_mistake("--preset \"Small village\": there is no Preset of that title."
                   "A title that doesn't exist is named."
    )
    expect_in("${err}" "\"Village round a green\", \"Village with new houses at its edge\","
              "The message lists the Presets there are."
    )
    expect_in("${err}" "and \"Town on a river\"." "The message lists the last Preset too.")
    run_tool(generate --save "${caseDir}/village.citygrammar" ${village})
    foreach(
        other
        "--open;${caseDir}/village.citygrammar"
        "--era;Pre-industrial"
        "--main-buildings;60"
        "--phase;Pre-industrial:60"
        "--seed;3"
        "--borough"
        "--river"
        "--railway"
    )
        list(GET other 0 option)
        run_tool(generate --preset "Small town" ${other})
        expect_mistake("${option}" "--preset and ${option} together are a mistake that names it.")
        expect_in("${err}" "--preset" "--preset and ${option} together name --preset.")
    endforeach()
    # A Preset that can't be made yet gives the message of Make a Settlement, and writes no file.
    # Borough is the last Preset to work, with three Phases, a river and a railway.
    file(REMOVE "${caseDir}/village.citygrammar")
    run_tool(generate --preset Borough --save "${caseDir}/borough.citygrammar" --png
             "${caseDir}/borough.png"
    )
    # Every message that it can't be made yet says so, that of a river with several Phases and that
    # of a railway, as later tickets take them away.
    expect_mistake("be made yet" "A Preset that can't be made yet says so.")
    if(NOT err MATCHES "^city-grammar: (river|railway): ")
        fail("The message is that of Make a Settlement, with its key path.")
    endif()
    expect_no_files("A Preset that can't be made yet")
elseif(CASE STREQUAL "generate-preset-save-open")
    set(saved "${caseDir}/green.citygrammar")
    run_tool(generate --preset "Village round a green" --save "${saved}" --svg
             "${caseDir}/preset.svg"
    )
    expect_phases("Pre-industrial +green_village +village +20 +[1-9][0-9]*")
    set(table "${out}")
    file(READ "${saved}" savedText)
    if(savedText MATCHES "title")
        fail("--save with --preset writes an ordinary Settlement File, without the title:\n${savedText}")
    endif()
    expect_in("${savedText}" "district_kind = \"green_village\""
              "The Settlement File holds the Preset's settings:\n${savedText}"
    )
    run_tool(generate --open "${saved}" --svg "${caseDir}/opened.svg")
    expect_phases("Pre-industrial +green_village +village +20 +[1-9][0-9]*")
    if(NOT out STREQUAL table)
        fail("The opened Preset has the same table as the one saved:\n${table}")
    endif()
    expect_same_bytes("${caseDir}/preset.svg" "${caseDir}/opened.svg"
                      "The opened Preset has the same Plan as the one saved."
    )
elseif(CASE STREQUAL "generate-surroundings")
    # A Borough of the three Phases of the Preset Borough, without its river and railway, which
    # can't be made yet. Its exports show the Surroundings, unless --no-surroundings leaves them out.
    set(borough --seed 1 --borough --phase Pre-industrial:22:green_village --phase Gründerzeit:700
                --phase Contemporary:350
    )
    set(rows "Pre-industrial +green_village +village +22 +[0-9]+"
             "Gründerzeit +[a-z_, ]+ +big_city +700 +[0-9]+"
             "Contemporary +[a-z_, ]+ +big_city +350 +[0-9]+"
    )
    set(with "${caseDir}/with")
    run_tool(generate ${borough} --svg "${with}.svg" --png "${with}.png" --map "${with}.html" --glb
             "${with}.glb" --save "${caseDir}/borough.citygrammar"
    )
    expect_phases("${rows}" WARNINGS)
    # The table of the Phases doesn't count them.
    set(table "${out}")
    file(READ "${with}.svg" svgText)
    expect_in("${svgText}" "id=\"surroundings\"" "The SVG of a Borough has the layer surroundings.")
    file(READ "${with}.html" mapText)
    expect_in("${mapText}" "id=\"surroundings\"" "The Map of a Borough draws the Surroundings.")
    expect_in("${mapText}" ">Surroundings<" "The legend of the Map has the Surroundings.")
    expect_png("${with}.png")
    execute_process(COMMAND "${CHECK_EXPORT}" glb "${with}.glb" RESULT_VARIABLE glbResult
                    ERROR_VARIABLE glbErr)
    if(NOT glbResult STREQUAL "0")
        fail("The GLB file with the Surroundings passes the checks of GlbChecks.hpp:\n${glbErr}")
    endif()
    file(STRINGS "${with}.glb" glbNames REGEX "surroundings_01")
    if(NOT glbNames)
        fail("The GLB file of a Borough has the object surroundings_01.")
    endif()
    file(READ "${caseDir}/borough.citygrammar" savedText)
    if(savedText MATCHES "surroundings")
        fail("The Settlement File says nothing of the Surroundings:\n${savedText}")
    endif()

    set(without "${caseDir}/without")
    run_tool(generate ${borough} --svg "${without}.svg" --map "${without}.html" --glb
             "${without}.glb" --no-surroundings
    )
    expect_phases("${rows}" WARNINGS)
    if(NOT out STREQUAL table)
        fail("--no-surroundings leaves the table of the Phases as it is:\n${table}")
    endif()
    file(READ "${without}.svg" svgText)
    file(READ "${without}.html" mapText)
    foreach(text "${svgText}" "${mapText}")
        if(text MATCHES "surroundings\"|>Surroundings<")
            fail("--no-surroundings leaves the Surroundings out of the SVG and the Map.")
        endif()
    endforeach()
    file(STRINGS "${without}.glb" glbNames REGEX "surroundings_01")
    if(glbNames)
        fail("--no-surroundings leaves the object surroundings_01 out of the GLB file.")
    endif()

    # --open of the saved Borough shows them again.
    run_tool(generate --open "${caseDir}/borough.citygrammar" --svg "${caseDir}/opened.svg")
    expect_phases("${rows}" WARNINGS)
    expect_same_bytes("${with}.svg" "${caseDir}/opened.svg"
                      "--open of a saved Borough shows its Surroundings again."
    )

    # A village has none, so --no-surroundings changes nothing.
    run_tool(generate ${village} --svg "${caseDir}/village.svg")
    expect_phases("Pre-industrial +village +village +60 +[0-9]+")
    run_tool(generate ${village} --svg "${caseDir}/village-without.svg" --no-surroundings)
    expect_phases("Pre-industrial +village +village +60 +[0-9]+")
    expect_same_bytes("${caseDir}/village.svg" "${caseDir}/village-without.svg"
                      "--no-surroundings does nothing for a village."
    )

    # Without an export, --no-surroundings is a mistake that names what it is for.
    file(REMOVE_RECURSE "${caseDir}")
    file(MAKE_DIRECTORY "${caseDir}")
    run_tool(generate ${village} --no-surroundings)
    expect_mistake(
        "--no-surroundings is for the Plan, the Map and the GLB file, but --svg, --png, --map or --glb is missing."
        "--no-surroundings needs an export."
    )
    expect_no_files("--no-surroundings without an export")
else()
    message(FATAL_ERROR "Unknown CASE '${CASE}'")
endif()
