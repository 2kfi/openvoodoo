# Native Vulkan runtime foundation

OpenVoodoo's Vulkan runtime is an **optional discovery layer**, not a renderer.
It loads the process-architecture-matched Vulkan loader, creates a Vulkan
instance, enumerates physical devices, inspects properties/features/extensions,
and selects a deterministic discovery candidate. It does not create a logical
device, a window surface, or a swapchain; it cannot render or present frames.

The software backend remains the working renderer and automatic selection
continues to choose Software. `BackendKind::Vulkan` remains unavailable
until a later renderer implementation can genuinely render and present.

## Build configuration

The default is intentionally Vulkan-free:

```sh
cmake -S . -B build -DOV_ENABLE_VULKAN=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```

An enabled build requires the **official Khronos Vulkan-Headers CMake package
version 1.3.290** to be installed and discoverable by CMake:

```sh
cmake -S . -B build-vulkan -DOV_ENABLE_VULKAN=ON
cmake --build build-vulkan
ctest --test-dir build-vulkan --output-on-failure
```

Install that pinned header package separately using the upstream
KhronosGroup/Vulkan-Headers `v1.3.290` tag, or use a package-manager
build of that exact version. The configure step never downloads dependencies.
No Vulkan SDK loader import library is linked. Official Vulkan declarations are
used only by the enabled native module.

The runtime uses per-instance function-pointer dispatch resolved through
`vkGetInstanceProcAddr` from a dynamically loaded loader. This keeps
loader ownership local to each runtime object and avoids a link-time dependency
on the Vulkan loader or process-global dispatch state. Volk was considered, but
the repository has no third-party dependency convention and a local dispatch
table better fits the runtime's explicit ownership and injectable test boundary.

## Architecture and selection

`ov/vulkan_runtime.h` is a platform-neutral API and deliberately does
not include Vulkan headers. `VulkanRuntime` owns its loader and
instance lifetime. Native Vulkan types and entry points are isolated in
`src/vulkan_runtime_native.cpp`. The provider interface in
`src/vulkan_runtime_internal.h` is used to test discovery and cleanup
without a physical GPU or an installed driver.

Devices are sorted deterministically by Vulkan device type preference
(discrete, integrated, virtual, CPU, other), then vendor ID, device ID, and
name. Selection requires the requested API version, a graphics queue family
with at least one queue, and any explicitly requested features. The name is
never used to infer acceleration. A graphics queue does not imply surface or
presentation support.

The runtime reports device extensions and selected features as discovery data.
It makes no universal extension assumptions and does not enable device
extensions. Presentation support can only be determined later for a real
window surface.

## Architecture matching

Build x86 and x64 separately for the game process architecture. On Windows an
x86 process loads `vulkan-1.dll` of x86 architecture; an x64 process
loads the x64 loader. A 64-bit loader cannot satisfy a 32-bit process (or vice
versa). The header-only dependency is architecture-neutral, but the loader is
not. This change does not claim that x86 runtime execution has been verified.

## Diagnostics and limitations

The runtime records loader name/version, instance creation, enumerated devices,
graphics queue selection, per-device rejection reasons, and initialization
errors. `rendererAvailable` is always false in this foundation.
`discoveryAvailable()` means only that discovery completed and a
candidate was selected; it does not mean the Vulkan backend can be used to
render.

DXVK remains a separate, externally managed Direct3D translation system. The
native runtime does not load DXVK DLLs, stage D3D DLLs, or alter DXVK deployment.

Future work includes logical-device creation, real WSI surface capability
queries, swapchain presentation, shaders/pipelines, GPU resources, and frame
synchronization. Those are deliberately outside this change.
