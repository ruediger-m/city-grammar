# Runs the command-line tool once and checks what it prints and how it exits. CTest calls it as
#
#   cmake -DTOOL=<program> -DVERSION=<version> -DCASE=<case> -DWORK_DIR=<folder>
#         -DRULES=<rules/> -DTEST_RULES=<tests/rules/> -P CheckTool.cmake
#
# with CASE one of version, help, no-arguments, unknown-option; the cases of the command generate:
# generate-village, generate-phase, generate-broken-rules, generate-out-of-range,
# generate-bad-phase, generate-plan-not-written, generate-unknown-plan-ending, generate-save-open,
# generate-open-mistakes and generate-save-no-folder; those of the command rules: rules and
# rules-unknown; those of the command check: check-accepts and check-mistakes; and umlaut-paths.
# WORK_DIR is a folder for the files the cases write; each case empties its own folder in it first.
# RULES is the folder of the Rule Files that ship, TEST_RULES that of the tests' own. CTest alone
# cannot tell stdout from stderr, which most cases need.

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

# Fails unless the tool exited with 0, printed nothing to stderr, and printed one line that says
# that a Settlement can be made with the Rule File.
function(expect_checked)
    if(NOT exitCode STREQUAL "0")
        fail("check exits with 0 for a Rule File without a mistake.")
    endif()
    if(NOT err STREQUAL "")
        fail("check prints nothing to stderr for a Rule File without a mistake.")
    endif()
    set(line "A Settlement can be made with it: the Era [^\n]+, with the District Kinds? [^\n]+")
    if(NOT out MATCHES "^${line}\\.\n$")
        fail("check prints one line with the Era and its District Kinds.")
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

# Fails unless the tool exited with 0, printed nothing to stderr, and printed a table of one Phase
# whose row reads like `row`, a regular expression.
function(expect_table row)
    if(NOT exitCode STREQUAL "0")
        fail("generate exits with 0 when it makes the Settlement.")
    endif()
    if(NOT err STREQUAL "")
        fail("generate prints nothing to stderr when all goes well.")
    endif()
    if(NOT out MATCHES "^Phase +Era +District Kinds +Rank +Asked +Made\n +1 +${row} *\n$")
        fail("generate prints a table of the Phases, with a heading and a row matching '${row}'.")
    endif()
endfunction()

set(caseDir "${WORK_DIR}/${CASE}")
file(REMOVE_RECURSE "${caseDir}")
file(MAKE_DIRECTORY "${caseDir}")
# The settings of the village that the cases save and open.
set(village --era Pre-industrial --main-buildings 60 --seed 2)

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
        run_tool(generate --era Pre-industrial --main-buildings 150 --seed 1 --plan "${plan}")
        # The number made depends on the rules, so only its form is checked.
        expect_table("Pre-industrial +village +village +150 +[1-9][0-9]*")
        if(NOT EXISTS "${plan}")
            fail("--plan ${plan} writes the Plan.")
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
    expect_table("Pre-industrial +grown_town +small_town +130 +[1-9][0-9]*")
    run_tool(generate --phase "Pre-industrial:130:planned_town:middle_sized_town" --seed 3)
    expect_table("Pre-industrial +planned_town +middle_sized_town +130 +[1-9][0-9]*")
    # An empty District Kind leaves it to the Rule File.
    run_tool(generate --phase "Pre-industrial:30::village" --seed 3)
    expect_table("Pre-industrial +village +village +30 +[1-9][0-9]*")
    # The library makes the same old town centre as a Borough: the Borough rule raises the Rank
    # only of a later Phase.
    run_tool(generate --phase "Pre-industrial:130:grown_town:small_town" --seed 3 --borough)
    expect_table("Pre-industrial +grown_town +small_town +130 +[1-9][0-9]*")
    # Each --phase is a Phase of its own: the library sees the second, and refuses a village as it.
    run_tool(generate --phase "Pre-industrial:30" --phase "Pre-industrial:60" --seed 1)
    expect_mistake("phases[1]" "The second --phase is the Settlement's second Phase.")
    run_tool(generate --phase "Pre-industrial:130:no_such_kind")
    expect_mistake("no_such_kind" "An unknown District Kind is named in the message.")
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
    run_tool(generate --era Pre-industrial --main-buildings 20 --plan "${plan}")
    if(NOT exitCode STREQUAL "1")
        fail("A Plan that can't be written exits with 1.")
    endif()
    expect_in("${err}" "${plan}" "The message names the Plan that can't be written.")
    # The Settlement is made before its Plan, so its table is there.
    expect_in("${out}" "Pre-industrial" "The table of the Phases comes before the Plan.")
elseif(CASE STREQUAL "generate-unknown-plan-ending")
    set(plan "${caseDir}/village.bmp")
    run_tool(generate --era Pre-industrial --main-buildings 150 --plan "${plan}")
    expect_mistake(".png or .svg" "The message says which endings a Plan may have.")
    expect_in("${err}" "village.bmp" "The message names the file.")
    if(EXISTS "${plan}")
        fail("A Plan with an unknown ending is not written.")
    endif()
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
        run_tool(generate ${village} ${rules} --save "${saved}" --plan "${caseDir}/${variant}.svg")
        expect_table("Pre-industrial +village +village +60 +[1-9][0-9]*")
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
        run_tool(generate --open "${saved}" --save "${saved}" --plan
                 "${caseDir}/${variant}-opened.svg"
        )
        expect_table("Pre-industrial +village +village +60 +[1-9][0-9]*")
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
elseif(CASE STREQUAL "umlaut-paths")
    set(folder "${caseDir}/Gründerzeit-Straße")
    file(MAKE_DIRECTORY "${folder}")
    set(saved "${folder}/Dörfchen.citygrammar")
    run_tool(generate ${village} --save "${saved}")
    expect_table("Pre-industrial +village +village +60 +[1-9][0-9]*")
    set(table "${out}")
    if(NOT EXISTS "${saved}")
        fail("--save writes to a path with an umlaut: ${saved}")
    endif()
    run_tool(generate --open "${saved}")
    expect_table("Pre-industrial +village +village +60 +[1-9][0-9]*")
    if(NOT out STREQUAL table)
        fail("--open reads from a path with an umlaut: ${saved}")
    endif()
    file(COPY_FILE "${TEST_RULES}/fifties.toml" "${folder}/Ära.toml")
    run_tool(check "${folder}/Ära.toml")
    expect_checked()
else()
    message(FATAL_ERROR "Unknown CASE '${CASE}'")
endif()
