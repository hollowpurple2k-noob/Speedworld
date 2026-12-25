cmake_minimum_required(VERSION 3.22.1)
project(SpeedworldNativeTest LANGUAGES C CXX)

set(NATIVE_APP_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")

# NativeActivity resolves ANativeActivity_onCreate dynamically when it loads
# libspeedworld.so. Compile the glue source directly into the shared library;
# putting it only in a static archive can let the linker discard that required
# entry point because the Android loader, not C++ code, references it.
add_library(speedworld SHARED
    main.cpp
    "${NATIVE_APP_GLUE_DIR}/android_native_app_glue.c"
)
target_include_directories(speedworld PRIVATE "${NATIVE_APP_GLUE_DIR}")
target_compile_features(speedworld PRIVATE cxx_std_17)
target_compile_options(speedworld PRIVATE -Wall -Wextra -O2)

find_library(android-lib android)
find_library(log-lib log)
find_library(egl-lib EGL)
find_library(gles-lib GLESv2)

target_link_libraries(speedworld
    ${android-lib}
    ${log-lib}
    ${egl-lib}
    ${gles-lib}
)
