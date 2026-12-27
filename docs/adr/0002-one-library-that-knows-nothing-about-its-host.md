# One library that knows nothing about its host

City Grammar is one library. The command-line tool and the Godot app sit on top of it, use only its public headers and never depend on each other, and only the app knows Godot. The library starts no threads, and no exception leaves it. The host passes in what runs the library's tasks and where its log goes, and a failure comes back as a `Result`. Godot brings its own worker threads and catches no exception that an extension lets out, so a library that did either itself would fit the tool but not the app.

Inside the library, dependencies go one way: basics, geometry, roofs, generation steps, then plan drawing and export. An automatic check enforces it.

## Considered Options

- **A separate library for the basics**: worth it when two generators share them, but City Grammar has one.
- **A separate library for exports**: it would keep file writers away from a host that never saves anything, but the tool saves files and the app probably will.
- **A thread pool inside the library**: it would compete with Godot's for the same processor cores.
- **Exceptions**: a mistake in a Rule File could then end the app instead of showing a message.

## Consequences

- The app only builds on Windows for now, and the factory runs on Linux. So whatever can live in the library does, where it can be tested without Godot.
- Tests and benchmarks may use the library's private headers. The tool and the app may not.
