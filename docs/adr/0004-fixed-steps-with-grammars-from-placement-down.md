# Fixed steps, with grammars from Placement down

Six steps make a Settlement. Their order is fixed in C++, and each one works only with the results of the steps before it.

| Step | Produces | Decided by |
|---|---|---|
| **Growth** | The centre, the Main Streets, and the Districts with their outline, Era and District Kind | Code, with the Phases and with numbers from the Rule File |
| **Streets** | The smaller streets of each District | A technique the Rule File picks by name, with its numbers |
| **Blocks** | The Blocks between the streets | Code alone |
| **Lots** | Blocks cut into Lots, or left whole | A technique the Rule File picks by name, with its numbers |
| **Placement** | Footprints | Grammar rules in the Rule File |
| **Buildings** | The 3D building with its roof and facade | Grammar rules in the Rule File, with roof shapes from code |

The first five make the Layout. A grammar here means rules that replace a shape with smaller shapes, again and again.

The first idea was that grammars drive every step, so that a new Era would only need a new Rule File. We gave that up for streets and Lots. In the best-known street grammar ([Parish and Müller 2001](https://cgl.ethz.ch/Downloads/Publications/Papers/2001/p_Par01.pdf)) every constraint made the rules longer, until its authors moved the decisions into ordinary code. Lots differ so much between the three Eras that they share hardly any rules. The price is that an Era whose streets or Lots follow a pattern no built-in technique makes needs new C++.

## Considered Options

- **Grammars for every step**: the first idea, given up for the reasons above.
- **Grammars from Lots down**: the closest runner-up. Crooked village Blocks are hard to cut with grammar rules. It can still come later, because the Lots step would hand on the same result.
- **Grammars learned from examples**: slow and hard to control, and [a US patent](https://patents.google.com/patent/US12437478B2/en) covers generating them automatically. Ruled out for v1, and a candidate for v2.

## Consequences

- Whatever concerns neighbours, such as storeys, eaves heights and shared walls, is decided in Placement. The rules of one building never ask about another, so all buildings can be made in parallel.
- Every value, and the technique for streets and Lots, can differ per District Kind.
- When a rule does not fit an awkward Block, the Rule File says what happens to the leftover land: keep it green, join it to the neighbouring Lot, or cut it in a simple standard way. The generator always finishes with a valid Settlement.
