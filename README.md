# ocarina-native-engine

**Status: Early development (working core engine skeleton).**

This project is a native engine inspired by Ocarina of Time 3D. It does not include any game files. Users must provide their own legally obtained copy of the game, which the engine will use to build its local asset cache.

## Approach

- Engine built from scratch in C/C++ (C++17 + SDL2). No game engine middleware (such as Godot) is used.
- Native code, not an emulator.
- Planned first-run import of the user's own game files into a local cache.
- No Nintendo assets are stored in this repository.

## What currently works

- `onengine_core` static library:
  - [`Engine`](src/core/engine.hpp): non-copyable SDL2 window/lifetime wrapper with a fixed-timestep game loop (`30 Hz` default simulation tick) and render interpolation `alpha`.
  - [`FixedTimestep`](src/core/timestep.hpp): frame-delta clamping (spiral-of-death protection), fixed accumulator, and interpolation factor calculation.
  - [`InputState`](src/core/input.hpp): scancode-based keyboard tracker with `isDown`, `wasPressed`, and `wasReleased` (ignoring OS key repeat for edge events).
- `onengine` demo executable (`src/main.cpp`):
  - Smooth color-cycling background and keyboard-controlled square using `render(alpha)` interpolation.
  - Automatic software frame cap fallback when vsync is unavailable.
  - `--frames <N>` option for headless/automated smoke testing.
- Unit tests and headless smoke test via CTest (`tests/test_engine.cpp`).

## Build & Run

### Prerequisites

- CMake 3.16+
- C++17 compiler (GCC, Clang, or MSVC)
- SDL2 development libraries (on Ubuntu/Debian: `sudo apt-get install -y cmake libsdl2-dev`)

### Configure & Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

### Run Tests

```bash
ctest --test-dir build --output-on-failure
```

### Run the Engine

```bash
./build/onengine
```

For a short headless smoke test:

```bash
SDL_VIDEODRIVER=dummy ./build/onengine --frames 5
```

### Controls

- `WASD` / `Arrow Keys`: Move square
- `R`: Reset square to center
- `Esc`: Quit
