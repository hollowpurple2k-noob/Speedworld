# SPEEDWORLD

Speedworld is being rebuilt from its original Three.js browser prototype into a native Android C++ driving game, with a separate Unreal Engine 5.9 project scaffold retained for the longer-term high-end game target.

## Current Android C++ test build

The `AndroidTest/` directory builds a native ARM64 Android application using C++17, Android NativeActivity, OpenGL ES 2, EGL and CMake.

The test scene now includes:
- A procedural 3D road, roadside terrain and faceted distant ridgelines.
- Procedural trees, rocks, guardrails, warning signs, posts and street lights.
- Procedural car meshes with body panels, cabin glass, wheels, mirrors, grille and lights.
- A generated texture atlas for asphalt, grass, bark, foliage, paint, glass, metal and concrete.
- Directional diffuse/specular lighting, a low-cost four-sample height-fog approximation, subtle UV distortion, emissive light surfaces and a half-resolution bloom extraction/blur/composite pass.
- Touch steering, acceleration and braking, with a simple speed display.

This is a native-renderer prototype, not yet a finished AAA game. It uses lightweight procedural geometry and a generated runtime texture atlas rather than licensed photorealistic asset packs. The fog is a deliberately inexpensive four-sample approximation, not a high-quality production volumetric solution; the bloom is a half-resolution screen-space pass tuned for mobile.

## Android build pipeline

The workflow at `.github/workflows/android-native-test.yml` builds an ARM64 debug APK on pushes to `AndroidTest/**` and supports manual dispatch. It caches the Android debug signing key and assigns an increasing versionCode from the GitHub Actions run number, allowing subsequent debug APK builds from this workflow to be installed as updates over earlier builds with the same app ID.

The CI verification checks:
- The APK file exists and is non-empty.
- The ARM64 native library is packaged.
- The library exports both `ANativeActivity_onCreate` and `android_main`.
- The APK signature verifies.

The native-app glue is compiled directly into `libspeedworld.so`. This is required because Android's NativeActivity loader resolves `ANativeActivity_onCreate` dynamically; merely placing the glue in a static archive may allow the linker to discard that symbol.

Download build artifacts from the repository's Actions runs. Artifacts expire after 14 days.

## Project structure

- `AndroidTest/` — native Android C++ test app and OpenGL ES renderer.
- `Speedworld.uproject` and `Source/Speedworld/` — Unreal Engine C++ game foundation.
- `Config/` — Unreal game and Android configuration.
- `index.html` — preserved Three.js prototype and gameplay reference.

## Unreal Engine project status

The Unreal project contains a C++ game module, game mode and Chaos vehicle pawn interface. It is not yet a complete port or a build-tested Unreal Android game. It still needs a configured vehicle Blueprint, skeletal mesh, physics asset, wheel classes, playable map, touch UI, world assets and a licensed Unreal build environment.

The standalone NDK APK proves the native Android C++ packaging and deployment path; it does not package Unreal Engine or replace the eventual Unreal build.

## Graphics and performance strategy

Target ARM64 Android devices first. Build quality through real geometry, material maps, normal/detail maps, controlled specular/emissive response, distance fog, sensible LODs and texture streaming. Screen-space bloom, true volumetric fog and advanced post-processing need an explicit render-target pipeline and should be profiled on the target phone.

Package size is not a performance target by itself. Additional megabytes should come from useful models, textures, audio or levels, not filler files. The scene should scale its draw distance, geometry density, texture resolution and effects to device capability.
