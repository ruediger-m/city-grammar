# Techniques for generating Settlements, and where grammars earn their place

Research for [issue 2](https://github.com/ruediger-m/city-grammar/issues/2), read in December 2026. It feeds the choice of generation steps (issue 9) and of the Rule File language (issue 10).

**Short answer.** Grammars earn their place from the block downwards, where a shape is cut into smaller shapes: lots along a block edge, wings on a lot, storeys and windows on a wall. They do not earn it for streets or for the plan of the whole Settlement. There, fixed algorithms in C++ with numbers from the Rule File are faster, easier to predict and easier to keep valid. No published technique covers all steps, and I found none that already produces Gründerzeit rear wings or Contemporary open blocks. The recommendation per step is [at the end](#recommendation-per-step).

How to read the claims:

- Linked statements come from the linked source.
- **[estimate]** marks my own judgement or arithmetic.
- **[abstract]** means I could read only the abstract or a summary page.
- **[earlier reading]** means the figure comes from an earlier reading of the paper, and the file was too large to open again for this note. Check it before relying on it.
- Published times come from very different machines, so they show orders of magnitude only.

## The four starting papers

| Paper | Access | What it gives this project |
|---|---|---|
| [Parish and Müller 2001](https://cgl.ethz.ch/Downloads/Publications/Papers/2001/p_Par01.pdf) | Read in full | Streets and buildings from two L-systems. The authors found that street constraints made plain L-system rules grow and need constant rewriting. They moved the decisions into ordinary functions: one proposes a goal, one corrects it against water, slopes and existing streets. The same few grammar rules then served all their road maps. |
| [Wang, Song and Tang 2020](https://journal.hep.com.cn/foar/EN/10.1016/j.foar.2020.09.001) (the ScienceDirect link) | ScienceDirect blocks automated reading; read in full from the publisher's other open copy | Measures real blocks in Nanjing, turns them into a table of rules, then feeds CityEngine. Warns that bottom-up shape rules alone hardly let anyone foresee the final form, so top-down limits must hold them. |
| [Alfadalat, Al-Azhari and Dabbour 2023](https://api.crossref.org/works/10.1145/3606701) (the ACM link) | Closed access, no open copy found; **abstract only** | Combines shape grammars with parameters for heritage buildings. A first study with 20 participants was encouraging. Nothing about speed or streets can be taken from the abstract. |
| [Kim, Kavak and Crooks 2018](https://www.gisagents.org/2018/11/procedural-city-generation-beyond-game.html) | ResearchGate blocks automated reading; read in full from an author's copy | A survey. It finds no single best technique and expects combinations. It names control against variety, ease of use and a measure of likeness to real places as open problems, and suggests galleries of ready parameter sets. |

## Streets

| Technique | Fit to rules per Era | Edit and predict | Speed at 5,000 Main Buildings | Effort in C++ [estimate] |
|---|---|---|---|---|
| **L-system** ([Parish and Müller](https://cgl.ethz.ch/Downloads/Publications/Papers/2001/p_Par01.pdf)) | Patterns (raster, radial, following slopes) are parameters, not grammar rules | Poor as a language, fair as parameters | Under 10 s for a Manhattan-sized street graph in 2001 | Medium; the grammar adds little |
| **Guided growth** ([Citygen](https://citygen.pages.dev/files/citygen_gdtw07.pdf), [CityEngine](https://doc.arcgis.com/en/cityengine/latest/help/help-grow-a-street.htm)) | Good: segment length, spread, snapping and angles per District | Good: a short list of named numbers | Over 24,000 buildings, streets included, in 3.5 s on a 2007 laptop | Medium; snapping needs care |
| **Tensor fields** ([Chen et al. 2008](https://web.engr.oregonstate.edu/~zhange/images/street_sig08.pdf)) | Good for grids, rings and river-following streets; weak for loose village roads, since the field assumes two mostly perpendicular directions | Good with a brush, weaker as text; the authors report about 5 minutes for a main layout plus 30 to 60 for tuning | Fast enough [estimate] | Medium to high |
| **Splitting plus templates** ([Yang et al. 2013](https://history.siggraph.org/?p=208346) [abstract]) | Good for planned Districts: field lines for larger streets, templates for small ones | Good, few inputs | Not found | High |
| **Recursive site cut**: halve a District along its main direction until blocks reach the target size, and turn each cut into a street. A simpler form of the row above [estimate] | Good for planned Districts: direction, block length and depth, street widths. Diagonals and squares must come from the main streets | Very good [estimate] | Fast, like the recursive lot cut [estimate] | Low |
| **Growth simulation** ([Beneš et al. 2014](https://cgg.mff.cuni.cz/~jaroslav/papers/2014-cities/2014-cities-paper.pdf), [Weber et al. 2009](https://diglib.eg.org/handle/10.2312/CGF.v28i2pp481-492) [abstract]) | Very good in idea: Beneš links each point in time to its own minor street pattern | Poor: the authors say small parameter changes can alter the result significantly | 2.5 to 4.5 minutes for 8 by 8 km; Weber about 1 s per time step | High |
| **Optimisation** ([Peng et al. 2016](https://arxiv.org/pdf/1510.09203)) | Goals such as density or through traffic, not Era character | Clear goals, unclear result | 7,844 s of computing for the one town-sized example | High, needs a solver |
| **Graph grammar from examples** ([Merrell's code](https://github.com/merrell42/Procedural-Modeling-Using-Graph-Grammars)) | Learns local shape, not hierarchy or spacing | Poor; better control is on the author's own to-do list | 0.3 to 1.9 s for *one* small object of 64 to 265 faces | Low to reuse (MIT, C++), high to tame |

What follows for this project:

1. **Growth and planning are both needed.** Pre-industrial streets suit guided growth. Gründerzeit and Contemporary Districts were mostly laid out as plans (for the Era research to confirm), so they suit cutting a site by a main direction and a target block size. Both can share the same checks: snap to nearby streets, refuse sharp angles, stop at obstacles.
2. **Main streets first, then each cell alone.** Citygen, Chen et al. and CityEngine all work this way. In Citygen each cell depends only on its outline, parameters and seed, so cells can run in parallel and be repeated exactly.
3. **Era borders have three published answers.** Chen et al. either clip both patterns at the border or let the end points of one side start the streets of the other. [Lipp et al. 2011](https://www.cg.tuwien.ac.at/research/publications/2011/lipp2011a/lipp2011a-draft.pdf) merge two finished street networks along a cheapest cut. Continuing the older District's streets matches outward growth best [estimate].

**Villages are a special case.** [Emilien et al. 2012](https://perso.liris.cnrs.fr/egalin/Articles/2012-villages.pdf) place buildings first, by interest in slope, neighbours and roads, and then connect them by road. The results suit scattered villages. The cost is about 150 parameters per village type and 11 to 20 minutes per village. Its growth scenario, a short list of events over time, is worth borrowing; the simulation is not.

## Blocks

Blocks need no rules of their own. They are the closed faces of the street graph, shrunk by street width. [Eberly's minimal cycle basis](https://www.geometrictools.com/Documentation/MinimalCycleBasis.pdf) describes the first part, and Citygen uses the same idea. [Clipper2](https://www.angusj.com/clipper2/Docs/Robustness.htm) covers the second and computes in integers, so its rounding error stays constant.

| Technique | Fit per Era | Edit and predict | Speed | Effort in C++ [estimate] |
|---|---|---|---|---|
| **Faces of the street graph** | Any Era; size and shape follow from the street step | Good: change the streets, get the blocks | Milliseconds [estimate] | Low to medium |
| **Block templates tiled over the site** ([Peng et al. 2014](https://history.siggraph.org/?p=103579) [abstract]) | Good for Contemporary Districts, poor for Pre-industrial | Good for the shapes, poor for the fit at edges | Needs a solver | High |
| **Tile solvers** ([Wave Function Collapse](https://github.com/mxgmn/WaveFunctionCollapse)) | Tied to a grid | Poor: the readme calls the underlying problem NP-hard, and runs can end in a contradiction | Fast when it works | Low |

## Lots

| Technique | Fit per Era | Edit and predict | Speed | Effort in C++ [estimate] |
|---|---|---|---|---|
| **Recursive cut** along the longest side or tightest box ([CityEngine](https://doc.arcgis.com/en/cityengine/latest/help/help-layers-block-parameters.htm), Citygen) | General; can leave lots without street access unless forced | Good: area, width, irregularity | Within Citygen's 3.5 s | Low |
| **Strip along the street** (CityEngine calls it offset) | Best match for Gründerzeit: lots of a given depth, open interior | Good | Fast [estimate] | Low with Clipper2 |
| **Straight skeleton** (CityEngine; [Vanegas et al. 2012](https://doi.org/10.1111/j.1467-8659.2012.03047.x)) | Good for Pre-industrial: every lot touches a street | Good: frontage width drives it | 1 to 10 ms per block [earlier reading] | Medium; needs a robust skeleton |
| **Plot series** ([Bereczki 2024](https://mdpi.com/2571-9408/7/10/276/htm)) | Very good: grows a Central European town in five stages, from rural plots to closed perimeter blocks | Good, but early changes run through all later stages | Not reported | Medium |
| **No cut** (CityEngine) | Good for Contemporary blocks with several buildings on shared ground | Trivial | None | None |
| **Land conquest** (Emilien et al.) | Good for farms | Fair | 7 to 13 minutes per village | Medium |

The lot step is where Eras differ most, so the Rule File should *choose* the technique, not only its numbers. Bereczki is the best evidence that one family of rules can lead from village plots to perimeter blocks. That work is geometric only and needs manual clean-up.

CityEngine computes the seeds of the parts before cutting further, so that a subdivision stays stable while someone edits. Copy that idea.

## Building placement

| Technique | Fit per Era | Edit and predict | Speed | Effort in C++ [estimate] |
|---|---|---|---|---|
| **Perimeter split**, a grammar operation ([CityEngine](https://doc.arcgis.com/en/cityengine/latest/cga/cga-split-and-setback-perimeter.htm)) | Very good: walks the block or lot edge in sections with their own length and depth, and returns the rest as courtyard. A section of zero depth is a gap, so closed and opened-up blocks use one operation | Good: reads like a list of sections | Fast [estimate] | Medium |
| **Wing shapes** L, U and O ([CityEngine](https://doc.arcgis.com/en/cityengine/2024.0/cga/cga-shapeluo-operations.htm)) | Good for side and rear wings on Gründerzeit lots | Very good: one width per wing | Fast [estimate] | Low to medium |
| **Templates per use** (Wang et al. 2020) | Good for Contemporary slabs and towers | Very good | Reported as immediate, without figures | Low |
| **Optimisation under building law** ([Brasebin et al. 2017](https://mbrasebin.github.io/publications/2017-CEUS.pdf)) | Good for Contemporary distance rules | Rules are clear, the result is not | About 37 s for *one* lot, so about 51 hours for 5,000 on one core [estimate] | High |
| **Learned layouts** ([GlobalMapper 2023](https://par.nsf.gov/servlets/purl/10552789)) | Poor: trained on 28 North American cities; blocks with inner boundaries are a stated limit | Poor: no rule to edit | Fast to run [estimate], 9 hours to train | High |
| **Language model writes a program** ([CityGenAgent 2026](https://arxiv.org/html/2602.05362v2)) | Unproven for these Eras | Fair | 3 minutes for 16 blocks on a data-centre GPU | High |

Two points matter beyond the table:

- **Shared facts belong here.** Party walls, storey counts and eaves heights involve neighbours. Decide them in this step and hand them to each building as data. CityEngine does a small version of this: its [selectors](https://doc.arcgis.com/en/cityengine/latest/cga/cga-comp.htm) for front, side and back rely on street widths stored with the lot.
- **There is a gap in the literature.** I found no generator for Gründerzeit lots with side wings and rear buildings, and none for Contemporary slab, point and open-block layouts under German distance rules. My search may have missed work in German or in planning journals. Both must be written here and tested by prototype.

## Buildings

| Technique | Fit per Era | Edit and predict | Speed | Effort in C++ [estimate] |
|---|---|---|---|---|
| **Split grammar** (CGA shape, [Müller et al. 2006](https://doi.org/10.1145/1141911.1141931)) | Very good: storeys, bays and ornament are nested cuts | Good for small rules. Untrained users struggle with the text form ([Lipp et al. 2008](https://www.cg.tuwien.ac.at/research/publications/2008/LIPP-2008-IEV/LIPP-2008-IEV-paper.pdf)) | About 1 s for 50,000 polygons in 2006 [earlier reading] | Medium for about ten operations |
| **L-system** (Parish and Müller) | Poor: the authors say it cannot represent a building's function | Poor | Lots and buildings took about 10 minutes for 13,000 in 2001 | Medium |
| **Fixed building types with parameters** | Good for what is foreseen; a new type needs C++ | Very good | Fastest | Low per type, grows with each |
| **Grammar with full context queries** ([CGA++](https://history.siggraph.org/?p=112748) [abstract]) | Very good | Harder: rules can see and react to other shapes | Slower, harder to run in parallel [estimate] | High |
| **Graph grammar from examples** (Merrell) | Fair: whole outlines, not storey logic | Poor | 0.6 s for one small sample building | See streets |

**Operations needed** [estimate]: extrude, take faces, split with fixed and flexible sizes, repeat, inset, perimeter split, wing shapes, roof, insert part, set material, choose. Contemporary set-back top floors are an inset plus an extrude. Gründerzeit façades are splits and repeats.

**Roofs stay outside the grammar.** Pitched roofs come from a straight skeleton; a [weighted version](https://arxiv.org/abs/1604.03362) allows different slopes and start heights. The Rule File picks the roof type and its numbers.

**Speed** [estimate]: 0.1 to 1 ms per building on one core gives 0.5 to 5 s for 5,000 in full detail. Buildings are independent once shared facts are fixed, so this divides by the number of cores. The plan down to footprints should take well under 1 s on flat ground. Showing plain volumes first keeps the app responsive.

## Do conclusions from older towns still hold?

Most published work on European places looks at one organic, slowly grown town. Four of its usual conclusions change here:

| Usual conclusion | Pre-industrial | Gründerzeit | Contemporary |
|---|---|---|---|
| Streets grow piece by piece | Holds | Fails: plan the grid, then disturb it | Fails: plan the site |
| Every lot is a strip with street access | Holds | Holds at the edge; the interior needs its own rule | Fails: several buildings share one lot |
| One building per lot, at the street | Mostly holds | Fails: front, side and rear parts | Fails: freestanding buildings |
| Pitched roof from a skeleton | Holds | Partly: needs steep lower and flat upper slopes | Fails: flat roof with set-back floor |

- **Several Eras in one place:** the Era must be a property of the District, and each step must read its rules from there. Only the street join at the border needs both sides.
- **Live editing:** hard-coded rules are no longer enough, and every random choice must be tied to its own element.

What holds for all Eras: fixed results passed from step to step, geometry in integers where topology is decided, facts about neighbours stored as data, and one seed per element.

## Live editing

[Lipp et al. 2011](https://www.cg.tuwien.ac.at/research/publications/2011/lipp2011a/lipp2011a-draft.pdf) describe the main danger: regenerating everything after one parameter change can alter distant parts in ways nobody expects.

| Edited rule | Runs again |
|---|---|
| Growth phases, obstacles, District outlines | Everything |
| Streets | That District, plus the border of later Districts that continue its streets |
| Lots | Lots, placement and buildings of that Era |
| Placement | Placement and buildings of that Era |
| Buildings, roofs, materials | Buildings of that Era |

This table is my own derivation from the recommended steps. To make it work:

- Derive each random number from the Settlement seed, the element's identity and the name of the choice. Never draw from one shared sequence. [symbios-shape](https://github.com/TheJanusStream/symbios-shape) does this per shape, so an edit re-rolls only its own branch.
- Lipp et al. keep and deform a block's lots when the block changed little, and rebuild them past a threshold. This can wait until after the first version.
- Street edits will still move everything below them in that District. No source solves this fully.

## Rule languages worth learning from

| Language | Learn | Avoid |
|---|---|---|
| **CGA** (CityEngine, closed source) | [Splits](https://doc.arcgis.com/en/cityengine/latest/cga/cga-split.htm) with fixed, relative and flexible sizes plus repeat. [Annotations](https://doc.arcgis.com/en/cityengine/latest/cga/cga-annotations.htm) that declare range, group and description, so the file defines its own sliders. [Styles](https://doc.arcgis.com/en/cityengine/latest/help/help-rules-styles.htm): one set of rules, with named variants that override values and extend each other | Its size, and import rules where a value of the same name silently [flows into the imported file](https://doc.arcgis.com/en/cityengine/latest/cga/cga-import-keyword.htm) |
| **Unreal PCG grammar** ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-shape-grammar-with-pcg-in-unreal-engine)) | One short line describes a row: sequence, repeat, weighted choice, first-that-fits. Sizes sit in a separate table | Each line covers one direction only |
| **symbios-shape** (Rust, MIT) | Closest permissive model: CGA-like, with inheritance, seeds per shape, a random pick that is remembered by name, and limits against endless rules | Very young, one star; do not depend on it |
| **[ShapeML](https://github.com/stefalie/shapeml/blob/master/docs/reference.md)** (C++, GPL-3.0) | Separates constants from parameters that show up in the interface; weights and conditions on a rule | Copying any code |
| **[Edifice](https://github.com/DonBeleren/edifice)** (non-commercial licence) | Editor behaviour: wait for a pause in typing, keep the last good model, show an error only if it stays | Copying any code |
| **SELEX** ([DOI](https://doi.org/10.1109/TVCG.2018.2877614) [abstract]) | Choosing shapes by a condition instead of by name | Full generality in version 1 |

What this suggests for issue 10:

1. **Data with short expressions** fits best [estimate]. Streets, blocks and lots need only a technique name and numbers. Placement and façades need a compact split notation.
2. **Chance:** weighted choice, plus a named pick that stays the same across one building.
3. **Conditions:** a fixed list of facts, such as street side, party wall, corner, lot width, storey and distance to the centre. No free queries.
4. **Sliders:** range, step, unit and description next to the value in the Rule File.
5. **Variants:** named variants that override values inside one Era.
6. **Errors:** line and reason, with the last good result kept on screen.
7. **Limits:** a maximum depth and shape count, so that a bad rule cannot hang the app.

## Open-source code and licences

Checked in December 2026 on GitHub or in the licence files. This is a developer's reading, not legal advice.

**Fits an MIT project** (keep the notices):

| Code | Licence | Use |
|---|---|---|
| [Clipper2](https://github.com/PolyClipping/Clipper2), C++ | BSL-1.0 | Insets, strips, Booleans. **Use directly**, from this new home: the [original repository](https://github.com/AngusJohnson/Clipper2) was archived when its author handed the library over in 2026 |
| [earcut.hpp](https://github.com/mapbox/earcut.hpp), C++ | ISC | Triangles from polygons. **Use directly** |
| [GeometricTools](https://github.com/davideberly/GeometricTools), C++ | BSL-1.0 | Minimal cycle basis for blocks |
| [Boost.Polygon](https://github.com/boostorg/polygon), C++ | BSL-1.0 | Integer Voronoi, if needed |
| [StraightSkel](https://github.com/IGITUGraz/StraightSkel), C++; [kendzi-math](https://github.com/kendzi/kendzi-math), Java | MIT; BSD-3 | Skeleton reference |
| [citygen](https://github.com/t-mw/citygen), TypeScript; [citygen-godot](https://github.com/t-mw/citygen-godot), GDScript | MIT | Small, readable street growth |
| [obb-parcelling](https://github.com/stavguo/obb-parcelling), GDScript | MIT | Recursive lot cut |
| [Procedural-Cities](https://github.com/magnificus/Procedural-Cities), C++ for Unreal | MIT | Thesis code, for ideas |
| [symbios-shape](https://github.com/TheJanusStream/symbios-shape), Rust; [cgajs](https://github.com/gromgull/cgajs), JavaScript | MIT; Apache-2.0 | Rule language and parser reference |
| [Merrell's graph grammars](https://github.com/merrell42/Procedural-Modeling-Using-Graph-Grammars), C++ with a Godot plugin | MIT | Experiments only; see the patent note |

**Read, but do not copy into the project:**

- GPL-3.0: [TownGeneratorOS](https://github.com/watabou/TownGeneratorOS), [ShapeML](https://github.com/stefalie/shapeml), [libcity](https://github.com/pazdera/libcity), and [CGAL's straight skeleton](https://github.com/CGAL/cgal) (or a commercial licence).
- AGPL-3.0: [phiresky/procedural-cities](https://github.com/phiresky/procedural-cities).
- LGPL-3.0: [MapGenerator](https://github.com/ProbableTrain/MapGenerator), a good tensor field example.
- MPL-2.0: [procedural_city_generation](https://github.com/josauder/procedural_city_generation) and [CDT](https://github.com/artem-ogre/CDT). Usable as separate files under their own licence.
- CeCILL: [SimPLU3D](https://github.com/SimPLU3D/simplu3D), the building-law optimiser.
- Non-commercial: Edifice.
- No licence found, so no permission: [CGAShapeGrammar](https://github.com/gnishida/CGAShapeGrammar).

**Patent note.** [US 12,437,478 B2](https://patents.google.com/patent/US12437478B2/en) covers generating graph grammars automatically from shapes. It was granted in October 2025 and names Merrell as inventor. I read the summary page, not the claims. An MIT licence does not clearly settle patents, so get advice before shipping rules learned from examples. Hand-written split rules do not appear to be its subject.

## Uncertainties

1. **Placement for Gründerzeit and Contemporary is unproven.** The operations exist; a rule set that looks right does not. This is the biggest risk, and only the prototypes can settle it.
2. **Street quality is hard to judge by numbers.** Kim et al. list a likeness measure as an open problem. Tests over hundreds of seeds can prove that a street network is valid, not that it is believable.
3. **The recursive site cut for streets is my simplification** of published splitting methods. No source shows it on German Districts.
4. **Speed figures for this project are estimates** until a prototype is measured.

Questions the map may need to hold:

- What should stay in place when someone edits a street rule live?
- Does the project rule out grammars learned from examples, given the patent?

## Recommendation per step

Build a chain of fixed steps in C++. Each Rule File picks a technique per step from a fixed set and supplies its numbers. Grammar rules start at placement.

| Step | Recommendation | Grammar? | Runner-up, and why it lost |
|---|---|---|---|
| **Settlement plan** | Plan in code: centre, main roads, Districts outwards in phases, obstacles. A short list of growth events sets the Eras | No | Growth simulation: minutes instead of moments, and small edits change the whole place |
| **Streets** | Two techniques behind one interface: guided growth for Pre-industrial; recursive site cut for Gründerzeit and Contemporary. Shared checks for snapping, angles and obstacles. Later Districts continue older streets | No; numbers only | Tensor fields: strong for planned Districts but weak for villages, and harder to steer from a text file. Add them later if curved grids look poor |
| **Blocks** | Closed faces of the street graph, inset by street width | No | Block templates: need a solver and fit irregular sites badly |
| **Lots** | A choice per Era: plot series or skeleton for Pre-industrial, strip along the street for Gründerzeit, no cut or recursive cut for Contemporary | No; a named choice with numbers | Recursive cut everywhere: simplest, but it loses the courtyard interior and the village strip. Keep it as the fallback when another cut fails |
| **Building placement** | Perimeter split and wing shapes, plus templates for freestanding buildings. Party walls, storeys and eaves are fixed here | **Yes** | Optimisation under building law: about 37 s per lot, and the result is hard to foresee |
| **Buildings** | A small split grammar of about ten operations. Context arrives as data, without queries to other buildings. Roofs come from a C++ algorithm the rules can call | **Yes** | Fixed building types with parameters: quicker to write, but each new type needs a programmer, which defeats editable rules. A sound first prototype |

Not recommended at any step for version 1: learned layouts (no training data for these Eras, nothing to edit), graph grammars from examples (slow, hard to control, patent question) and tile solvers (grid-bound, can fail).
