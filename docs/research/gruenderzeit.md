# What makes a Gründerzeit District

Research for the **Gründerzeit** Era (about 1870 to 1914). The numbers are meant for a Rule File and for a 2D plan of two places: a dense centre and a residential area, a few hundred Main Buildings each.

Checked on 23 December 2026.

**How to read the tables**

- **Origin**: `law` = building law or a local building ordinance of the time. `practice` = planning handbook or habit of the time. `example` = one real building or place. `measured` = measured for this file from OpenStreetMap (see [Measurements](#measurements)). `estimate` = my own estimate.
- **Sure**: high = read in the source and it fits the other sources. Medium = one source only, a measurement, or a scan that is hard to read. Low = an estimate or an indirect source.
- Numbers in square brackets point to the source list at the end.
- "Wall to wall" is the distance between the fronts of the buildings on both sides of a street, so it includes front gardens.

## The short version

There is no single Gründerzeit building form. There are three kinds of District, and the size of the town changes the storeys. The street, the closed row and the building line are what they share.

| | Dense tenement District | Middle-class rows | Villa area |
|---|---|---|---|
| Example | Leipzig Südvorstadt, Magdeburg Stadtfeld. Extreme: Berlin, Helmholtzplatz | Bonn Südstadt | Berlin, Lichterfelde West |
| Edge of the block | Closed | Closed, narrow buildings | Open, gaps on both sides |
| Storeys | 4 (3 to 5), Berlin 5 | 3 (2 to 4) | 2 (up to 3) |
| Frontage of a building | 17 to 18 m | 8 m | 14 m, on a lot of 15 to 25 m |
| Behind the front building | Side wings, rear buildings, paved courtyard | Short rear wing, garden | Garden |
| Front garden | None, or up to 3 m | None to 5 m | 5 to 10 m |
| Share of the block under buildings | 50 % (45 to 60) | about 48 % | about 27 % |

The numbers are explained in the tables below. The front garden row mixes law, examples and estimates.

**Berlin is the exception, not the model.** Around 1900 a lot in Berlin held 77 people on average. In Munich it was 34, in Stuttgart 23, in Cologne 17 [2]. The Berlin blocks measured here are about twice as large as the ones in Leipzig, Magdeburg or Wittenberge [M1 to M8]. Chains of two or three rear courtyards belong to Berlin-size blocks only.

## Streets

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Pattern | Grid of straight streets, some diagonals that meet at a star-shaped square | From strict grid (Leipzig) to bent grid (Heidelberg, Wittenberge) | example, Magdeburg [10]; measured: blocks fill 98 % of their bounding rectangle in Leipzig, 80 to 89 % elsewhere | high |
| Side street, legal width between building lines | 12 to 15 m | 12 to 20 m | law, Prussian rules of 1876: at least 12 m, read in [2] | high |
| Secondary traffic street | 20 m | 20 to 30 m | law, same rules [2] | high |
| Main traffic street | 30 m | 30 m and more, ring boulevards up to 100 m (Cologne) | law, same rules; example [2] | high |
| The same three classes in a middle-sized town | 12, 20, 26 m | 10 to 14, 15 to 25, 20 to 30 m | practice [2] | medium |
| Closed development in Saxony, also small towns and villages | 12 m, or 17 m with heavy traffic | down to 8 m for open development without through traffic | law, Saxon building act of 1900, § 18, read in [2] | high |
| Wall to wall, all streets of a District | 18 to 23 m | medians: Wittenberge 18, Bonn 19, Heidelberg 20, Leipzig 21, Berlin 22, Magdeburg 23, Hamburg 29, Lichterfelde West 34 m | measured | medium |
| Distance between junctions | 105 to 120 m | medians 87 m (Heidelberg) to 119 m (Berlin), villa area 132 m; single values mostly 40 to 250 m | measured | medium |
| Longest straight street | 25 times its width | up to 40 or 50 times if the width changes or it bends; not over 1 km | practice [2] | medium |
| Split pavement : carriageway : pavement | 1/4 : 1/2 : 1/4 in quiet streets | 1/5 : 3/5 : 1/5 in busy streets | practice [2] | medium |
| Pavement | 3 to 4 m | from 1.5 m in small residential streets | practice [2] | medium |
| Street trees | None below 16 m. One row from about 20 m, two rows from 22 to 26 m, middle promenade from 30 m | one tree every 5 to 10 m, at least 5 m from the fronts | practice [2] | medium |
| Share of land for streets and squares | 35 % | 20 to 50 % | practice [2] | high |

Two notes for the grammar:

- 26 m is a natural upper limit for ordinary streets in Prussia. The owners on both sides paid for the street, but for no more than 13 m each [1]. Wider streets cost the town money.
- The Berlin widths cluster at about 19, 22.5 and 26.5 m [M1]. A discrete list of widths looks more real than a random width. (My own reading of the measurement.)

### Squares

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Form | One block of the grid left empty, streets on all sides | Star-shaped junction where diagonals meet | example, Magdeburg: three whole blocks were kept free for green [10] | high |
| Size | 4,000 to 5,000 m² | up to 28,000 m² (Cologne, 120 × 232 m) | practice and examples [2] | medium |
| Depth in front of a church or public building | 1.5 to 2 times the building height | at least the building height | practice [2] | medium |
| How many | One per 10 to 20 blocks | | estimate | low |

## Blocks and lots

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Block for tenements and shops | 120 × 60 m | 100 to 300 m long, 50 to 120 m deep | practice [2] | high |
| Block for small workers' dwellings | 100 to 150 × 35 to 50 m | | practice [2], scan hard to read | medium |
| Block for single-family buildings | 160 × 80 m | up to 200 × 100 m if open | practice [2] | high |
| Block as built, between building fronts | 140 to 190 × 80 to 95 m, 0.8 to 1.5 ha | medians: Heidelberg 135 × 80, Wittenberge 139 × 86, Leipzig 146 × 86, Hamburg 148 × 83, Magdeburg 187 × 84, Bonn 193 × 96 m | measured | medium |
| Block as built, **Berlin** | 231 × 112 m, 2.6 ha | half of them 1.8 to 3.1 ha. Planned blocks elsewhere in the city: 200 to 400 × 150 to 250 m [4] | measured; example | medium |
| Block as built, villa area | 239 × 169 m, 2.4 ha | half of them 1.8 to 4.0 ha | measured, Lichterfelde West | low, 12 blocks |
| Smallest useful block | 5,000 m² | | practice [2] | medium |
| Lot, tenement building | 18 m wide, 30 to 40 m deep | 9 to 40 m wide, 15 to 100 m deep | practice [2] | high |
| Lot, tenement building, **Berlin** | 70 to 80 m deep | | example, Eberstadt p. 91 [4] | high |
| Lot, row house | 6.5 to 10 m wide, 28 to 35 m deep | from 4.8 m wide, 20 to 50 m deep | practice [2] | high |
| Lot, villa | 15 to 20 m wide, 30 to 50 m deep | rich colonies 20 to 25 × 80 to 110 m or 40 × 90 m (Neubabelsberg [15]) | practice [2]; example | high |
| Main Buildings per block | 14 to 16 | Heidelberg and Wittenberge 11, Leipzig and Hamburg 14, Magdeburg 16, villa area 20, Berlin 23, Bonn 30 | measured | medium |
| Share of the block under buildings | 50 % | medians: Wittenberge 46, Magdeburg 47, Bonn 48, Leipzig 50, Heidelberg 51, Hamburg 58, Berlin 59, villa area 27 % | measured, state of today | medium |
| Share of a lot that may be built on | two thirds | Berlin 1887: 2/3 [5]. Inner cities in general about 75 %, stepped down to 30 % in outer zones [4] | law | high |
| Corner of the block | Cut off at 2 to 4 m | 5 to 15 m at sharp corners | practice [2] | medium |

The lots run at right angles to the street. Where two rows of lots meet in the middle of the block, their back boundaries form one line. (Estimate from the lot and block sizes: 2 × 30 m = 60 m.)

## Buildings

### Height and storeys

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Height of the front | Not higher than the street is wide | A minimum of 10 or 12 m is always allowed, 20 or 22 m is the ceiling (Munich, Berlin, Düsseldorf). Frankfurt, Stuttgart, Cologne and Hamburg allowed 3 to 6 m more than the street width | law, read in [2], confirmed for Berlin in [3] and for Germany in general in [4] | high |
| Storeys, big city | 4 | 3 to 5. Tagged most often: Leipzig 4 then 5, Magdeburg 4 then 3, Hamburg 4 and 5 | measured | medium |
| Storeys, **Berlin** | 5 | 321 of 334 tagged buildings have 5 | law since 1887 [5]; measured | high |
| Storeys, Magdeburg | 5 until 1893, then 4 and at most 20 m; 3 in streets up to 9 m wide | | law [8] | high |
| Storeys, Saxony | 3 in rural places and villa areas, 4 elsewhere | 5 only in inner districts of big cities | law of 1900 [2] | high |
| Storeys, middle-sized town | 3 to 4 | Tagged most often: Bonn 3, Heidelberg 4 then 3 | measured | medium |
| Storeys, small industrial town | 2 | 1 to 3, single buildings with 4 | measured, Wittenberge | medium |
| Storey heights, tenement with 5 storeys | 3.8 m ground floor, 3.65 m first and second, 3.5 m third, 3.3 m fourth upper floor | up to 4.0 m [18]. Smallest legal clear height about 3.0 m [2] | example, Magdeburg 1893 [7] | high |
| Pavement to cornice | 17 m with 4 storeys | 13 to 22 m | example, Magdeburg: 17.25 m [7] | medium |
| Ground floor above the street | About 1 m if there are dwellings, level with the street if there are shops | two villas: 1.25 and 1.70 m | example, villas in Magdeburg [9]; the rest is an estimate | low |

### Footprint and position

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Position | Front exactly on the building line, all buildings of a street in one line | | law: no building in front of the line [1] | high |
| Distance to the neighbour, closed row | 0 m, blank fire walls on both sides | | law and practice [2] | high |
| Closed part of a street side | 80 to 100 % | medians: Berlin 100, Hamburg 97, Bonn 94, Leipzig 89, Magdeburg 83, Heidelberg 81, Wittenberge 71 %. War damage and later gaps are included | measured | medium |
| Frontage, tenement building | 18 m | medians: Berlin 18, Magdeburg 17.5, Leipzig 17, Hamburg 15.5 m; middle half 14.5 to 19.5 m | measured, fits the mean of 18 m in [2] | high |
| Frontage, three-window building | 8 m | middle half 7 to 10 m (Bonn). Bremen row houses 5.9 to 6.7 m [4] | measured; example | high |
| Frontage, middle-sized and small town | 12 m | middle half 9.5 to 16 m | measured, Heidelberg and Wittenberge | medium |
| Depth of the front building | 12 to 13 m | medians: Wittenberge 10.4, Hamburg and Magdeburg 12.0, Heidelberg 12.1, Bonn 12.7, Berlin 13.0, Leipzig 13.8 m. Trier 10 to 12 m [11] | measured; example | high |
| Why this depth | Two rooms, one to the street and one to the courtyard, with beams of about 6 m each | | example, Magdeburg [8] | high |
| Front garden, tenements | None in workers' streets | up to 3 m as a rule in Prussia | law [1], examples [7] [12] | high |
| Front garden, better streets | 5 m | 3 to 10 m. Saxony at least 4.5 m. Magdeburg at least 5 m in the open zone | law [2] [7]; practice [2] | high |
| Front garden, villa area | 7.5 m | Lichterfelde West 7.5 m today, first contracts asked for 10 to 24 m | example [14] | high |

### Behind the front building

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Plan types | Front only; front and one side wing (L); front and two side wings (U); front and detached rear building; front, side wing and rear building (C, closes to a box with the neighbour) | | example, plan types of Magdeburg [7] [8] | high |
| Mirrored neighbours | Side wings of two neighbours stand back to back or share one larger courtyard | | example [4] [8] | high |
| Side wing | 5 to 6 m wide, one room deep | | estimate | low |
| "Berliner Zimmer" | Dark corner room where the front building meets the side wing | Also outside Berlin | example, Magdeburg [8] | high |
| Rear building | 11 m deep, as many storeys as the front | second rear building only 5 m deep | example, Magdeburg [8] [9] | medium |
| Courtyard between front and rear building | 10 to 12 m deep | second courtyard 16 m | example, Magdeburg [8] [9] | medium |
| Smallest courtyard, Berlin 1853 | 5.34 × 5.34 m, room to turn a fire engine | | law [5] | high |
| Smallest courtyard, Berlin 1887 | 60 m², shortest side 6 m | | law [5] | high |
| Smallest courtyard, Berlin 1897 | 80 m², shortest side 6 m | 60 or 40 m² on small lots | law [3] | high |
| Depth rule, Berlin 1897 | First 6 m of the lot may be fully built on, from 6 to 32 m only 7/10 | the share behind 32 m is unreadable in the scan | law [3] | medium |
| Height of a rear building, Berlin 1897 | Depth of the courtyard in front of it plus 6 m | | law [3] | high |
| Gateway to the courtyard | One per building with a rear building, at least 2.3 m wide and 2.8 m high | | law, Berlin [5] | medium |
| Buildings not reached from a street, share of the block | 16 to 25 % | Bonn 11, Magdeburg 16, Hamburg 18, Leipzig 20, Heidelberg 21, Berlin 24, Wittenberge 25 % (there mostly sheds and workshops, my guess) | measured | medium |

Side wings and rear buildings are not Main Buildings, so they do not change the size of a Settlement.

### Open development

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Villa to side boundary | 4 to 5 m | 3 to 10 m | practice [2]. Law: Cologne 1901 5 m, and 10 m between buildings [2] | high |
| Gap between buildings in a villa area | 9 m | middle half 8 to 13 m | measured, Lichterfelde West | medium |
| Double villa | Two buildings share one wall, joint frontage up to 30 m | Magdeburg two tenements up to 40 m, rows of single-family buildings up to 60 m | law, Cologne [2], Magdeburg [7] | high |
| Villa footprint | 12 × 14 m | example 11.9 × 16.7 m | measured (median depth and frontage); example [9] | medium |
| Stuttgart gap | 2.87 m between tenement buildings that stand alone | up to 14 m in new or fine streets | law [2] | medium |

## Roofs and facades

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Roof form, closed row | Gabled with the eaves to the street, or mansard | hipped at corners | measured: gabled is the most frequent tag in every closed place but Berlin; example [11] [18] | medium |
| Roof form, tenement in a big city | Steep on the street side only, low slope or lean-to behind, hardly visible from the street | | example, Magdeburg: lean-to roof with a 2 m knee wall [7]; measured: "double saltbox" is the most frequent tag in Berlin and second in Leipzig and Hamburg | medium |
| Pitch, gabled or hipped | 35 to 45° | 30° and more | example, Trier bylaw: at least 30° [11]; the typical value is an estimate | medium |
| Pitch, mansard | lower part 70°, upper part 30° | lower 65 to 80°, upper 20 to 40° | example, Trier [11] | medium |
| Legal envelope | Roof stays within a line of 45° from the highest permitted cornice | up to 60° | law [2] [3] | high |
| Window axis | 2.7 m | 2.2 to 3.3 m | worked out from the frontage of three-window and four-window buildings in [2] | medium |
| Windows per floor | 6 or 7 on 18 m, 3 on 8 m | 10 on a wide building [7] | worked out from the two rows above | medium |
| Window shape | Upright, divided, same axis on all floors | | example, Hamburg [12] | high |
| Horizontal order | Rusticated base, joined middle floors, top floor or mezzanine under a strong cornice | | example, Magdeburg [7] | high |
| Bays and balconies | From the first upper floor, at most 1.3 m deep, at most a third of the width | in Berlin only on streets over 15 m | law [2] [5] | high |
| Ground floor, main streets and corners | Shops, and a pub at the corner | the corner example has four shops and a pub on 39 × 25 m | example, Magdeburg [7] | high |
| Ground floor, side streets | Raised dwellings with a gateway | workshops in the courtyard | example, Magdeburg [8] | high |
| Corner building | Taller accent: bay, small tower or gable, entrance at the cut-off corner | | example, Bonn [13]; tower and entrance are an estimate | medium |
| Front garden fence | Wall of 20 to 50 cm with an iron railing up to 1.1 m | | practice [2] | medium |

## Special buildings and open space

| Feature | Typical | Range | Origin and source | Sure |
|---|---|---|---|---|
| Church | Alone on a square or an own small block, on the axis of a street | site 30 × 50 to 40 × 70 m | practice [2] | high |
| How many churches | 1 or 2 per 0.8 km² | 1 to 3 | measured, count of buildings tagged as a church in eight places, any age | low |
| School | In the row of the street or behind it in the block, one large lot | about 5,000 m² for a grammar school | practice [2]; the position inside the block is an estimate | medium |
| Town hall, court, post office | In the street line, at a corner or next to a park, near the centre in small towns | | example, Magdeburg [10]; practice [2] | medium |
| Market hall | 3,000 m² | | practice [2] | medium |
| Station | At the edge of the town of that time. The new District fills the land between the old centre and the station | | example, Wittenberge [17]; Trier grew when its station moved [11] | high |
| Factories | At the railway, in blocks of 100 × 200 m and more | | practice [2] | medium |
| Green | Tree-lined main streets and one or a few garden squares. No green between the tenements | villa areas: private gardens | example [10] [14] | high |

## What changes with class and town size

| | Workers | Middle class | Villas |
|---|---|---|---|
| Lot | full depth used, 1 to 2 rear buildings | rear wing and garden | 15 to 25 m wide, large garden |
| Front garden | none | none to 5 m, low fence | 5 to 10 m |
| Facade | plain, repeated, no or few bays | bays, balconies, rich plaster | all four sides designed |
| Trees in the street | few | often | nearly always |
| Place in the town | near factories, station and railway | between centre and park, wide streets | outer edge, near a park or a suburban station |

This table is a summary in my own words from [2], [4], [7], [10], [12], [13] and [14]. The last two rows are partly an estimate.

| | Big city | Middle-sized town | Small town |
|---|---|---|---|
| Example | Leipzig, Magdeburg | Bonn, Heidelberg | Wittenberge, 20,600 people in 1910 [17] |
| Storeys | 4 to 5 | 3 to 4 | 2 (1 to 3) |
| Frontage | 17 to 18 m | 8 to 12.5 m | 12 m |
| Depth of the front building | 12 to 14 m | 12 to 13 m | 10.4 m |
| Closed part of a street side | 83 to 89 % | 81 to 94 % | 71 % |
| Junction spacing | 105 to 118 m | 87 to 111 m | 98 m |

A small town keeps the street grid and the block size. It loses storeys, rear dwellings and closed rows.

### Regional differences

- **Berlin**: large blocks, 5 storeys, several courtyards in a row [4] [5] [6]. Outside the ring railway there is a calmer type with 4 storeys, front gardens and one garden courtyard [6].
- **Hamburg**: tenements with deep slots between comb-like rear wings, and rows of small buildings ("Terrassen") at right angles to the street inside the block [12].
- **Rhineland and Bremen**: narrow row houses with three windows instead of tenements [4] [13].
- **Stuttgart**: apartment buildings that stand alone with narrow gaps [2].
- **Heidelberg**: the 1891 plan mixed open development inside with closed rows at the edges. I saw this only in a search result, the article was not open to me.
- **Munich**: from 1904 to 1979 a plan with nine, later ten, steps fixed the type and volume for every street [16]. I did not find the numbers of the 1904 steps.

## Reference places

| Place | Size | Good example of |
|---|---|---|
| Leipzig, Südvorstadt | big city | The default dense District: strict grid, blocks of 146 × 86 m, 4 to 5 storeys |
| Berlin, Helmholtzplatz | capital | The extreme: blocks of 2.6 ha, 5 storeys, rear courtyards. Do not use it as the default |
| Bonn, Südstadt | middle-sized town | Middle-class rows: 8 m wide, 3 storeys, gardens in the block |
| Wittenberge | small industrial town | How the Era looks in a small town: same blocks, 2 storeys, station as the magnet |
| Berlin, Lichterfelde West | suburb of villas | Open development: 7.5 m front gardens, gaps of 9 m, 2 storeys |

Magdeburg Stadtfeld, Heidelberg Weststadt and Hamburg (around Hoheluft and Generalsviertel) were measured as a cross-check.

## Starting values for the two plans

These sets are my own estimate, put together from the tables, so that lots, blocks and streets fit each other.

| | Dense centre | Residential, rows | Residential, villas |
|---|---|---|---|
| Block | 120 × 60 m | 160 × 70 m | 200 × 80 m |
| Lot | 18 × 30 m | 8 × 35 m | 20 × 40 m |
| Side street, main street (building line to building line) | 15 m, 22 m | 13 m, 20 m | 12 m plus front gardens |
| Front garden | 0 m | 3 m | 7.5 m |
| Main Building | 18 × 12.5 m | 8 × 12.5 m | 12 × 14 m |
| Storeys | 4 | 3 | 2 |
| Rear | side wing 5.5 × 12 m on most lots, rear building on lots of 45 m and deeper | rear wing 4 × 5 m | none |
| Main Buildings per block | about 13 | about 40 | about 20 |
| Blocks for 300 Main Buildings | 23 | 8 | 15 |

Check on the dense set: front building and side wing cover 291 of 540 m², or 54 %. That is within the measured 46 to 59 % and below the legal two thirds. With streets of 15 m, streets take 29 % of the land. With some streets of 22 m and one square the share gets close to the 35 % that Stübben calls a good mean [2].

## Rules that make a plan recognisable

Most important first. **[law]** = straight from building law. **[practice]** = planning habit of the time.

1. Every building stands with its front exactly on one common building line. Nothing projects over it but bays and balconies. **[law]**
2. Buildings touch their neighbours, so the block has a closed edge and a hollow middle. Only villa areas have gaps. **[law sets which streets are open]**
3. Streets are straight and form a grid with blocks of about 120 to 190 × 60 to 95 m. A junction comes every 90 to 120 m. **[practice]**
4. A front is never higher than the street is wide, with 12 m always allowed and 22 m as the ceiling. This gives 4 storeys in a big city, 5 in Berlin, 3 or 4 in a middle-sized town and 2 in a small one. **[law for the height]**
5. The lots are narrow and deep, at right angles to the street: 18 × 30 to 40 m for tenements, 8 × 30 m for row houses. **[practice]**
6. The front building is always 12 to 13 m deep, whatever its width. **[practice]**
7. Side wings and rear buildings grow into the lot until two thirds are covered. A courtyard of at least 60 m² with no side under 6 m stays free. **[law, Berlin numbers]**
8. Streets come in three fixed widths: 12 to 15 m, about 20 m, 30 m and more. Trees appear from about 20 m. **[law for the widths, practice for the trees]**
9. Block corners are cut off at 2 to 4 m. The corner building is the most decorated one and has a shop or a pub. **[practice]**
10. Squares are empty blocks of the grid. The church stands alone, at the end of a street axis. **[practice]**
11. Front gardens show class: none for workers, 3 to 5 m for better streets, 5 to 10 m for villas. The depth is the same along the whole street. **[law, up to 3 m as a rule in Prussia, at least 4.5 m in Saxony]**
12. The District lies between the older centre and the railway station. **[practice, seen in the examples]**

## What I could not settle

- **Lot widths and depths are the weakest link.** They come from one handbook of 1907. OpenStreetMap has buildings, not lots, so I could check the frontage but not the depth.
- The numbers in the ordinances of Leipzig, Hamburg (1882) and Munich (1904) were not open to me. The building law in this file is Prussian and Saxon, with single rules from Cologne, Stuttgart and Magdeburg.
- Sources disagree about the heights in the Berlin ordinance of 1853, so I left them out.
- [2], [3] and parts of [4] are scans that I read as machine-read text through a reading tool. Numbers that were garbled are left out or marked. Check a number in the scan before you quote it elsewhere.
- For very small places I have law (Saxony), but no measured village extension of this Era.

## Measurements

Source: © OpenStreetMap contributors, data under the Open Database License, [openstreetmap.org/copyright](https://www.openstreetmap.org/copyright). Read on 23 December 2026 through public Overpass servers. Only derived numbers are in this file.

| | Place | Centre (lat, lon) | Extract |
|---|---|---|---|
| M1 | Berlin, Helmholtzplatz | 52.5425, 13.4185 | 900 × 900 m |
| M2 | Leipzig, Südvorstadt | 51.3205, 12.3722 | 900 × 900 m |
| M3 | Magdeburg, Stadtfeld | 52.1293, 11.6075 | 900 × 900 m |
| M4 | Bonn, Südstadt | 50.7265, 7.1025 | 900 × 900 m |
| M5 | Heidelberg, Weststadt | 49.4020, 8.6850 | 900 × 900 m |
| M6 | Wittenberge | 52.9985, 11.7520 | 1000 × 1000 m |
| M7 | Berlin, Lichterfelde West | 52.4335, 13.3065 | 900 × 900 m |
| M8 | Hamburg, Generalsviertel | 53.5825, 9.9685 | 800 × 800 m |

How it was measured:

- A script walked along the centre line of every street and looked to both sides at right angles, up to 60 m. The first 18 m next to a junction were left out.
- Wall to wall is the sum of both distances, every 5 m, when both sides have a building within 30 m.
- Frontage is the length of street along which the same building is the first one hit. Corner buildings are left out. Depth is how far the ray stays inside that building, without rear wings.
- The closed part is the share of the street side with a building within 30 m.
- A block is the area between streets, minus half the median wall-to-wall width on every side. Length and depth are the sides of the smallest rectangle around it. Because front gardens count as street here, blocks with front gardens are a little larger in reality.
- The extracts hold everything that stands there today, with buildings from before and after the Era. Medians are less affected by that than the ranges. Storeys and roof forms are tagged on a part of the buildings only.

| Median | M1 | M2 | M3 | M4 | M5 | M6 | M7 | M8 |
|---|---|---|---|---|---|---|---|---|
| Junction spacing, m | 119 | 118 | 105 | 111 | 87 | 98 | 132 | 106 |
| Wall to wall, m | 22.4 | 21.2 | 22.6 | 19.3 | 19.9 | 18.3 | 34.1 | 29.4 |
| Frontage, m | 18.0 | 17.0 | 17.5 | 8.0 | 12.5 | 12.0 | 14.0 | 15.5 |
| Depth of the front building, m | 13.0 | 13.8 | 12.0 | 12.7 | 12.1 | 10.4 | 11.9 | 12.0 |
| Closed part of a street side, % | 100 | 89 | 83 | 94 | 81 | 71 | 59 | 97 |
| Net block area, ha | 2.56 | 1.28 | 1.10 | 1.49 | 0.81 | 1.02 | 2.42 | 1.02 |
| Block length × depth, m | 231 × 112 | 146 × 86 | 187 × 84 | 193 × 96 | 135 × 80 | 139 × 86 | 239 × 169 | 148 × 83 |
| Under buildings, % | 59 | 50 | 47 | 48 | 51 | 46 | 27 | 58 |
| Blocks measured | 14 | 28 | 16 | 22 | 33 | 35 | 12 | 18 |
| Buildings with a frontage | 343 | 443 | 302 | 903 | 446 | 556 | 327 | 377 |

## Sources

1. Prussian street and building line act of 2 July 1875 (Fluchtliniengesetz), §§ 1, 11, 15. [Text at berlin.de](https://www.berlin.de/vermessungsaemter/geoinformation/mdb-dienstleistungsdatenbank-verm-preussisches_fluchtliniengesetz_1875_gs.pdf)
2. J. Stübben, *Der Städtebau*, 2nd edition, 1907 (Handbuch der Architektur IV.9). Lots and buildings pp. 9 to 27, public buildings pp. 44 to 57, blocks pp. 54 to 59, street widths and heights pp. 69 to 76, cross-sections pp. 84 to 85, squares pp. 140 to 200, ordinances pp. 404 to 416, laws of Prussia, Saxony, Hesse and Cologne in the appendix. Page numbers can be off by a page or two. [Scan at archive.org](https://archive.org/details/bub_gb_iONLAAAAMAAJ)
3. C. Baltz, *Preußisches Baupolizeirecht*, 1905, with the Berlin building ordinance of 15 August 1897, §§ 2 and 3, about pp. 214 to 248. [Scan at archive.org](https://archive.org/details/preussischesbaup00balt)
4. R. Eberstadt, *Handbuch des Wohnungswesens und der Wohnungsfrage*. 4th edition, pp. 91 and 241: [scan at archive.org](https://archive.org/details/bub_gb_LcJLAAAAMAAJ). 2nd edition, 1910, [§ 37 on tenements](https://noah.nrw/download/pdf/7730348.pdf) and [§ 41 on building ordinances](https://digital.ub.uni-paderborn.de/download/pdf/7730356.pdf)
5. Berliner Mieterverein, article on the Berlin building ordinances of 1853 and 1887, 2011. [Page](http://www.berliner-mieterverein.de/magazin/online/mm1211/121114a/)
6. Umweltatlas Berlin, urban structure 2010, description of the block types. [Page](https://www.berlin.de/umweltatlas/nutzung/stadtstruktur/2010/kartenbeschreibung/)
7. Stadtplanungsamt Magdeburg, *Stadtfeld Süd*, second part. [PDF](https://magdeburg.de/media/custom/698_5688_1.PDF)
8. Stadtplanungsamt Magdeburg, *Stadtfeld Süd*, first part. [PDF](https://magdeburg.de/media/custom/698_5687_1.PDF)
9. Stadtplanungsamt Magdeburg, brochure on Sudenburg, second part. [PDF](https://magdeburg.de/media/custom/698_5221_1.PDF)
10. Stadtplanungsamt Magdeburg, *Südwestliche Stadterweiterung*. [PDF](https://magdeburg.de/media/custom/698_5628_1.PDF)
11. Stadt Trier, design bylaw for the Gartenfeld with its justification, 2020. [PDF](https://www.trier.de/File/gss-gartenfeld-begruendung.pdf)
12. Bezirksamt Eimsbüttel, Hamburg, design guide for building in existing areas. [PDF](https://www.hamburg.de/resource/blob/59920/8f382c643e7c5c4f74deb3a67a216859/d-erhvo-millieu-gestaltungsrichtlinien-data.pdf)
13. KuLaDig, Landschaftsverband Rheinland, Bonn-Südstadt. [Page](https://www.kuladig.de/Objektansicht/O-67459-20130613-2)
14. Bezirksamt Steglitz-Zehlendorf, Berlin, justification of the development plan 6-9B, 2017. [PDF](https://www.berlin.de/ba-steglitz-zehlendorf/politik-und-verwaltung/aemter/stadtentwicklungsamt/stadtplanung-und-denkmalschutz/stadtplanung/bebauungsplanung/begruendung/170217_begruendung_6-9b_abschluss.pdf)
15. Landeshauptstadt Potsdam, article on the villa colony Neubabelsberg. [PDF](https://www.potsdam.de/system/files/documents/die_villen_und_landhauskolonie_neubabelsberg.pdf)
16. Landeshauptstadt München, Lokalbaukommission, *Bereiche mit Gartenstadtcharakter*, 2021. [PDF](https://lhm.muenchen.swm.de/dam/jcr:135dd8a0-a9a5-4662-92ac-551f4513d13e/gartenstadt_2021_web.pdf)
17. Wikipedia (German), Wittenberge: population table and town history. [Page](https://de.wikipedia.org/wiki/Wittenberge)
18. Baunetz Wissen, building ages: Gründerzeit and turn of the century. [Page](http://www.baunetzwissen.de/bauen-im-bestand/fachwissen/baualtersstufen/baualterstufe-gruenderzeit-jahrhundertwende-148198)
