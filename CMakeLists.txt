cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbSnapshot VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

pb_add_plugin(PbSnapshot
    NAME        "FH Snapshot"
    CODE        Snap
    CATEGORIES  Fx Distortion
    SOURCES     Source/Plugin.cpp Source/SnapshotDsp.cpp Source/SnapshotNoise.cpp Source/SnapshotEditor.cpp
    DSP_SOURCES Source/SnapshotDsp.cpp Source/SnapshotNoise.cpp
    TEST        Tests/SnapshotTest.cpp
    STRINGS     Source/Strings.cpp)

# Schriften des Editors (Caveat Brush, Shrikhand, Varela Round: OFL - Lizenzen in Resources/fonts)
juce_add_binary_data(PbSnapshotAssets
    HEADER_NAME SnapshotData.h
    NAMESPACE   SnapshotData
    SOURCES
        Resources/fonts/CaveatBrush-Regular.ttf
        Resources/fonts/Shrikhand-Regular.ttf
        Resources/fonts/VarelaRound-Regular.ttf)
set_target_properties(PbSnapshotAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_link_libraries(PbSnapshot PRIVATE PbSnapshotAssets)

design_system_add_test()
