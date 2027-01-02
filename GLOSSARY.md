# City Grammar

Generates believable places, from a small village to a borough of a big city, out of rules that differ by Era. This glossary covers the language around those places and what they are made of.

## Language

### Places

**Settlement**:
Any generated place, whatever its size. Village, town and **Borough** are kinds of Settlement.
_Avoid_: City (for a generated place), map, world

**Borough**:
A Settlement that is a piece of a larger city, generated without the rest of that city. Its streets continue past its edge.
_Avoid_: Quarter, neighbourhood

**Surroundings**:
The pale streets, **Blocks** and plain buildings drawn beyond the edge of a **Borough**, to show that the city goes on. They are not part of the **Layout**, and their buildings never count as **Main Buildings** of the Borough.
_Avoid_: Context, background

**District**:
A part of a **Settlement** built in one **Era** and one **District Kind**. A Settlement grows outwards District by District, so it can mix Eras.
_Avoid_: Quarter, zone, ward

**District Kind**:
One of the patterns an **Era** builds, such as dense tenements, middle-class rows or villas in the **Gründerzeit**.
_Avoid_: District type, use, class

**Old town centre**:
A **District** whose **District Kind** has a market square among its **Amenities**: the small District a town grew from. The market square decides it, never the District Kind's name. On its corner **Lots**, buildings are at most 12 m long along each street.
_Avoid_: Old town (that is the **Era**), historic centre

**Phase**:
One stretch of a **Settlement**'s growth, with one **Era** and a target number of **Main Buildings**. It adds one or more **Districts** and never changes the older ones.
_Avoid_: Stage, step, period

**Rank**:
How important a place is when a **Phase** ends: village, small town, middle-sized town or big city. It follows from the number of **Main Buildings** unless someone sets it. A **Settlement** that began as a town is at least a small town, however small it is, and a **Borough** normally ranks as a big city.
_Avoid_: Size, level, class

**Region**:
The part of Germany a **Settlement** stands in, chosen once for all of it. Rules can depend on it, above all in the **Pre-industrial** **Era**, where farms and houses differ more by Region than by century.
_Avoid_: State, area, province

**Centre**:
The point where a **Settlement** starts to grow and its first **Main Streets** meet. A green, a market square or a church usually stands there. In a **Borough** it is an ordinary junction. A Settlement that starts with the village edge has no square, green or church there: its one Main Street runs through it.
_Avoid_: Middle, downtown, core

**Main Street**:
A street that leads outwards from the **Centre** and is there before the smaller streets of a **District**.
_Avoid_: Main road, highway, arterial

**Form of the Centre**:
How the **Centre** of a village is laid out, as `centre` in the `streets` of its **District Kind** says: `green`, where the road forks round a long green with a pond and joins again; `road`, one road through the village; or `crossing`, where **Main Streets** meet. The church stands on the green, or beside the road or the crossing. An **Old town centre** has a market square instead, the form `market`, with **Main Streets** round it and leaving it.
_Avoid_: Village type, layout

**Block**:
The land between streets, always inside one **District**. The railway or the edge of the District can take the place of a street. An **Amenity** can take a piece of one, right across it, which is then a Block of its own, with no street between it and the rest.
_Avoid_: City block, superblock

**Line**:
The river or the railway of a **Settlement**, where a rule holds for both: how far its middle lies from the **Centre**, on which side, and the land it takes. A Settlement has at most one of each. Where only one of them is meant, it is called the river or the railway. A line that a **Plan** draws or that a file holds is not one.
_Avoid_: Obstacle, barrier, route

