# Prototype: how the Godot app is operated

Throwaway code for [Prototype: how the Godot app is operated](https://github.com/ruediger-m/city-grammar/issues/80). It never goes into `main`.

**Question:** what does a person see in the Godot app, and how do they operate it?

![The chosen arrangement](chosen.jpg)

**To look at it:** download this folder and open `index.html` in a browser. It needs no server and nothing installed. The yellow strip at the bottom belongs to the mock-up, not to the app: it switches between the arrangements (`?variant=A`, `B`, `C` or `D`).

- **A, Workbench:** the Plan and 3D side by side, with everything else in docks round them
- **B, Showcase:** one view fills the window, the other is small in the corner, and the controls float on top
- **C, Pages:** one view at a time, next to a page for the Settlement, the rules or the exports
- **D:** what the owner chose, built from A with parts of the others

What is real and what is pretended:

- The Plan is generated live by the generator of [the mixed Settlement](https://github.com/ruediger-m/city-grammar/tree/prototype/mixed-settlement-plan/prototypes/mixed-settlement-plan), copied into `generator/`. Seed, Phases and Sliders change it. Other edits of a Rule File are only checked for a few kinds of mistake.
- The 3D view shows ready-made pictures in `view/`, one every 30 degrees, made with [the 3D look prototype](https://github.com/ruediger-m/city-grammar/tree/prototype/building-look/prototypes/building-look). They don't change with the settings.
- `rules.js` has the Rule Files of `tests/rules/`, with more Sliders added.
- Saving, opening and exporting only say what they would do. The river and the railway draw nothing.

The numbers in the preset "Large town" are met only roughly, and it takes a few seconds.

Files: `mock.js` has the state, the two views, the Sliders and the text field. `variants.js` has the arrangements.
