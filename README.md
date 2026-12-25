# SPEEDWORLD

Speedworld is transitioning from a single-file Three.js browser prototype to a native Unreal Engine 5.9 C++ Android game.

## Project layout

- `Speedworld.uproject` — Unreal Engine project entry point.
- `Source/Speedworld/` — native Unreal C++ game module, game mode, and Chaos vehicle pawn.
- `Config/` — default game mode, Android package identity, and starter keyboard controls.
- `AndroidTest/` — separate native Android NDK C++ smoke-test app using OpenGL ES. This is used to verify that a real ARM64 APK can be built and installed on a phone; it is not the Unreal Engine game or a completed port.
- `index.html` — preserved original browser prototype and gameplay reference.

## Native Android test APK

The `AndroidTest/` project builds a small landscape driving-scene test using C++17, Android NativeActivity, and OpenGL ES 2. It includes basic touch steering, acceleration, braking, a moving road marker, and a simple vehicle graphic.

A GitHub Actions workflow at `.github/workflows/android-native-test.yml` builds a debug APK for `arm64-v8a` when the AndroidTest project changes. It also supports manual runs from the repository's Actions tab. The generated artifact is named `speedworld-cpp-arm64-debug-apk` and contains `app-debug.apk`.

This test app is deliberately separate from Unreal so the Android packaging pipeline can be verified without claiming that the Unreal Engine project has already been packaged.

## Open the Unreal project

1. Install Unreal Engine 5.9 with Android platform support.
2. Open `Speedworld.uproject` and allow Unreal to generate project files.
3. Build the Development Editor target.
4. Create a vehicle Blueprint derived from `ASpeedworldVehiclePawn`.
5. Assign a vehicle skeletal mesh, physics asset, wheel classes, and a configured Chaos wheeled-vehicle movement setup.
6. Create a map and assign it as the project's startup map.
7. Add touch controls in UMG, binding throttle, steering, brake, and handbrake to the pawn's Blueprint-callable functions.

## Unreal migration status

The repository contains the native Unreal C++ project foundation and a Chaos vehicle pawn interface. It is not yet a complete port or a build-tested Unreal Android game. The original Three.js prototype remains intact as a reference while its vehicle, world-generation, traffic, challenges, garage, map, and UI systems are migrated and rebuilt as Unreal systems.

Unreal Android packaging requires a compatible Unreal Engine installation and the matching Android toolchain. A standard GitHub-hosted runner does not include the licensed Unreal Engine distribution, so the standalone NDK test does not replace the eventual Unreal packaging step.

## Android strategy

Target ARM64 Android devices first. For the Unreal game, start with Unreal's mobile rendering path and scalable device profiles, then add dynamic level of detail, world streaming, instanced environment meshes, texture streaming, and device-specific quality tiers. High-end rendering features must be selected per device capability and validated on real phones.

## Unreal starter controls

Keyboard mappings:
- W / S: throttle / reverse
- A / D: steering
- Space: brake
- Left Shift: handbrake

Controller mappings are included for throttle, steering, and handbrake. Touch UI for the Unreal project remains to be implemented.
