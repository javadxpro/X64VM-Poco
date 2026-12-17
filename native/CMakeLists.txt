# X64VM-Poco native core
# Builds the x64vm glue library (JNI + VM control + rendering bridge).
# QEMU itself is built by scripts/build-android.sh / build-native.sh and
# bundled next to the library (see README "Packaging").
cmake_minimum_required(VERSION 3.22)
project(x64vm LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_subdirectory(x64vm)
