# We write whatever shapes a Settlement

Whatever decides how a Settlement looks is our own code, written from published papers: streets, lots, building placement, roofs, facades, and what happens when one of them fails. Outside libraries do general tasks only, such as joining polygons, cutting them into triangles or writing PNG files. How a generator handles its awkward cases is part of the look, and the rules have to be able to change it.

Libraries need a permissive licence: MIT, BSD, Zlib, Apache-2.0, ISC, BSL-1.0, libpng, Unlicense or CC0. GPL, LGPL and MPL are out, so City Grammar can stay MIT as a whole.

## Considered Options

- **Building on an existing generator**: a faster start, but its Settlements would keep its look, and several well-known ones are under the GPL.
- **Copying parts of permissive generators**: allowed by their licences, but each part brings its own number types and tolerances, which would break the exact Layout of [ADR 0001](0001-the-layout-is-exact-on-every-system.md).
- **Allowing MPL or LGPL libraries**: possible with care, but nothing planned so far needs one.

## Consequences

- Permissive generator code may be read, but not copied in. GPL source is not read at all, so nothing of it ends up here by accident. Its papers and manuals are fine.
- Every pull request runs a licence check, and the owner approves each new library in the pull request that adds it.
