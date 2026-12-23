# WebpTC — Total Commander WLX plugin for viewing WebP images.
#
# Copyright (c) 2026 LordDog
# Open source — feel free to use, modify, and distribute.
# Credits are appreciated but not required.

cmake_minimum_required(VERSION 3.28)
project(WebpTC VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Statische CRT: keine Abhängigkeit vom VC++-Redistributable beim Anwender.
# Gilt auch für libwebp (dort cmake_minimum_required 3.16, also CMP0091 NEW).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(WLX_SUFFIX ".wlx64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(WLX_SUFFIX ".wlx")
else()
  message(FATAL_ERROR "Nur x64 und x86 werden unterstützt.")
endif()

set(DIST_DIR "${CMAKE_SOURCE_DIR}/dist")
set(COMMON_DEFS WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
set(COMMON_OPTS /W4 /WX- /MP /utf-8 /permissive-)

# ── libwebp (statisch, nur die Bibliotheken) ─────────────────────────────────
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
foreach(opt ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS WEBP_JS FUZZTEST)
  set(WEBP_BUILD_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
# libwebpmux nur für die Tests (Animationen erzeugen), nicht im Plugin.
set(WEBP_BUILD_LIBWEBPMUX ON CACHE BOOL "" FORCE)
set(WEBP_FIND_IMG_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  libwebp
  URL      "https://github.com/webmproject/libwebp/archive/refs/tags/v1.6.0.tar.gz"
  URL_HASH SHA256=93a852c2b3efafee3723efd4636de855b46f9fe1efddd607e1f42f60fc8f2136
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(libwebp)

# ── OpenJPEG (statisch, nur die Bibliothek): JPEG 2000 kennt Windows nicht ───
set(BUILD_CODEC OFF CACHE BOOL "" FORCE)
set(BUILD_DOC OFF CACHE BOOL "" FORCE)
set(BUILD_JPIP OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(OPJ_USE_THREAD ON CACHE BOOL "" FORCE)
# OpenJPEG legt sonst global einen gemeinsamen Ausgabeordner für alle Ziele fest.
set(LIBRARY_OUTPUT_PATH "" CACHE PATH "" FORCE)
set(EXECUTABLE_OUTPUT_PATH "" CACHE PATH "" FORCE)
FetchContent_Declare(
  openjpeg
  URL      "https://github.com/uclouvain/openjpeg/archive/refs/tags/v2.5.4.tar.gz"
  URL_HASH SHA256=a695fbe19c0165f295a8531b1e4e855cd94d0875d2f88ec4b61080677e27188a
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(openjpeg)
# Das Ziel nennt seine Include-Ordner nur für die Installation.
target_include_directories(openjp2 INTERFACE
  "$<BUILD_INTERFACE:${openjpeg_SOURCE_DIR}/src/lib/openjp2>"
  "$<BUILD_INTERFACE:${openjpeg_BINARY_DIR}/src/lib/openjp2>")

# ── Kern ohne UI (Dekoder, Zoom-Mathematik, Umwandeln), von Plugin und Tests genutzt
add_library(webptc_core STATIC src/ImageFile.cpp src/PixelOps.cpp src/Viewport.cpp src/Lang.cpp src/Converter.cpp
                               src/Jpeg2000.cpp src/FolderNav.cpp src/GcnBanner.cpp)
target_include_directories(webptc_core PUBLIC src)
target_compile_definitions(webptc_core PUBLIC ${COMMON_DEFS})
target_compile_options(webptc_core PRIVATE ${COMMON_OPTS})
# WIC (Windows Imaging Component) liest und schreibt PNG, JPG und GIF; gehört zu Windows.
target_link_libraries(webptc_core PUBLIC webpdemux webp openjp2 windowscodecs ole32)

# ── Lister-Plugin (DLL) ──────────────────────────────────────────────────────
add_library(WebpTC SHARED
  src/plugin.cpp
  src/ImageView.cpp
  src/ConvertDialog.cpp
  src/Theme.cpp
  src/Settings.cpp
  src/webptc.def
)
target_include_directories(WebpTC PRIVATE include src)
target_link_libraries(WebpTC PRIVATE webptc_core user32 gdi32 advapi32 d2d1 dwrite
                                     comctl32 comdlg32 dwmapi uxtheme)
target_compile_definitions(WebpTC PRIVATE WEBPTC_VERSION="${PROJECT_VERSION}")
target_compile_options(WebpTC PRIVATE ${COMMON_OPTS} /Zi)
# Debug-Symbole auch im Release (PDB bleibt im Build-Ordner, nicht in dist/).
target_link_options(WebpTC PRIVATE /DEBUG /OPT:REF /OPT:ICF)
set_target_properties(WebpTC PROPERTIES
  OUTPUT_NAME "webptc"
  SUFFIX      "${WLX_SUFFIX}"
  PREFIX      ""
  PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/pdb"
  RUNTIME_OUTPUT_DIRECTORY         "${DIST_DIR}"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DIST_DIR}"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${DIST_DIR}"
)

# Installationsdatei und Lizenztexte neben die DLL
add_custom_command(TARGET WebpTC POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/pluginst.inf" "${DIST_DIR}/pluginst.inf"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST_DIR}/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/THIRD-PARTY-NOTICES.md" "${DIST_DIR}/licenses/THIRD-PARTY-NOTICES.md"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${libwebp_SOURCE_DIR}/COPYING" "${DIST_DIR}/licenses/libwebp-COPYING.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${libwebp_SOURCE_DIR}/PATENTS" "${DIST_DIR}/licenses/libwebp-PATENTS.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${openjpeg_SOURCE_DIR}/LICENSE" "${DIST_DIR}/licenses/openjpeg-LICENSE.txt"
  VERBATIM
)

# ── Tests für Dekoder und Zoom-Mathematik ────────────────────────────────────
add_executable(webptest tests/webptest.cpp)
target_link_libraries(webptest PRIVATE webptc_core libwebpmux)
target_compile_options(webptest PRIVATE ${COMMON_OPTS})
set_target_properties(webptest PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin"
)
enable_testing()
add_test(NAME webptest COMMAND webptest)

# ── Test-Host (lädt das Plugin ohne Total Commander) ─────────────────────────
add_executable(harness WIN32 harness/harness.cpp)
target_include_directories(harness PRIVATE include)
target_link_libraries(harness PRIVATE user32 gdi32 gdiplus shell32 ole32)
target_compile_definitions(harness PRIVATE ${COMMON_DEFS})
target_compile_options(harness PRIVATE /W4 /utf-8)
set_target_properties(harness PROPERTIES
  OUTPUT_NAME "harness${WLX_SUFFIX}"
  SUFFIX      ".exe"
  RUNTIME_OUTPUT_DIRECTORY         "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin"
)
