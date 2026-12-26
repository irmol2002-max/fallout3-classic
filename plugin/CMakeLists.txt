cmake_minimum_required(VERSION 3.20)
project(isometric CXX RC)

# FOSE source copied from the game folder by Phase 0 (see PLAN.md); not in git.
set(FOSE_ROOT ${CMAKE_SOURCE_DIR}/../extern/fose_src)

# Only the FOSE files the plugin links against. Add one when the linker asks for it.
set(FOSE_SRC
    ${FOSE_ROOT}/fose/fose/GameInterface.cpp
    ${FOSE_ROOT}/fose/fose/GameTiles.cpp
    ${FOSE_ROOT}/fose/fose/Utilities.cpp
    ${FOSE_ROOT}/fose/fose/GameAPI.cpp
    ${FOSE_ROOT}/fose/fose/GameRTTI.cpp
    ${FOSE_ROOT}/fose/fose/GameTypes.cpp
    ${FOSE_ROOT}/fose/fose/GameForms.cpp
    ${FOSE_ROOT}/fose/fose/GameObjects.cpp
    ${FOSE_ROOT}/fose/fose/GameData.cpp
    ${FOSE_ROOT}/fose/fose/GameExtraData.cpp
    ${FOSE_ROOT}/fose/fose/GameBSExtraData.cpp
    ${FOSE_ROOT}/fose/fose/GameSettings.cpp
    ${FOSE_ROOT}/fose/fose/GameOSDepend.cpp
    ${FOSE_ROOT}/fose/fose_common/SafeWrite.cpp
    ${FOSE_ROOT}/common/IDebugLog.cpp
    ${FOSE_ROOT}/common/IErrors.cpp
    ${FOSE_ROOT}/common/IFileStream.cpp
    ${FOSE_ROOT}/common/IDataStream.cpp
)

# Pure-logic self-check: built first and run; a failed check fails the build.
add_executable(turns_test test/turns_test.cpp test/nav_test.cpp test/tactics_test.cpp)
add_custom_command(TARGET turns_test POST_BUILD COMMAND turns_test)

set(PLUGIN_SRC src/main.cpp src/minimap.cpp src/watch.cpp src/combat.cpp src/explore.cpp src/ray.cpp src/skin.cpp src/hud.cpp src/fo1.cpp src/outline.cpp src/talk.cpp src/version.rc)
add_library(isometric SHARED ${PLUGIN_SRC} ${FOSE_SRC})
add_dependencies(isometric turns_test)
target_include_directories(isometric PRIVATE src ${FOSE_ROOT} ${FOSE_ROOT}/fose ${FOSE_ROOT}/fose/fose)
target_compile_definitions(isometric PRIVATE
    RUNTIME
    FALLOUT_VERSION=0x01070030   # 1.7.0.3, the only build FOSE supports ("1_7ng" is the German no-gore exe, not 1.7.0.4)
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX)
target_compile_options(isometric PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/MP4 /FIprefix.h /W3 /wd4996>)
# Static CRT: players need no VC++ redistributable.
set_property(TARGET isometric PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# New Vegas build: the same sources against xNVSE (extern/xnvse, a copy of github.com/xNVSE/NVSE; not in
# git). nv/shim maps FOSE's header names to xNVSE's. G(fo3, nv) in src/game.h picks the addresses.
set(XNVSE_ROOT ${CMAKE_SOURCE_DIR}/../extern/xnvse)
if(EXISTS ${XNVSE_ROOT}/nvse/nvse/GameAPI.cpp)	# without xNVSE's source, only the Fallout 3 plugin is built
set(XNVSE_SRC
    ${XNVSE_ROOT}/nvse/nvse/GameAPI.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameBSExtraData.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameData.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameExtraData.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameForms.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameObjects.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameOSDepend.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameProcess.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameRTTI.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameScript.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameSettings.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameTasks.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameTiles.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameUI.cpp
    ${XNVSE_ROOT}/nvse/nvse/GameTypes.cpp
    ${XNVSE_ROOT}/nvse/nvse/NiTypes.cpp
    ${XNVSE_ROOT}/nvse/nvse/printf.cpp
    ${XNVSE_ROOT}/nvse/nvse/SafeWrite.cpp
    ${XNVSE_ROOT}/nvse/nvse/Utilities.cpp
    ${XNVSE_ROOT}/nvse/nvse/utility.cpp
    ${XNVSE_ROOT}/nvse/nvse/containers.cpp
    ${XNVSE_ROOT}/common/IDebugLog.cpp
    ${XNVSE_ROOT}/common/IErrors.cpp
    ${XNVSE_ROOT}/common/IFileStream.cpp
    ${XNVSE_ROOT}/common/IDataStream.cpp
)
add_library(isometric_nv SHARED ${PLUGIN_SRC} ${XNVSE_SRC})
add_dependencies(isometric_nv turns_test)
target_include_directories(isometric_nv PRIVATE nv/shim src ${XNVSE_ROOT} ${XNVSE_ROOT}/nvse)
target_compile_definitions(isometric_nv PRIVATE
    GAME_NV
    RUNTIME
    RUNTIME_VERSION=0x040020D0   # New Vegas 1.4.0.525, the version xNVSE supports
    _CRT_SECURE_NO_WARNINGS
    )
target_compile_options(isometric_nv PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/MP4 /FIprefix.h /W3 /wd4996 /std:c++latest /permissive /Zc:__cplusplus>)
set_property(TARGET isometric_nv PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    message(STATUS "extern/xnvse not found: isometric_nv (New Vegas) is not built")
endif()
