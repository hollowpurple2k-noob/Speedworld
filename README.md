# SPEEDWORLD

SPEEDWORLD is a native Android C++ port in progress, based on the original **v12** Three.js game preserved in `index.html`. The browser source remains the reference specification; the Android application is being rebuilt as a native world simulation and renderer rather than wrapping the old HTML page.

## Current Android C++ open-world alpha

The `AndroidTest/` application uses C++17, Android NativeActivity, OpenGL ES 2, EGL, the Android NDK and CMake.

The current native build includes:

- **Free-roam world coordinates** — the vehicle travels through a large world rather than moving along a repeating fixed road.
- **Streamed 7 × 7 terrain chunks** — terrain is generated around the current player position and rebuilt as the player enters another chunk.
- **Source-derived terrain and road rules** — deterministic hash/value-noise/fBm terrain, 800 m warped road-grid spacing, road flattening, terrain normals and biome-sensitive surfaces.
- **12 terrain/biome palettes** — including forest, woodland, countryside, desert, coastal, alpine, autumn, swamp, volcanic, highland, urban-edge and savannah colour families.
- **Metro City layout** — a generated six-by-six urban grid with 209 building sites and 56 accessible open-front structures.
- **World locations** — roadside vegetation and rocks, garages/repair outposts, landmark towers, and an airport runway/taxiway/apron/hangar/tower area.
- **Driving and collision foundation** — throttle, brake, steering, surface-dependent grip, rolling/drag response, wheel rotation and basic collisions against the generated buildings, outposts, trees and rocks.
- **Vehicle roster** — the build pipeline extracts the original embedded GT, Landy, Toyo and Tristar body/wheel geometry from `index.html`, plus a CC0 realistic modern sedan with a 19,326-triangle mesh and embedded base-colour, normal and metallic-roughness textures. The external sedan's four wheel islands are separated for tyre rotation and front steering. A five-car touch selector exposes all models.
- **Mobile rendering** — native GLES2 geometry, generated texture atlas, directional lighting, distance/height fog approximation and a half-resolution bloom pass.
- **Time-of-day foundation** — a continuous game clock that changes the sky illumination.

### Controls

- Tap the upper-centre selector to cycle through the original four cars.
- Hold the lower-right area to accelerate.
- Hold the upper-right area to brake.
- Touch the left half of the screen to steer.

### External vehicle asset provenance

The additional realistic modern sedan is the free **Realistic Modern Car** GLB from Mint, released under CC0 1.0 Universal. The source model is documented as 19,326 triangles with three embedded textures and separate wheel islands. The Android workflow downloads the public CC0 file, extracts the mesh and PBR maps, and converts the result into the native SWM1 asset format.

Source: https://mint.gg/free-3d-models/realistic-modern-car

## Native PBR and water rendering

The Android renderer now builds a 13-material PBR atlas from the generated surface sheet and the original v12 vehicle paint palette. The build pipeline emits:

- Albedo/base-colour atlas.
- Tangent-space normal atlas derived from multi-scale height detail.
- Packed AO / roughness / metallic (ORM) atlas.
- Height atlas used for low-cost parallax relief.
- Material families for asphalt, grass, timber, foliage, original v12 paint, CC0 sedan paint, glass, concrete, exposed rock, brick, roof shingles, dirt/gravel and metallic trim.

The GLES2 fragment shader uses a mobile-friendly Cook-Torrance / GGX lighting approximation, Fresnel response, automotive clearcoat, glass reflections, dynamic time-of-day sunlight, height fog with directional scattering, and the existing emissive bloom pipeline. Terrain vertices carry an alpha mask that blends grass/soil into exposed rock using slope, elevation and noise. The native scene also includes a lake basin with animated surface normals, Fresnel reflection and screen-space colour refraction.

Vehicle bodies and wheels still come from the original v12 mesh assets. The native build adds lamps, grille, splitters, diffuser, mirrors, trim and brake hardware, with automotive paint clearcoat and glass response. The original car texture is a colour palette, not a photographic paint texture; paint appearance is therefore driven mainly by PBR parameters and per-vehicle colours.

These are mobile-oriented approximations, not a desktop deferred renderer: there is no full shadow-map cascade, ray-traced reflection, path tracing, full volumetric cloud/sun shafts, or physically based multi-bounce GI. Normal and height maps are derived from the available source textures; they are not artist-authored scans for every individual asset. The vehicle meshes are the original v12 models with additional native details, not newly licensed photogrammetry-grade models.

## Still to port

This is an **open-world alpha**, not full v12 feature parity and not yet an AAA release. The following substantial original systems are not yet implemented in the native build:

- Full vehicle roster and per-class physics, including the non-car vehicles and ten aircraft.
- Original suspension, tyre, differential, transmission, damage and advanced handling simulation.
- Full weather simulation and weather-specific rendering.
- Complete world map/minimap, navigation and teleport interface.
- Garage, credits, parts, upgrades and customisation screens.
- Checkpoint/stunt/drift challenges and their scoring/progression.
- Original audio engine, detailed effects, particles and skid-mark systems.
- Full city/interior gameplay and complete collision/interaction behaviour.

The native cars currently share a common driving model. The four v12 models retain their original geometry; the additional modern sedan uses a separate CC0 GLB asset. Its source provides one static mesh with separate wheel islands; the native importer separates the wheel islands for rotation and steering. The sedan's original PBR maps are preserved in the generated material atlas.

## Project structure

- `index.html` — preserved SPEEDWORLD v12 reference game and embedded source assets.
- `tools/extract_vehicle_assets.py` — extracts and converts original embedded car meshes during the Android build.
- `AndroidTest/` — native Android C++ application and GLES2 renderer.
- `AndroidTest/app/src/main/cpp/open_world.hpp` — terrain, road, biome, city, outpost, airport, streaming, driving and collision layer.
- `AndroidTest/app/src/main/cpp/vehicle_model.hpp` — native loader for the original embedded car assets.
- `Speedworld.uproject` and `Source/Speedworld/` — separate Unreal Engine 5.9 C++ project scaffold; it is not what the Android alpha APK packages.

## Build and verification

GitHub Actions builds an ARM64 debug APK from `AndroidTest/` and packages the extracted original vehicle meshes. The workflow verifies that the APK exists, includes `lib/arm64-v8a/libspeedworld.so`, exports `ANativeActivity_onCreate` and `android_main`, and passes APK signature verification.

A passing CI build confirms compilation, packaging and signature checks. It does **not** replace testing on a physical phone, nor does it prove the renderer's frame rate or stability on a particular device.

The debug signing key is cached by the workflow so new builds from this pipeline can be installed as updates over the previous build. Artifacts are retained for 14 days.

## Development strategy

Keep the original v12 HTML intact as the behavioural reference. Port each system into native C++ modules, preserve the original models and world rules where possible, and profile the result on real ARM64 Android hardware. Improve visual fidelity using real source textures, material maps, model LODs, chunk culling/streaming and device-scaled post-processing—not artificial APK size inflation.