**Bank**:
The land between the river and the nearest **Blocks**: a green strip or a quay, with a street along it.
_Avoid_: Shore, waterfront, embankment (that is the railway's)

**Passage**:
Where a street crosses the river or the railway: the land of the street on the water, which is a bridge, or on the railway, as wide as its embankment is or would be. In a village or a small town the street crosses the railway on the ground; from a middle-sized town on, and in every **Borough**, it passes under the embankment. A street that crosses a **Line** twice has two Passages.
_Avoid_: Crossing (that is a **Form of the Centre**), level crossing, underpass

**Station**:
Where the railway stops for the **Settlement**: a building beside the railway's land on the **Centre**'s side, the square in front of it, and the **Main Street** that leads to it along the front of the square. It stands where the railway comes nearest the Centre, away from a **Passage** and from the river. In the **Layout** its square is a **Block** with the **Amenity** station, taken whole by one **Lot**, and its building is the one **Main Building** on that Lot, with no rule that placed it. A row of trees stands along the front of the square, and a large square has two greens. The **Plan** and the 3D view show two platforms beside the tracks, which the Layout doesn't keep; in 3D the top of an embankment is wider along them.
_Avoid_: Depot, halt, terminus

**Lot**:
A piece of a **Block** that is built on as one property. A Block can also stay whole, as a single Lot.
_Avoid_: Plot, parcel, site

**Corner Lot**:
A **Lot** at a corner of a **Block**, where its street front turns by more than 45° towards the Block within 9 m. It takes a stretch of the front on both sides of the corner, so that a house fits there rather than slivers. A cut-off or rounded corner is one corner; an inward turn is none. The fact `lot.corner` of Placement is wider: it holds for every Lot whose own street front turns by more than 45°, also inwards and over more than 9 m, but for a Lot cut by a **Draw**.
_Avoid_: End lot, corner plot

**Corner land**:
What a corner of a **Block** of a later **Phase** loses to the street, and belongs to the land of the streets from then on, so that the houses beside it face it. A Block that stays whole as one **Lot**, as in `apartments` and `inner_city`, keeps its corners: its buildings stand round it in one ring. Where a Block is sharply pointed, it ends in a small square with two trees; its other corners that turn by more than 45° are cut off straight, so that the **Lots** still see one corner there. The small square is no **Amenity** and no **Open land**, but the **Plan** shows it in the colour of a square.
_Avoid_: Square (on its own), plaza, chamfer, bevel

**Short side**:
A side of a **Block**'s street front, between two corners, whose direction turns away from that of the Block's longest side by more than about 53°. It is decided by direction, not by length, and a Block whose front has fewer than four sides has none. The technique `strips` ends its **Lots** there after `short_side_depth`, and gives it none where that is 0.
_Avoid_: End side, narrow side

**Pair**:
Two neighbouring **Lots** that are mirror images of each other. A **Choice** per Pair is rolled once for both. A Lot without a partner is a Pair by itself.
_Avoid_: Twin, double lot, semi

**Draw**:
One step of dividing a side of a **Block** at the village edge into **Lots**: by chance, it gives a single house one Lot, a pair of semi-detached houses two Lots that are a **Pair**, or, first on two sides of the **District**, a small apartment building one wide Lot. Draws go on until they nearly fill the side, and are then scaled to fill it. Each Lot keeps what its Draw gave it, which Placement asks as `lot.cut_for`, and faces the street of its side, also where it reaches round a corner to a side street: it has no `lot.corner`.
_Avoid_: Roll (for the whole draw), pick

**Main Building**:
A building in its own right, not a shed, annex, side wing or rear building of another one. Several can share a **Lot**, churches and schools count too, and the size of a **Settlement** is counted in them.
_Avoid_: House (on its own), structure

**Bay**:
A name with two meanings, by the section of the Rule File it stands in. In `placement`, a small building that stands against the wall of another one and copies its storeys, heights and roof. It belongs to the **Main Building** it touches, or to the one that the side wing or rear building it touches belongs to. In `buildings`, a part of the facade in front of its piece of wall, from the second storey up, with slanted sides, windows and a small roof. It may stick out over the street, isn't part of the **Footprint**, and changes nothing in the **Layout**.
_Avoid_: Oriel, extension

**FlatBay**:
A **Bay** of `buildings` whose walls reach up to the top of its piece, under a flat roof of its own, so that a cornice can run on above it while the top storey keeps its window in the bay. The roof of a **Bay** rises to the top of its piece, and its walls end 0.5 m lower.
_Avoid_: Bay with a flat top

**Amenity**:
Something a **Settlement** has for everyone, not for one household, such as a square, a park, a church or a school. It takes a **Lot**, a **Block** or more, and its building, if it has one, is a **Main Building**. Its side wings and rear buildings, such as those of a court, belong to that **Main Building**, as on any other **Lot**, and become **Main Buildings** themselves only on a **Lot** that has none. On the **Plan**, its building has a colour of its own.
_Avoid_: Special building, public place, facility

**Open land**:
The land of a **Lot** or **Block** that no building stands on: green, courtyard, playground, garden or square, and the lines of walls.
_Avoid_: Free space, yard, unbuilt area

**Shared courtyard**:
The land inside a **Contemporary** **Block** that stays whole as one **Lot**, which all its buildings share: a lawn with trees, footpaths from the gaps in the edge, and a playground where one fits. On its own, "courtyard" means the kind of **Open land** behind or between the buildings of a Lot, as the **Shape** `Courtyard` makes it. A Shared courtyard has none of that kind: its land is green and playground.
_Avoid_: Courtyard (on its own), court, inner yard

**Footprint**:
The outline of a building on the ground, together with its storeys, eaves height, roof type and shared walls.
_Avoid_: Base, building outline

**Layout**:
The **Districts**, streets, **Blocks**, **Lots**, **Footprints** and **Open land** of a **Settlement**, with its river and railway, before anything is 3D.
_Avoid_: Plan (for what the drawing shows), map

**Part of buildings**:
The 3D buildings of one **District** that stand in the same square of the ground, joined into one mesh of at most 2 MB, or a single building that is larger. The app draws a **Settlement** Part by Part, and each knows which of its triangles belong to which **Main Building**. The squares are 90 m wide and counted from the **Centre**, and have nothing to do with a market square or with **Corner land**. A building belongs to the square where its zero point lies, and a square with too much gets several Parts. A piece of one building is no Part of buildings: `building.part` says which building of a **Lot** is meant, and a **Shape** is what the rules cut.
_Avoid_: Chunk, tile, batch

**Part of the ground**:
One mesh of at most 2 MB of the ground, the walls on open land, the river or the railway of a **Settlement**, which the app draws as it draws a **Part of buildings**. Each of the four is one Part, or is cut between triangles into several when it has more than 2 MB. The trees are no Part of the ground: they are copies of two tree models.
_Avoid_: Chunk, tile, batch

**Plan**:
The 2D drawing of a **Layout**, on screen or in a file. For a **Borough** it also shows the **Surroundings**.
_Avoid_: Layout (for the drawing), map

**Map**:
A **Plan** laid out to print, with a title, a legend, a scale bar and a north arrow. A Plan without them is not a Map.
_Avoid_: Sheet (one piece of paper), poster

**Preset**:
A ready-made **Settlement** to start from, with its seed, **Phases** and other settings. It holds no rules, so whatever **Rule Files** are in use apply to it too.
_Avoid_: Template, example

**Settlement File**:
The file that keeps what a **Settlement** is made from: its seed, **Phases** and other settings, and the **Rule Files** that were changed or added. Every version of City Grammar with the same first number makes the same **Layout** from it.
_Avoid_: Project, save, scene

### Rules

**Era**:
A period of city building with its own recognisable streets, lots and buildings, such as **Gründerzeit**.
_Avoid_: Period, style, theme, epoch

**Pre-industrial**:
The **Era** before about 1870: farms and houses along village roads, and the small **Districts** that towns grew from.
_Avoid_: Medieval, old town, historic

**Gründerzeit**:
The **Era** of roughly 1870 to 1914, when German cities grew by closed perimeter blocks with courtyards behind them.
_Avoid_: Wilhelminian, 19th century

**Contemporary**:
The **Era** of German quarters built since about 2000: opened-up blocks, flat roofs with set-back top floors, freestanding apartment buildings and green courtyards.
_Avoid_: Modern (in architecture it usually means the 1920s to 1970s)

**Rule File**:
The editable file that says how one **Era** builds. Changing it changes the **Settlement** without changing the program.
_Avoid_: Style file, config, preset

**Slider**:
A number in a **Rule File** that can also be changed by dragging. Moving it changes the file, and with it every **District** of that **Era** that uses the number.
_Avoid_: Parameter, setting (for a number in a Rule File), knob

**Fact**:
Something a rule can ask about the place it is applied to, such as the width of the street or the **Rank**. The program has a fixed list of them.
_Avoid_: Property, attribute, variable

**Choice**:
A named result in a **Rule File** that is picked by chance once for each building, **Lot**, **Pair**, **Block** or **District**. Every rule that asks about it there gets the same result.
_Avoid_: Option, variant, random value

**Shape**:
A piece of a **Lot** or a building that the program knows how to make, such as a front building, a courtyard or a window. Rules go on cutting until only Shapes are left.
_Avoid_: Symbol, part, element

**Section**:
The rules of a **District Kind** for one step: cutting **Blocks** into **Lots**, Placement or Buildings.
_Avoid_: Chapter, group, step
