# A Settlement File keeps its Layout within a major version

From 1.0.0 on, every version 1.x makes the same Layout from the same Settlement File. Version 2 may make other Layouts. It then also contains the last generator of version 1, so a person can convert an old Settlement or go on editing it as it was. How buildings look may change in any version. This carries [ADR 0001](0001-the-layout-is-exact-on-every-system.md) across versions: it still holds that the same seed, settings and Rule Files give the same Layout on Windows and on Linux, to the last digit.

We first promised nothing between versions, because every improvement to the generator changes nearly every Settlement. But then a saved Settlement would only be safe until the next update. We could have kept the finished Layout in the file instead, but it could only be looked at and exported, because any edit would need the old generator again.

## What follows from it

- A mistake in the Layout can only be corrected in the next major version, or by a new setting that is off for older files.
- The values that shape the Layout in the Rule Files that ship stay the same within a major version too.
- The example Settlements that the checks compare exactly may not change between 1.0.0 and 2.0.0.
- Each major version adds an old generator to the download, so new ones should be rare.
