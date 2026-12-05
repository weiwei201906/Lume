# Native thirdparty build for Lume.
#
# This is not the Lume build. mcpp owns Lume's modules; this project only
# produces the static libraries that the embedder links: Tgfx, FreeType, and
# the small vendor libraries Tgfx needs. Build output goes to _build/ and
# _install/, both ignored by git.
cmake_minimum_required(VERSION 3.20)

project(lume_thirdparty LANGUAGES C CXX)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(LUME_VENDOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# FreeType (font rasterization; no optional image codecs).
# ---------------------------------------------------------------------------
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(FT_ENABLE_ERROR_STRINGS OFF CACHE BOOL "" FORCE)
add_subdirectory(freetype)

# ---------------------------------------------------------------------------
# gflags (command-line configuration for the application and tests).
# ---------------------------------------------------------------------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(INSTALL_HEADERS ON CACHE BOOL "" FORCE)
set(INSTALL_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(GFLAGS_IS_SUBPROJECT ON CACHE BOOL "" FORCE)
set(BUILD_gflags_LIB ON CACHE BOOL "" FORCE)
set(BUILD_gflags_nothreads_LIB OFF CACHE BOOL "" FORCE)
add_subdirectory(gflags)

# ---------------------------------------------------------------------------
# glog (structured logging for the application and engine).
# ---------------------------------------------------------------------------
set(WITH_GFLAGS OFF CACHE BOOL "" FORCE)
set(WITH_UNWIND OFF CACHE BOOL "" FORCE)
set(WITH_CUSTOM_PREFIX OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory(glog)

# ---------------------------------------------------------------------------
# PathKit (path triangulation, a small Skia pathops slice).
# ---------------------------------------------------------------------------
file(GLOB_RECURSE LUME_PATHKIT_SOURCES "${LUME_VENDOR_DIR}/pathkit/src/*.cpp")
add_library(lume_pathkit STATIC ${LUME_PATHKIT_SOURCES})
target_include_directories(lume_pathkit BEFORE PUBLIC
  "${LUME_VENDOR_DIR}/shims/pathkit/include"
  "${LUME_VENDOR_DIR}/shims/pathkit"
  "${LUME_VENDOR_DIR}/pathkit"
  "${LUME_VENDOR_DIR}/pathkit/include"
)
target_compile_definitions(lume_pathkit PRIVATE SKNX_NO_SIMD)
target_compile_features(lume_pathkit PRIVATE cxx_std_17)

# ---------------------------------------------------------------------------
# skcms (color management).
# ---------------------------------------------------------------------------
add_library(lume_skcms STATIC
  "${LUME_VENDOR_DIR}/skcms/skcms.cc"
  "${LUME_VENDOR_DIR}/skcms/src/skcms_TransformBaseline.cc"
)
target_include_directories(lume_skcms PUBLIC "${LUME_VENDOR_DIR}/skcms")
target_compile_definitions(lume_skcms PRIVATE SKCMS_DISABLE_HSW SKCMS_DISABLE_SKX)
target_compile_features(lume_skcms PRIVATE cxx_std_17)

# ---------------------------------------------------------------------------
# Highway (Tgfx SIMD dispatch).
# ---------------------------------------------------------------------------
add_library(lume_hwy STATIC
  "${LUME_VENDOR_DIR}/highway/hwy/targets.cc"
  "${LUME_VENDOR_DIR}/highway/hwy/per_target.cc"
  "${LUME_VENDOR_DIR}/highway/hwy/abort.cc"
  "${LUME_VENDOR_DIR}/highway/hwy/timer.cc"
  "${LUME_VENDOR_DIR}/highway/hwy/print.cc"
  "${LUME_VENDOR_DIR}/highway/hwy/aligned_allocator.cc"
)
target_include_directories(lume_hwy PUBLIC "${LUME_VENDOR_DIR}/highway")
target_compile_features(lume_hwy PRIVATE cxx_std_17)

# ---------------------------------------------------------------------------
# concurrentqueue (header-only).
# ---------------------------------------------------------------------------
add_library(lume_concurrentqueue INTERFACE)
target_include_directories(lume_concurrentqueue INTERFACE "${LUME_VENDOR_DIR}/concurrentqueue")

# ---------------------------------------------------------------------------
# Tgfx. One GPU backend is selected at configure time.
# ---------------------------------------------------------------------------
set(TGFX_BUILD_SVG OFF CACHE BOOL "" FORCE)
set(TGFX_BUILD_PDF OFF CACHE BOOL "" FORCE)
set(TGFX_BUILD_LAYERS OFF CACHE BOOL "" FORCE)
set(TGFX_BUILD_HELLO2D OFF CACHE BOOL "" FORCE)
set(TGFX_BUILD_TESTS OFF CACHE BOOL "" FORCE)

set(LUME_BACKEND "auto" CACHE STRING
  "Tgfx graphics backend: auto, opengl, vulkan, d3d12, metal")
set_property(CACHE LUME_BACKEND PROPERTY STRINGS auto opengl vulkan d3d12 metal)
if(LUME_BACKEND STREQUAL "auto")
  if(APPLE)
    # CGL/OpenGL is available without the shaderc payload; Metal remains an
    # explicit opt-in until its shader toolchain is vendored.
    set(LUME_BACKEND "opengl")
  else()
    set(LUME_BACKEND "opengl")
  endif()
endif()
string(TOLOWER "${LUME_BACKEND}" LUME_BACKEND)

set(TGFX_USE_OPENGL OFF CACHE BOOL "" FORCE)
set(TGFX_USE_METAL OFF CACHE BOOL "" FORCE)
set(TGFX_USE_D3D12 OFF CACHE BOOL "" FORCE)
set(TGFX_USE_VULKAN OFF CACHE BOOL "" FORCE)
set(TGFX_USE_WEBGPU OFF CACHE BOOL "" FORCE)

if(LUME_BACKEND STREQUAL "opengl")
  set(TGFX_USE_OPENGL ON CACHE BOOL "" FORCE)
elseif(LUME_BACKEND STREQUAL "vulkan")
  set(TGFX_USE_VULKAN ON CACHE BOOL "" FORCE)
elseif(LUME_BACKEND STREQUAL "d3d12")
  set(TGFX_USE_D3D12 ON CACHE BOOL "" FORCE)
elseif(LUME_BACKEND STREQUAL "metal")
  set(TGFX_USE_METAL ON CACHE BOOL "" FORCE)
else()
  message(FATAL_ERROR "unknown LUME_BACKEND '${LUME_BACKEND}'")
endif()

if(LUME_BACKEND STREQUAL "vulkan")
  if(NOT EXISTS "${LUME_VENDOR_DIR}/tgfx/third_party/shaderc/libshaderc/include/shaderc/shaderc.hpp")
    message(FATAL_ERROR
      "LUME_BACKEND=vulkan needs tgfx's shaderc and SPIRV-Cross payloads under "
      "thirdparty/tgfx/third_party; see tgfx/DEPS")
  endif()
  if(UNIX AND NOT APPLE)
    message(FATAL_ERROR
      "LUME_BACKEND=vulkan has no X11 window adapter in this tgfx revision; "
      "use LUME_BACKEND=opengl on Linux")
  endif()
elseif(LUME_BACKEND STREQUAL "d3d12")
  if(NOT WIN32)
    message(FATAL_ERROR "LUME_BACKEND=d3d12 is Windows-only")
  endif()
  if(NOT EXISTS "${LUME_VENDOR_DIR}/tgfx/third_party/shaderc/libshaderc/include/shaderc/shaderc.hpp")
    message(FATAL_ERROR
      "LUME_BACKEND=d3d12 needs tgfx's shaderc and SPIRV-Cross payloads under "
      "thirdparty/tgfx/third_party; see tgfx/DEPS")
  endif()
elseif(LUME_BACKEND STREQUAL "metal")
  if(NOT APPLE)
    message(FATAL_ERROR "LUME_BACKEND=metal is Apple-only")
  endif()
endif()

message(STATUS "LUME_BACKEND: ${LUME_BACKEND}")
file(WRITE "${CMAKE_BINARY_DIR}/lume_backend.txt" "${LUME_BACKEND}\n")
set(TGFX_USE_FREETYPE ON CACHE BOOL "" FORCE)

# Keep the OpenGL backend free of the shaderc/SPIRV-Cross toolchain.
set(TGFX_USE_PNG_DECODE OFF CACHE BOOL "" FORCE)
set(TGFX_USE_PNG_ENCODE OFF CACHE BOOL "" FORCE)
set(TGFX_USE_JPEG_DECODE OFF CACHE BOOL "" FORCE)
set(TGFX_USE_JPEG_ENCODE OFF CACHE BOOL "" FORCE)
set(TGFX_USE_WEBP_DECODE OFF CACHE BOOL "" FORCE)
set(TGFX_USE_WEBP_ENCODE OFF CACHE BOOL "" FORCE)

# The generated include is part of the build script; it is not committed.
if(NOT EXISTS "${LUME_VENDOR_DIR}/tgfx/third_party/vendor_tools/vendor.cmake")
  message(FATAL_ERROR
    "tgfx vendor shim is missing; run scripts/build-thirdparty.sh instead of "
    "configuring this project directly")
endif()

# ---------------------------------------------------------------------------
# Shader toolchain for Vulkan, D3D12, and Metal.
# ---------------------------------------------------------------------------
if(LUME_BACKEND STREQUAL "vulkan" OR LUME_BACKEND STREQUAL "d3d12" OR
   LUME_BACKEND STREQUAL "metal")
  set(SHADERC_SKIP_TESTS ON CACHE BOOL "" FORCE)
  set(SHADERC_SKIP_EXAMPLES ON CACHE BOOL "" FORCE)
  set(SHADERC_SKIP_COPYRIGHT_CHECK ON CACHE BOOL "" FORCE)
  set(SHADERC_ENABLE_WERROR_COMPILE OFF CACHE BOOL "" FORCE)
  set(SHADERC_SKIP_INSTALL ON CACHE BOOL "" FORCE)
  set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
  set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
  set(SPIRV_SKIP_TESTS ON CACHE BOOL "" FORCE)
  set(SPIRV_SKIP_EXECUTABLES ON CACHE BOOL "" FORCE)
  set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
  set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
  set(SPIRV_CROSS_STATIC ON CACHE BOOL "" FORCE)
  set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)
  set(SPIRV_CROSS_EXCEPTIONS_TO_ASSERTIONS ON CACHE BOOL "" FORCE)
  if(NOT Python_EXECUTABLE AND EXISTS "${LUME_VENDOR_DIR}/_deps/tools/python/python.exe")
    set(Python_EXECUTABLE "${LUME_VENDOR_DIR}/_deps/tools/python/python.exe"
      CACHE FILEPATH "" FORCE)
    set(Python3_EXECUTABLE "${LUME_VENDOR_DIR}/_deps/tools/python/python.exe"
      CACHE FILEPATH "" FORCE)
    set(Python_FIND_STRATEGY LOCATION CACHE STRING "" FORCE)
    set(Python3_FIND_STRATEGY LOCATION CACHE STRING "" FORCE)
  endif()
  add_subdirectory(
    "${LUME_VENDOR_DIR}/tgfx/third_party/shaderc"
    "${CMAKE_BINARY_DIR}/shaderc"
  )
  add_subdirectory(
    "${LUME_VENDOR_DIR}/tgfx/third_party/SPIRV-Cross"
    "${CMAKE_BINARY_DIR}/SPIRV-Cross"
  )
endif()

add_subdirectory(tgfx)

# ---------------------------------------------------------------------------
# Wire the vendored libraries into the already-created tgfx target.
# ---------------------------------------------------------------------------
target_include_directories(tgfx PRIVATE
  "${LUME_VENDOR_DIR}/concurrentqueue"
  "${LUME_VENDOR_DIR}/skcms"
  "${LUME_VENDOR_DIR}/highway"
  "${LUME_VENDOR_DIR}/shims/pathkit/include"
  "${LUME_VENDOR_DIR}/shims/pathkit"
  "${LUME_VENDOR_DIR}/pathkit"
  "${LUME_VENDOR_DIR}/pathkit/include"
)
target_link_libraries(tgfx
  lume_concurrentqueue
  lume_skcms
  lume_hwy
  lume_pathkit
  freetype
)

if(LUME_BACKEND STREQUAL "vulkan" OR LUME_BACKEND STREQUAL "d3d12" OR
   LUME_BACKEND STREQUAL "metal")
  target_include_directories(tgfx PRIVATE
    "${LUME_VENDOR_DIR}/tgfx/third_party/shaderc/libshaderc/include"
    "${LUME_VENDOR_DIR}/tgfx/third_party/SPIRV-Cross"
  )
  target_link_libraries(tgfx
    shaderc_combined
    spirv-cross-core
    spirv-cross-glsl
    spirv-cross-hlsl
    spirv-cross-msl
    spirv-cross-cpp
    spirv-cross-reflect
  )
endif()

if(WIN32)
  target_link_libraries(tgfx opengl32 gdi32)
endif()

if(MINGW AND NOT LUME_BACKEND STREQUAL "opengl")
  target_compile_options(tgfx PRIVATE
    "SHELL:-include ${LUME_VENDOR_DIR}/shims/mingw_prelude.h")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(tgfx PRIVATE -fpermissive)
endif()

# Tgfx enables -Werror for Clang. Apple's FreeType headers use unsigned
# pointer types where Tgfx's FreeType path code uses signed ones; these are
# upstream warnings, not Lume errors, so keep them non-fatal on Apple.
if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(tgfx PRIVATE
    -Wno-error
    -Wno-sign-conversion
    -Wno-pointer-sign
    -Wno-incompatible-pointer-types)
  # Source options are emitted after target options, so this reliably
  # overrides Tgfx's -Werror for its FreeType path unit.
  set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/tgfx/src/core/vectors/freetype/FTPath.cpp"
    PROPERTIES COMPILE_OPTIONS
    "-Wno-error;-Wno-pointer-sign;-Wno-incompatible-pointer-types")
endif()

# MinGW's dwrite_3.h does not declare the DirectWrite overload SystemFont.cpp
# uses. Use the stub; Lume uses its own font loading path.
if(MINGW)
  get_target_property(LUME_TGFX_SOURCES tgfx SOURCES)
  if(LUME_TGFX_SOURCES)
    list(FILTER LUME_TGFX_SOURCES EXCLUDE REGEX "SystemFont\\.cpp$")
    set_target_properties(tgfx PROPERTIES SOURCES "${LUME_TGFX_SOURCES}")
  endif()
  target_sources(tgfx PRIVATE "${LUME_VENDOR_DIR}/stubs/SystemFont_mingw.cpp")
endif()

# Drop image codec sources and their defines. Lume does not decode image files
# in v0.1; images arrive as GPU textures or application-provided pixels.
get_target_property(LUME_TGFX_DEFS tgfx COMPILE_DEFINITIONS)
if(LUME_TGFX_DEFS)
  list(FILTER LUME_TGFX_DEFS EXCLUDE REGEX "TGFX_USE_(PNG|JPEG|WEBP)")
  set_target_properties(tgfx PROPERTIES COMPILE_DEFINITIONS "${LUME_TGFX_DEFS}")
endif()
get_target_property(LUME_TGFX_SOURCES tgfx SOURCES)
if(LUME_TGFX_SOURCES)
  list(FILTER LUME_TGFX_SOURCES EXCLUDE REGEX "codecs[\\/](png|jpeg|webp)[\\/]")
  set_target_properties(tgfx PROPERTIES SOURCES "${LUME_TGFX_SOURCES}")
endif()

install(TARGETS tgfx lume_pathkit lume_skcms lume_hwy gflags_static glog
  ARCHIVE DESTINATION lib
  RUNTIME DESTINATION bin
)

if(LUME_BACKEND STREQUAL "vulkan" OR LUME_BACKEND STREQUAL "d3d12" OR
   LUME_BACKEND STREQUAL "metal")
  install(TARGETS
    shaderc_combined
    spirv-cross-core
    spirv-cross-glsl
    spirv-cross-hlsl
    spirv-cross-msl
    spirv-cross-cpp
    spirv-cross-reflect
    ARCHIVE DESTINATION lib
  )
endif()
install(DIRECTORY "${LUME_VENDOR_DIR}/tgfx/include/" DESTINATION include)
install(DIRECTORY "${LUME_VENDOR_DIR}/freetype/include/" DESTINATION include)
install(DIRECTORY "${CMAKE_BINARY_DIR}/gflags/include/" DESTINATION include)
install(DIRECTORY "${LUME_VENDOR_DIR}/glog/src/glog/" DESTINATION include/glog)
install(FILES "${CMAKE_BINARY_DIR}/lume_backend.txt" DESTINATION .)
