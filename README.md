# SPEEDWORLD

Speedworld is transitioning from a single-file Three.js browser prototype to a native Unreal Engine 5.9 C++ Android game.

## Project layout

- `Speedworld.uproject` — Unreal Engine project entry point.
- `Source/Speedworld/` — native C++ game module, game mode, and Chaos vehicle pawn.
- `Config/` — default game mode, Android package identity, and starter keyboard controls.
- `index.html` — preserved original browser prototype and gameplay reference.

## Open the native project

1. Install Unreal Engine 5.9 with Android platform support.
2. Open `Speedworld.uproject` and allow Unreal to generate project files.
3. Build the Development Editor target.
4. Create a vehicle Blueprint derived from `ASpeedworldVehiclePawn`.
5. Assign a vehicle skeletal mesh, physics asset, wheel classes, and a configured Chaos wheeled-vehicle movement setup.
6. Create a map and assign it as the project's startup map.
7. Add touch controls in UMG, binding throttle, steering, brake, and handbrake to the pawn's Blueprint-callable functions.

## Migration status

The repository now contains the native C++ project foundation and a Chaos-powered vehicle pawn interface. This is not yet a complete port or a build-tested Android game. The original Three.js prototype remains intact as a reference while its vehicle, world-generation, traffic, challenges, garage, map, and UI systems are migrated and rebuilt as Unreal systems.

## Android strategy

Target ARM64 Android devices first. Start with Unreal's mobile rendering path and scalable device profiles, then add dynamic level of detail, world streaming, instanced environment meshes, texture streaming, and device-specific quality tiers. High-end rendering features must be selected per device capability and validated on real phones.

## Controls

Keyboard starter mappings:
- W / S: throttle / reverse
- A / D: steering
- Space: brake
- Left Shift: handbrake

Controller mappings are included for throttle, steering, and handbrake. Touch UI is the next input layer to implement.
