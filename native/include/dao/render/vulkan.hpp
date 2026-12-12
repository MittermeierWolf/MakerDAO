#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "dao/render/render.hpp"

#if defined(DAO_HAS_VULKAN)
#include <vulkan/vulkan.h>
#endif

namespace dao::render {

/// Optional window target: the caller owns the window (SDL) and supplies the
/// instance extensions it needs plus a callback that builds the surface. When a
/// target is given, ``resolve()`` presents the frame to the swapchain and returns
/// an empty surface; without one the backend stays headless and returns pixels.
struct WindowTarget {
#if defined(DAO_HAS_VULKAN)
  std::vector<const char*> instance_extensions;
  std::function<VkSurfaceKHR(VkInstance)> create_surface;
#endif
};

/// Vulkan backend. Returns null when no device is usable, so callers can fall
/// back to ``SoftwareBackend``.
[[nodiscard]] std::unique_ptr<Backend> create_vulkan_backend(
    const WindowTarget* target = nullptr);

/// True when the build linked Vulkan and an instance/device was created at
/// least once; useful for tests that must skip on machines without a GPU.
[[nodiscard]] bool vulkan_available();

}  // namespace dao::render
