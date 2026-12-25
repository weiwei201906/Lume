# Minimal vendor.cmake shim for the Lume build.
#
# Upstream tgfx includes this file and expects the PAG vendor tools to define
# the three functions below. Lume builds the vendor libraries itself (see
# thirdparty/CMakeLists.txt), so the targets are empty interfaces and the merge
# step is a no-op.

# tgfx branches on MACOS (and IOS), which its usual vendor-tools generator
# normally supplies. Plain CMake only defines APPLE; mirror the macOS setting
# before tgfx evaluates its platform source lists.
if(APPLE AND NOT IOS)
  set(MACOS ON)
endif()

function(add_vendor_target targetName)
  if(NOT TARGET ${targetName})
    add_library(${targetName} INTERFACE)
  endif()
endfunction()

function(find_vendor_libraries target)
  set(${ARGV2} "" PARENT_SCOPE)
  set(${ARGV4} "" PARENT_SCOPE)
endfunction()

function(merge_libraries_into target)
endfunction()
