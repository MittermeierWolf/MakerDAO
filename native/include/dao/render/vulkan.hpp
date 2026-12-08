#pragma once

#include <memory>

#include "dao/render/render.hpp"

namespace dao::render {

/// Vulkan backend (headless offscreen). Returns null when no device is usable,
/// so callers can fall back to ``SoftwareBackend``.
[[nodiscard]] std::unique_ptr<Backend> create_vulkan_backend();

/// True when the build linked Vulkan and an instance/device was created at
/// least once; useful for tests that must skip on machines without a GPU.
[[nodiscard]] bool vulkan_available();

}  // namespace dao::render
