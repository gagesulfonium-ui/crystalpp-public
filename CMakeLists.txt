cmake_minimum_required(VERSION 3.25)

project(CrystalPP VERSION 1.6.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

set(CRYSTALPP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
set(CRYSTALPP_SHADER_DIR "${CRYSTALPP_ROOT}/assets/shaders")
set(CRYSTALPP_GEN_DIR "${CMAKE_BINARY_DIR}/generated")

# ---------------------------------------------------------------- shader embedding
file(GLOB_RECURSE CRYSTALPP_SHADERS CONFIGURE_DEPENDS
    "${CRYSTALPP_SHADER_DIR}/*.vert"
    "${CRYSTALPP_SHADER_DIR}/*.frag"
    "${CRYSTALPP_SHADER_DIR}/*.glsl"
    "${CRYSTALPP_SHADER_DIR}/*.comp")

add_custom_command(
    OUTPUT "${CRYSTALPP_GEN_DIR}/ShaderEmbed.cpp"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CRYSTALPP_GEN_DIR}"
    COMMAND powershell -NoProfile -File "${CRYSTALPP_ROOT}/tools/embed_shaders.ps1"
            -SourceDir "${CRYSTALPP_SHADER_DIR}" -OutputDir "${CRYSTALPP_GEN_DIR}"
    DEPENDS ${CRYSTALPP_SHADERS} "${CRYSTALPP_ROOT}/tools/embed_shaders.ps1"
    COMMENT "Embedding GLSL shaders"
    VERBATIM)

# ---------------------------------------------------------------- sources
file(GLOB_RECURSE CRYSTALPP_SOURCES CONFIGURE_DEPENDS
    "${CRYSTALPP_ROOT}/src/*.cpp")
list(APPEND CRYSTALPP_SOURCES "${CRYSTALPP_GEN_DIR}/ShaderEmbed.cpp")

add_executable(CrystalPP WIN32
    ${CRYSTALPP_SOURCES}
    "${CRYSTALPP_ROOT}/resources/crystalpp.rc")

target_include_directories(CrystalPP PRIVATE
    "${CRYSTALPP_ROOT}/src"
    "${CRYSTALPP_ROOT}/resources")

target_compile_definitions(CrystalPP PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    CRYSTALPP_VERSION_STRING="crystal++ ${PROJECT_VERSION}"
    CRYSTALPP_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    CRYSTALPP_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    CRYSTALPP_VERSION_PATCH=${PROJECT_VERSION_PATCH})

if(MSVC)
    target_link_options(CrystalPP PRIVATE "/MAP:${CMAKE_BINARY_DIR}/CrystalPP.map")
    target_compile_options(CrystalPP PRIVATE
        /utf-8 /W3 /permissive- /Zc:__cplusplus /MP /EHsc /fp:precise)
    target_link_options(CrystalPP PRIVATE
        "/MANIFEST:EMBED"
        "/MANIFESTINPUT:${CRYSTALPP_ROOT}/resources/app.manifest")
endif()

target_link_libraries(CrystalPP PRIVATE
    opengl32 gdiplus dwmapi shell32 shlwapi ole32 oleaut32 uuid comctl32 comdlg32
    windowscodecs user32 gdi32 dbghelp)

# ---------------------------------------------------------------- data next to the exe
add_custom_command(TARGET CrystalPP POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:CrystalPP>/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CRYSTALPP_SHADER_DIR}" "$<TARGET_FILE_DIR:CrystalPP>/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CRYSTALPP_ROOT}/library" "$<TARGET_FILE_DIR:CrystalPP>/library"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CRYSTALPP_ROOT}/examples" "$<TARGET_FILE_DIR:CrystalPP>/examples"
    COMMENT "Staging data files")

# ---------------------------------------------------------------- optional core test binary
file(GLOB CRYSTALPP_CORE_SOURCES CONFIGURE_DEPENDS "${CRYSTALPP_ROOT}/src/core/*.cpp")
add_executable(CrystalPPTests EXCLUDE_FROM_ALL
    "${CRYSTALPP_ROOT}/tests/core_tests.cpp"
    ${CRYSTALPP_CORE_SOURCES})
target_include_directories(CrystalPPTests PRIVATE "${CRYSTALPP_ROOT}/src")
target_compile_definitions(CrystalPPTests PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS
    CRYSTALPP_EXAMPLES_DIR=L"${CRYSTALPP_ROOT}/examples"
    CRYSTALPP_LIBRARY_DIR=L"${CRYSTALPP_ROOT}/library")
if(MSVC)
    target_compile_options(CrystalPPTests PRIVATE /utf-8 /W3 /permissive- /Zc:__cplusplus /MP /EHsc /fp:precise)
endif()
target_link_libraries(CrystalPPTests PRIVATE shell32 ole32)

# ---------------------------------------------------------------- installer / portable zip
add_custom_target(package
    COMMAND powershell -NoProfile -File "${CRYSTALPP_ROOT}/tools/package.ps1"
            -Version "${PROJECT_VERSION}" -BuildDir "${CMAKE_BINARY_DIR}" -SkipBuild
    DEPENDS CrystalPP
    COMMENT "Creating portable crystal++ package")
