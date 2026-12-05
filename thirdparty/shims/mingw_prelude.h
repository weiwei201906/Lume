// MinGW force-include for Tgfx's Vulkan/D3D12 translation units.
//
// Tgfx assumes the Microsoft SDK include order. On MinGW:
//   1. D3D12Window.cpp includes <dcomp.h> before <windows.h>.
//   2. D3D12GPU.h stores unique_ptr members whose types must be complete before
//      the destructor is instantiated.
//   3. VulkanHardwareTexture.h stores a ComPtr<IDXGIKeyedMutex>.
// Including <windows.h> alone breaks Tgfx core files because <basetyps.h> and
// <rpc.h> define `interface` as a struct, while Tgfx uses `interface` as a
// parameter name. Include the Windows headers first, then remove those macros.
//
// Everything after <windows.h> is C++ only: Tgfx compiles volk.c as C.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#ifdef __cplusplus
#include <objbase.h>
#include <dcomp.h>
#include <dxgi1_2.h>

#if defined(TGFX_USE_D3D12)
#include <d3d12.h>
#include <d3dcompiler.h>
#include "gpu/d3d12/D3D12CommandQueue.h"
#include "gpu/d3d12/D3D12MipmapGenerator.h"
#endif

#include <shaderc/shaderc.hpp>
#endif  // __cplusplus

#ifdef interface
#undef interface
#endif
#ifdef small
#undef small
#endif
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef OPTIONAL
#undef OPTIONAL
#endif
