cmake_minimum_required(VERSION 3.22)

project(Triton VERSION 1.0.0 LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- SDL3 -------------------------------------------------------------------
# If an SDL3 package is installed, use it. Otherwise fetch and build SDL3
# from the official repository (requires network on first configure).
# On Android SDL must stay a shared library: SDLActivity loads libSDL3.so
# before the game's libmain.so.
if(ANDROID)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
find_package(SDL3 3.2 QUIET CONFIG)

if(TARGET SDL3::SDL3)
    set(TRITON_SDL_TARGET SDL3::SDL3)
else()
    include(FetchContent)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(SDL_DISABLE_INSTALL_DOCS ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.22
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
    if(TARGET SDL3::SDL3-static)
        set(TRITON_SDL_TARGET SDL3::SDL3-static)
    else()
        set(TRITON_SDL_TARGET SDL3::SDL3)
    endif()
endif()

# --- Game target -------------------------------------------------------------
set(TRITON_SOURCES
    src/main.cpp
    src/app.cpp
    src/gfx.cpp
    src/sprites.cpp
    src/screens.cpp
    src/screens2.cpp
    src/data.cpp
    src/abyssal.cpp
    src/artifacts.cpp
    src/achievements.cpp
    src/artifact_sprites.cpp
    src/level.cpp
    src/game.cpp
    src/audio.cpp
    src/music.cpp
    src/save.cpp
    src/savedrun.cpp
    src/i18n.cpp
    src/events.cpp
    src/story.cpp
    src/story_dive.cpp
    src/story_logic.cpp
    src/story_ui.cpp
    src/debug.cpp
    src/selftest.cpp
)

# Event modules: one .cpp per event in src/events/ — picked up automatically.
file(GLOB TRITON_EVENT_MODULES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/events/*.cpp)

# On Android the game is packaged as libmain.so — SDLActivity loads "SDL3"
# and then "main" (see org.libsdl.app.SDLActivity#getLibraries).
if(ANDROID)
    add_library(Triton SHARED ${TRITON_SOURCES} ${TRITON_EVENT_MODULES})
    set_target_properties(Triton PROPERTIES OUTPUT_NAME "main")
else()
    add_executable(Triton WIN32 ${TRITON_SOURCES} ${TRITON_EVENT_MODULES})
endif()

if(WIN32)
    target_sources(Triton PRIVATE src/triton.rc)
endif()

target_include_directories(Triton PRIVATE src)
target_compile_definitions(Triton PRIVATE
    TRITON_VERSION="${PROJECT_VERSION}"
    SDL_MAIN_USE_CALLBACKS=1
)

if(MSVC)
    target_compile_options(Triton PRIVATE /utf-8 /W3 /permissive- /Zc:__cplusplus /MP)
    target_compile_definitions(Triton PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

target_link_libraries(Triton PRIVATE ${TRITON_SDL_TARGET})

if(NOT ANDROID)
    # Copy runtime assets alongside the executable after every build.
    # On Android the assets are packaged into the APK by the Gradle project
    # in android/ (see android/README.md).
    add_custom_command(TARGET Triton POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "$<TARGET_FILE_DIR:Triton>/assets"
        COMMENT "Copying TRITON assets"
    )

    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT Triton)
endif()
