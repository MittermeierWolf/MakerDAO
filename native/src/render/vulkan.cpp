#include "dao/render/vulkan.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "dao/render/shaders_generated.hpp"

namespace dao::render {
namespace {

// Descriptor-pool ceiling for cached texture sets. A full level brings ~200
// materials plus masks and the HUD atlas; the old 64 cut off every texture after
// the first 64 and left rooms untextured (and the HUD glyphs as solid blocks).
constexpr std::uint32_t kMaxTextures = 8192;
constexpr std::uint32_t kUniformSlotSize = 512;  // aligned, holds normals + world + lights
// One slot per draw recorded in a frame. A full area with effect particles can
// issue a few thousand small draws; 512 silently wrapped past the end of the
// host-visible UBO and blanked the Vulkan frame.
constexpr std::uint32_t kUniformSlots = 8192;
constexpr std::uint32_t kPaletteBones = 256;
constexpr std::uint32_t kPaletteSlotSize = kPaletteBones * 64;  // one mat4 per bone
// One slot per uniquely skinned character (or batch). 16 slots (4096 bones)
// overflowed as soon as a full area of NPCs animated: later draws such as the
// player got an out-of-range palette_base and vanished on Vulkan. 512 slots is
// 8 MiB of host-visible memory and holds 512 actors at 133 bones each.
constexpr std::uint32_t kPaletteSlots = 512;

struct FrameUniforms {
  float normals[16];
  float world[16];
  float light_pos[4][4];
  float light_colour[4][4];
  float ambient[4];
  float sun_direction[4];
  float sun_colour[4];
  float lighting_flags[4];  // x: world_lit, y: light count, z: fog enabled
  float view_position[4];   // xyz camera in lighting space, w = valid
  float fog_colour[4];
  float fog_params[4];      // x: 1-fogCap, y: density squared
  float falloff[4];         // mml_vFalloffParams
  float material_flags[4];  // x: lightmap, y: normal map, z: spec mask, w: spec mult
  float post_display[4];    // x: exposure, y: gamma exponent, z: contrast slope, w: pivot
  float post_white[4];      // rgb: channel gains, w: saturation
};
static_assert(sizeof(FrameUniforms) <= kUniformSlotSize, "frame uniform exceeds slot");

struct PushConstants {
  float transform[16];
  float colour[4];
  float flags[4];
  float info[4];
  float glow[4];
};

static_assert(sizeof(PushConstants) == 128, "push constants must fit 128 bytes");

/// Push constants for the post-processing passes (three vec4: composite uses
/// all three, mask/blur only the first two).
struct PostPushConstants {
  float a[4];
  float b[4];
  float c[4];
};
static_assert(sizeof(PostPushConstants) == 48, "post push constants must fit 128 bytes");

struct ScenePipelines {
  VkPipeline opaque = VK_NULL_HANDLE;
  VkPipeline alpha = VK_NULL_HANDLE;
  VkPipeline alpha_depth = VK_NULL_HANDLE;
  VkPipeline additive = VK_NULL_HANDLE;
  VkPipeline background = VK_NULL_HANDLE;
  VkPipeline multiply = VK_NULL_HANDLE;
};

struct OwnedImage {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
};

[[nodiscard]] std::string error_text(const char* what, VkResult result) {
  return std::string(what) + " failed (" + std::to_string(static_cast<int>(result)) + ")";
}

[[nodiscard]] bool has_layer(const char* name) {
  std::uint32_t count = 0;
  vkEnumerateInstanceLayerProperties(&count, nullptr);
  std::vector<VkLayerProperties> layers(count);
  vkEnumerateInstanceLayerProperties(&count, layers.data());
  return std::any_of(layers.begin(), layers.end(), [name](const auto& layer) {
    return std::strcmp(layer.layerName, name) == 0;
  });
}

bool g_available = false;

class VulkanBackend final : public Backend {
 public:
  explicit VulkanBackend(const WindowTarget* target);
  ~VulkanBackend() override;

  void begin_frame(std::int32_t width, std::int32_t height, Color clear) override;
  void draw(const DrawItem& item) override;
  void draw_instanced(const MeshData& mesh, const Texture* texture,
                      const Mat4& view_projection, const Mat4& normals, bool lit,
                      Color colour, std::span<const Instance> instances) override;
  [[nodiscard]] Surface resolve() override;
  [[nodiscard]] const char* name() const noexcept override { return "vulkan"; }
  void set_render_settings(const RenderSettings& settings) override;
  void set_menu_backdrop_blur(float radius_px) override {
    backdrop_blur_px_ = radius_px > 0.0F ? radius_px : 0.0F;
  }

 private:
  struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::size_t size = 0;
    void* mapped = nullptr;
  };
  struct TextureSlot {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    std::uint64_t revision = 0;
    std::uint64_t instance_id = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool mipmaps = true;
  };
  struct MeshSlot {
    Buffer vertices;
    Buffer indices;
    std::size_t vertex_count = 0;
    std::size_t index_count = 0;
    std::uint64_t instance_id = 0;
  };
  struct TextureKey {
    const Texture* textures[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    bool operator<(const TextureKey& other) const {
      for (int index = 0; index < 5; ++index) {
        if (textures[index] != other.textures[index]) {
          return textures[index] < other.textures[index];
        }
      }
      return false;
    }
  };
  struct TextureSetSlot {
    VkDescriptorSet set = VK_NULL_HANDLE;
    std::array<VkImageView, 5> views{};
    std::uint64_t generation = 0;
  };

  std::uint64_t texture_generation_ = 0;
  void create_instance();
  void create_device();
  void create_command_resources();
  void create_pipeline();
  void create_targets(std::int32_t width, std::int32_t height);
  void destroy_targets();
  void create_scene_pipeline_set(VkRenderPass pass, VkSampleCountFlagBits samples,
                                 ScenePipelines& out);
  void create_scene_render_passes();
  void create_hdr_scene_render_pass();
  void create_fixed_render_passes();
  void create_post_pipelines();
  void create_post_descriptor_sets();
  [[nodiscard]] OwnedImage create_owned_image(std::uint32_t width, std::uint32_t height,
                                               VkFormat format, VkSampleCountFlagBits samples,
                                               VkImageUsageFlags usage, bool depth_view);
  void destroy_owned_image(OwnedImage& image);
  [[nodiscard]] VkSampleCountFlagBits desired_sample_count() const;
  void destroy_scene_pipelines();
  void apply_display_params();
  void set_pending_from(const DrawItem& item);
  void clear_pending();
  void record_item(const DrawItem& item);

  [[nodiscard]] std::uint32_t memory_type(std::uint32_t bits, VkMemoryPropertyFlags flags) const;
  [[nodiscard]] Buffer create_buffer(std::size_t size, VkBufferUsageFlags usage,
                                     VkMemoryPropertyFlags flags);
  [[nodiscard]] Buffer create_device_buffer(std::size_t size, VkBufferUsageFlags usage,
                                            const void* data);
  void destroy_buffer(Buffer& buffer);
  void write_buffer(Buffer& buffer, const void* data, std::size_t size);
  void one_time(const std::function<void(VkCommandBuffer)>& record);
  [[nodiscard]] bool upload_texture(const Texture& texture, TextureSlot& slot);
  [[nodiscard]] VkImageView ensure_image(const Texture* texture);
  [[nodiscard]] VkDescriptorSet texture_set(const Texture* diffuse, const Texture* mask,
                                            const Texture* lightmap, const Texture* normal_map,
                                            const Texture* specular_mask);
  [[nodiscard]] const MeshSlot& mesh_slot(const MeshData& mesh);
  void mark_dynamic(const MeshData& mesh) override;
  void preload_texture(const Texture& texture) override;

  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  std::uint32_t queue_family_ = 0;
  VkQueue queue_ = VK_NULL_HANDLE;

  VkCommandPool command_pool_ = VK_NULL_HANDLE;
  VkCommandBuffer command_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;

  VkRenderPass render_pass_ = VK_NULL_HANDLE;
  VkRenderPass hdr_render_pass_ = VK_NULL_HANDLE;
  VkRenderPass bloom_render_pass_ = VK_NULL_HANDLE;
  VkRenderPass composite_render_pass_ = VK_NULL_HANDLE;
  VkRenderPass overlay_render_pass_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout ubo_layout_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout texture_layout_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout palette_layout_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout post_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout post_pipeline_layout_ = VK_NULL_HANDLE;
  /// Scene pipelines for the legacy (LDR, no post) and HDR post paths, plus
  /// the overlay variant used after the composite pass.
  ScenePipelines legacy_pipelines_{};
  ScenePipelines hdr_pipelines_{};
  ScenePipelines overlay_pipelines_{};
  VkPipeline post_mask_pipeline_ = VK_NULL_HANDLE;
  VkPipeline post_blur_pipeline_ = VK_NULL_HANDLE;
  VkPipeline post_composite_pipeline_ = VK_NULL_HANDLE;
  /// Post-processing settings (Video options).  ``post_process`` is off until
  /// the viewer calls set_render_settings so parity tests keep the legacy path.
  RenderSettings settings_{};
  RenderSettings applied_settings_{};
  VkSampleCountFlags supported_samples_ = VK_SAMPLE_COUNT_1_BIT;
  VkSampleCountFlagBits sample_count_ = VK_SAMPLE_COUNT_1_BIT;
  bool post_active_frame_ = false;
  bool frame_has_world_lit_ = false;
  bool recording_overlay_ = false;
  std::vector<DrawItem> deferred_overlays_;
  /// Inventory/menu backdrop blur radius in render pixels (0 = off).
  float backdrop_blur_px_ = 0.0F;
  float display_params_[8] = {0.95F, 0.82F, 1.30F, 0.24F, 1.08F, 1.0F, 1.0F, 1.0F};
  /// Blend mode of the draw currently being recorded (``draw`` -> ``draw_instanced``).
  bool pending_alpha_ = false;
  bool pending_additive_ = false;
  bool pending_multiply_ = false;
  bool pending_depth_test_ = true;
  VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
  VkDescriptorSet ubo_set_ = VK_NULL_HANDLE;
  VkDescriptorSet palette_set_ = VK_NULL_HANDLE;
  Buffer palettes_{};
  Buffer upload_staging_{};
  std::uint32_t palette_slot_ = 0;
  VkSampler sampler_ = VK_NULL_HANDLE;
  float max_anisotropy_ = 1.0F;

  VkImage color_image_ = VK_NULL_HANDLE;
  VkDeviceMemory color_memory_ = VK_NULL_HANDLE;
  VkImageView color_view_ = VK_NULL_HANDLE;
  VkImage depth_image_ = VK_NULL_HANDLE;
  VkDeviceMemory depth_memory_ = VK_NULL_HANDLE;
  VkImageView depth_view_ = VK_NULL_HANDLE;
  VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
  // HDR post-chain targets (created with the LDR targets in create_targets).
  OwnedImage scene_resolve_{};
  OwnedImage scene_multisample_{};
  OwnedImage scene_depth_{};
  OwnedImage bloom_a_{};
  OwnedImage bloom_b_{};
  VkFramebuffer scene_framebuffer_ = VK_NULL_HANDLE;
  VkFramebuffer bloom_a_framebuffer_ = VK_NULL_HANDLE;
  VkFramebuffer bloom_b_framebuffer_ = VK_NULL_HANDLE;
  VkFramebuffer composite_framebuffer_ = VK_NULL_HANDLE;
  VkFramebuffer overlay_framebuffer_ = VK_NULL_HANDLE;
  VkSampler post_sampler_ = VK_NULL_HANDLE;
  VkDescriptorPool post_pool_ = VK_NULL_HANDLE;
  VkDescriptorSet post_set_mask_ = VK_NULL_HANDLE;
  VkDescriptorSet post_set_blur_h_ = VK_NULL_HANDLE;
  VkDescriptorSet post_set_blur_v_ = VK_NULL_HANDLE;
  VkDescriptorSet post_set_composite_ = VK_NULL_HANDLE;
  Buffer readback_{};
  bool targets_ready_ = false;

  Buffer ubo_{};
  FrameUniforms uniforms_{};
  TextureSlot white_{};
  std::map<const Texture*, TextureSlot> image_slots_;
  std::map<TextureKey, TextureSetSlot> texture_sets_;
  std::map<const MeshData*, MeshSlot> meshes_;
  /// Meshes whose contents change every frame; never trusted to the cache.
  std::set<const MeshData*> dynamic_meshes_;
  std::vector<Buffer> frame_buffers_;
  /// Instance data for the whole frame in one buffer, one offset per draw.
  /// Allocating a buffer per draw does not scale to a level's batch count.
  Buffer instance_arena_{};
  std::size_t instance_cursor_ = 0;
  std::size_t instance_demand_ = 0;
  std::uint32_t uniform_slot_ = 0;
  /// Per-draw shading state taken from the DrawItem: the shader applies the same
  /// tint and alpha cutout as the software reference.
  bool pending_alpha_test_ = false;
  bool pending_luminance_ = false;
  const Texture* pending_tint_mask_ = nullptr;
  float pending_tint_[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  float pending_glow_[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  bool pending_world_lit_ = false;
  Mat4 pending_world_{};
  WorldLighting pending_lighting_{};
  const Texture* pending_lightmap_ = nullptr;
  const Texture* pending_normal_map_ = nullptr;
  const Texture* pending_specular_mask_ = nullptr;
  bool pending_fog_enabled_ = false;
  float pending_fog_colour_[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  float pending_fog_params_[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  float pending_falloff_[4] = {0.0F, 0.0F, 1.5F, 1.5F};
  float pending_specular_mult_ = 1.0F;
  float pending_view_position_[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  std::uint32_t draw_index_ = 0;
  /// Next free bone matrix slot in the palette buffer, reset every frame.
  /// Without this every draw wrote at offset 0 and all draws sampled the last
  /// palette that happened to be uploaded.
  std::size_t palette_cursor_ = 0;
  /// Most recent palette uploaded this frame: every batch of one actor shares
  /// the same palette pointer, so consecutive draws reuse its slab instead of
  /// copying 133 bone matrices per body part.
  const Mat4* palette_reuse_ptr_ = nullptr;
  std::size_t palette_reuse_base_ = 0;
  std::size_t palette_reuse_count_ = 0;


  // Optional window target: when present, frames are blitted to a swapchain and
  // presented instead of being copied back to host memory.
  const WindowTarget* target_ = nullptr;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkFormat swap_format_ = VK_FORMAT_B8G8R8A8_UNORM;
  VkExtent2D swap_extent_{0, 0};
  std::vector<VkImage> swap_images_;
  std::vector<VkImageView> swap_views_;
  VkSemaphore image_available_ = VK_NULL_HANDLE;
  VkSemaphore render_finished_ = VK_NULL_HANDLE;
  std::uint32_t swap_index_ = 0;
  bool swap_acquired_ = false;
  bool swap_needs_recreate_ = false;

  [[nodiscard]] bool presenting() const noexcept { return swapchain_ != VK_NULL_HANDLE; }
  bool swapchain_extent_stale();
  void create_swapchain();
  void destroy_swapchain();

  std::int32_t width_ = 0;
  std::int32_t height_ = 0;
  bool recording_ = false;
};

VulkanBackend::VulkanBackend(const WindowTarget* target) : target_(target) {
  create_instance();
  if (target_ != nullptr) {
    surface_ = target_->create_surface(instance_);
    if (surface_ == VK_NULL_HANDLE) {
      throw std::runtime_error("vulkan surface creation failed");
    }
  }
  create_device();
  create_command_resources();

  // Nearest/no-mips is the parity mode used by the reference tests; the default
  // is trilinear + anisotropy, without which textured surfaces crawl and flicker
  // while the camera moves.
  const bool nearest_only = std::getenv("DAO_VK_NEAREST") != nullptr;
  VkSamplerCreateInfo sampler{};
  sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sampler.magFilter = nearest_only ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
  sampler.minFilter = nearest_only ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
  sampler.mipmapMode = nearest_only ? VK_SAMPLER_MIPMAP_MODE_NEAREST
                                    : VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler.maxLod = nearest_only ? 0.0F : VK_LOD_CLAMP_NONE;
  sampler.minLod = 0.0F;
  sampler.anisotropyEnable = !nearest_only && max_anisotropy_ > 1.0F;
  sampler.maxAnisotropy = sampler.anisotropyEnable ? std::min(8.0F, max_anisotropy_) : 1.0F;
  if (vkCreateSampler(device_, &sampler, nullptr, &sampler_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateSampler failed");
  }

  ubo_ = create_buffer(static_cast<std::size_t>(kUniformSlotSize) * kUniformSlots,
                       VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  create_pipeline();

  Texture white;
  white.width = 1;
  white.height = 1;
  white.rgba = {255, 255, 255, 255};
  if (!upload_texture(white, white_)) {
    throw std::runtime_error("white texture upload failed");
  }
  g_available = true;
}

VulkanBackend::~VulkanBackend() {
  if (device_ == VK_NULL_HANDLE) {
    if (instance_ != VK_NULL_HANDLE) {
      vkDestroyInstance(instance_, nullptr);
    }
    return;
  }
  vkDeviceWaitIdle(device_);
  destroy_targets();
  destroy_owned_image(scene_resolve_);
  destroy_owned_image(scene_multisample_);
  destroy_owned_image(scene_depth_);
  destroy_owned_image(bloom_a_);
  destroy_owned_image(bloom_b_);
  for (auto& buffer : frame_buffers_) {
    destroy_buffer(buffer);
  }
  frame_buffers_.clear();

  // Grow the instance arena to cover the previous frame with headroom. Growth
  // must happen before recording: recorded commands reference the buffer handle.
  const std::size_t needed = instance_demand_ + instance_demand_ / 2 + (1U << 20U);
  if (instance_arena_.buffer == VK_NULL_HANDLE || instance_arena_.size < needed) {
    destroy_buffer(instance_arena_);
    instance_arena_ = create_buffer(
        needed, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  }
  instance_cursor_ = 0;
  instance_demand_ = 0;
  draw_index_ = 0;
  // Per-frame cursors: without these the uniform and palette arenas wrap into
  // stale slots once a frame has enough draws (or after a dozen frames).
  uniform_slot_ = 0;
  palette_cursor_ = 0;
  palette_reuse_ptr_ = nullptr;
  palette_reuse_base_ = 0;
  palette_reuse_count_ = 0;
  for (auto& [key, slot] : image_slots_) {
    static_cast<void>(key);
    if (slot.view != VK_NULL_HANDLE) {
      vkDestroyImageView(device_, slot.view, nullptr);
    }
    if (slot.image != VK_NULL_HANDLE) {
      vkDestroyImage(device_, slot.image, nullptr);
    }
    if (slot.memory != VK_NULL_HANDLE) {
      vkFreeMemory(device_, slot.memory, nullptr);
    }
  }
  for (auto& [key, slot] : texture_sets_) {
    static_cast<void>(key);
    if (slot.set != VK_NULL_HANDLE) {
      vkFreeDescriptorSets(device_, descriptor_pool_, 1, &slot.set);
    }
  }
  if (white_.view != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, white_.view, nullptr);
  }
  if (white_.image != VK_NULL_HANDLE) {
    vkDestroyImage(device_, white_.image, nullptr);
  }
  if (white_.memory != VK_NULL_HANDLE) {
    vkFreeMemory(device_, white_.memory, nullptr);
  }
  destroy_buffer(readback_);
  destroy_buffer(ubo_);
  destroy_buffer(palettes_);
  destroy_buffer(upload_staging_);
  vkDestroySampler(device_, sampler_, nullptr);
  if (post_sampler_ != VK_NULL_HANDLE) vkDestroySampler(device_, post_sampler_, nullptr);
  vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
  if (post_pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device_, post_pool_, nullptr);
  const auto destroy_set = [&](ScenePipelines& set) {
    for (VkPipeline* pipeline : {&set.opaque, &set.alpha, &set.alpha_depth, &set.additive,
                                 &set.background, &set.multiply}) {
      if (*pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device_, *pipeline, nullptr);
    }
  };
  destroy_set(legacy_pipelines_);
  destroy_set(hdr_pipelines_);
  destroy_set(overlay_pipelines_);
  if (post_mask_pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device_, post_mask_pipeline_, nullptr);
  if (post_blur_pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device_, post_blur_pipeline_, nullptr);
  if (post_composite_pipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device_, post_composite_pipeline_, nullptr);
  vkDestroyPipelineLayout(device_, post_pipeline_layout_, nullptr);
  vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
  destroy_swapchain();
  if (surface_ != VK_NULL_HANDLE) {
    vkDestroySurfaceKHR(instance_, surface_, nullptr);
    surface_ = VK_NULL_HANDLE;
  }
  vkDestroyRenderPass(device_, render_pass_, nullptr);
  if (hdr_render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, hdr_render_pass_, nullptr);
  if (bloom_render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, bloom_render_pass_, nullptr);
  if (composite_render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, composite_render_pass_, nullptr);
  if (overlay_render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, overlay_render_pass_, nullptr);
  vkDestroyDescriptorSetLayout(device_, post_layout_, nullptr);
  vkDestroyDescriptorSetLayout(device_, ubo_layout_, nullptr);
  vkDestroyDescriptorSetLayout(device_, texture_layout_, nullptr);
  vkDestroyDescriptorSetLayout(device_, palette_layout_, nullptr);
  vkDestroyFence(device_, fence_, nullptr);
  vkDestroyCommandPool(device_, command_pool_, nullptr);
  vkDestroyDevice(device_, nullptr);
  vkDestroyInstance(instance_, nullptr);
}

void VulkanBackend::create_instance() {
  VkApplicationInfo app{};
  app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "dao-port";
  app.apiVersion = VK_API_VERSION_1_1;

  std::vector<const char*> layers;
  if (std::getenv("DAO_VULKAN_VALIDATION") != nullptr &&
      has_layer("VK_LAYER_KHRONOS_validation")) {
    layers.push_back("VK_LAYER_KHRONOS_validation");
  }
  std::vector<const char*> extensions;
  if (target_ != nullptr) {
    extensions = target_->instance_extensions;
  }
  VkInstanceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  info.pApplicationInfo = &app;
  info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
  info.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();
  info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
  info.ppEnabledExtensionNames = extensions.empty() ? nullptr : extensions.data();
  const auto result = vkCreateInstance(&info, nullptr, &instance_);
  if (result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkCreateInstance", result));
  }
}

void VulkanBackend::create_device() {
  std::uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  if (count == 0) {
    throw std::runtime_error("no Vulkan physical device");
  }
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(instance_, &count, devices.data());
  physical_ = devices.front();

  std::uint32_t families = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(physical_, &families, nullptr);
  std::vector<VkQueueFamilyProperties> properties(families);
  vkGetPhysicalDeviceQueueFamilyProperties(physical_, &families, properties.data());
  bool found = false;
  for (std::uint32_t index = 0; index < families; ++index) {
    if ((properties[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
      queue_family_ = index;
      found = true;
      break;
    }
  }
  if (!found) {
    throw std::runtime_error("no graphics queue family");
  }

  const float priority = 1.0F;
  VkDeviceQueueCreateInfo queue{};
  queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  queue.queueFamilyIndex = queue_family_;
  queue.queueCount = 1;
  queue.pQueuePriorities = &priority;
  std::vector<const char*> device_extensions;
  if (target_ != nullptr) {
    device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
  }
  VkDeviceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  info.queueCreateInfoCount = 1;
  info.pQueueCreateInfos = &queue;
  info.enabledExtensionCount = static_cast<std::uint32_t>(device_extensions.size());
  info.ppEnabledExtensionNames = device_extensions.empty() ? nullptr : device_extensions.data();
  const auto result = vkCreateDevice(physical_, &info, nullptr, &device_);
  if (result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkCreateDevice", result));
  }
  vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
  VkPhysicalDeviceProperties device_properties{};
  vkGetPhysicalDeviceProperties(physical_, &device_properties);
  max_anisotropy_ = device_properties.limits.maxSamplerAnisotropy;
  supported_samples_ = device_properties.limits.framebufferColorSampleCounts &
                       device_properties.limits.framebufferDepthSampleCounts;
}

void VulkanBackend::create_command_resources() {
  VkCommandPoolCreateInfo pool{};
  pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = queue_family_;
  if (vkCreateCommandPool(device_, &pool, nullptr, &command_pool_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateCommandPool failed");
  }
  VkCommandBufferAllocateInfo allocate{};
  allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  allocate.commandPool = command_pool_;
  allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  allocate.commandBufferCount = 1;
  if (vkAllocateCommandBuffers(device_, &allocate, &command_) != VK_SUCCESS) {
    throw std::runtime_error("vkAllocateCommandBuffers failed");
  }
  VkFenceCreateInfo fence{};
  fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  if (vkCreateFence(device_, &fence, nullptr, &fence_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateFence failed");
  }
}

std::uint32_t VulkanBackend::memory_type(std::uint32_t bits,
                                         VkMemoryPropertyFlags flags) const {
  VkPhysicalDeviceMemoryProperties memory{};
  vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
  for (std::uint32_t index = 0; index < memory.memoryTypeCount; ++index) {
    if ((bits & (1U << index)) != 0 &&
        (memory.memoryTypes[index].propertyFlags & flags) == flags) {
      return index;
    }
  }
  throw std::runtime_error("no suitable Vulkan memory type");
}

VulkanBackend::Buffer VulkanBackend::create_buffer(std::size_t size, VkBufferUsageFlags usage,
                                                   VkMemoryPropertyFlags flags) {
  Buffer result;
  result.size = size;
  VkBufferCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  info.size = size;
  info.usage = usage;
  info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (vkCreateBuffer(device_, &info, nullptr, &result.buffer) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateBuffer failed");
  }
  VkMemoryRequirements requirements{};
  vkGetBufferMemoryRequirements(device_, result.buffer, &requirements);
  VkMemoryAllocateInfo allocate{};
  allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  allocate.allocationSize = requirements.size;
  allocate.memoryTypeIndex = memory_type(requirements.memoryTypeBits, flags);
  if (vkAllocateMemory(device_, &allocate, nullptr, &result.memory) != VK_SUCCESS) {
    throw std::runtime_error("vkAllocateMemory failed");
  }
  vkBindBufferMemory(device_, result.buffer, result.memory, 0);
  if ((flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
    vkMapMemory(device_, result.memory, 0, size, 0, &result.mapped);
  }
  return result;
}

void VulkanBackend::destroy_buffer(Buffer& buffer) {
  if (buffer.buffer == VK_NULL_HANDLE) {
    return;
  }
  vkDestroyBuffer(device_, buffer.buffer, nullptr);
  vkFreeMemory(device_, buffer.memory, nullptr);
  buffer = {};
}

void VulkanBackend::write_buffer(Buffer& buffer, const void* data, std::size_t size) {
  if (buffer.mapped == nullptr || size == 0) {
    return;
  }
  std::memcpy(buffer.mapped, data, size);
}

VulkanBackend::Buffer VulkanBackend::create_device_buffer(std::size_t size,
                                                          VkBufferUsageFlags usage,
                                                          const void* data) {
  if (size == 0) {
    return {};
  }
  // Geometry lives in device-local memory: streaming a level's vertex and
  // index data from host-visible memory over PCIe every frame cost ~15 ms on a
  // discrete GPU and capped the interactive scene at ~40 fps. Upload once
  // through a staging buffer, then let the GPU read its own VRAM.
  Buffer staging = create_buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  write_buffer(staging, data, size);
  Buffer result = create_buffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  one_time([&](VkCommandBuffer command) {
    VkBufferCopy region{};
    region.size = static_cast<VkDeviceSize>(size);
    vkCmdCopyBuffer(command, staging.buffer, result.buffer, 1, &region);
  });
  destroy_buffer(staging);
  return result;
}

void VulkanBackend::one_time(const std::function<void(VkCommandBuffer)>& record) {
  VkCommandBufferAllocateInfo allocate{};
  allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  allocate.commandPool = command_pool_;
  allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  allocate.commandBufferCount = 1;
  VkCommandBuffer buffer = VK_NULL_HANDLE;
  vkAllocateCommandBuffers(device_, &allocate, &buffer);
  VkCommandBufferBeginInfo begin{};
  begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(buffer, &begin);
  record(buffer);
  vkEndCommandBuffer(buffer);

  VkFenceCreateInfo fence_info{};
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  VkFence fence = VK_NULL_HANDLE;
  vkCreateFence(device_, &fence_info, nullptr, &fence);
  const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1,
                            &buffer, 0, nullptr};
  vkQueueSubmit(queue_, 1, &submit, fence);
  vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
  vkDestroyFence(device_, fence, nullptr);
  vkFreeCommandBuffers(device_, command_pool_, 1, &buffer);
}

bool VulkanBackend::upload_texture(const Texture& texture, TextureSlot& slot) {
  if (texture.width <= 0 || texture.height <= 0 || texture.rgba.empty()) {
    return false;
  }
  const auto bytes = texture.rgba.size();
  // Reuse one host staging buffer for texture uploads.  The menu overlay is
  // re-uploaded on every hover animation frame; allocating/freeing an 8 MB
  // buffer each time caused allocator stalls and uneven frametimes.
  if (upload_staging_.buffer == VK_NULL_HANDLE || upload_staging_.size < bytes) {
    destroy_buffer(upload_staging_);
    upload_staging_ = create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  }
  Buffer staging_ref = upload_staging_;
  write_buffer(staging_ref, texture.rgba.data(), bytes);
  VkBuffer staging_handle = upload_staging_.buffer;

  const auto max_dimension =
      static_cast<std::uint32_t>(std::max(texture.width, texture.height));
  std::uint32_t mip_levels = 1;
  if (texture.mipmaps) {
    while ((1U << mip_levels) <= max_dimension) {
      ++mip_levels;
    }
  }
  // Mutable textures (the menu overlay) keep the same pointer and image; only
  // their contents are copied again.  Recreating the VkImage and its memory on
  // every hover redraw leaked GPU resources and broke the pointer-keyed cache.
  const bool reuse_image = slot.image != VK_NULL_HANDLE && slot.view != VK_NULL_HANDLE &&
                           slot.width == texture.width && slot.height == texture.height &&
                           slot.mipmaps == texture.mipmaps;
  if (!reuse_image) {
    if (slot.view != VK_NULL_HANDLE) {
      vkDestroyImageView(device_, slot.view, nullptr);
      slot.view = VK_NULL_HANDLE;
      // Cached descriptor sets must be rewritten even if the driver recycles
      // the same VkImageView handle value (comparing handles alone misses it).
      ++texture_generation_;
    }
    if (slot.image != VK_NULL_HANDLE) {
      vkDestroyImage(device_, slot.image, nullptr);
      slot.image = VK_NULL_HANDLE;
    }
    if (slot.memory != VK_NULL_HANDLE) {
      vkFreeMemory(device_, slot.memory, nullptr);
      slot.memory = VK_NULL_HANDLE;
    }
  }

  if (!reuse_image) {
    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_UNORM;
    image.extent = {static_cast<std::uint32_t>(texture.width),
                    static_cast<std::uint32_t>(texture.height), 1};
    image.mipLevels = mip_levels;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                  VK_IMAGE_USAGE_SAMPLED_BIT;
    if (vkCreateImage(device_, &image, nullptr, &slot.image) != VK_SUCCESS) {
      return false;
    }
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, slot.image, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex = memory_type(requirements.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    const auto image_allocate =
        vkAllocateMemory(device_, &allocate, nullptr, &slot.memory);
    if (image_allocate != VK_SUCCESS) {
      if (std::getenv("DAO_VK_DIAG") != nullptr) {
        std::fprintf(stderr, "texture image allocation failed: %s (%dx%d, %llu bytes)\n",
                     error_text("vkAllocateMemory", image_allocate).c_str(), texture.width,
                     texture.height,
                     static_cast<unsigned long long>(requirements.size));
      }
      vkDestroyImage(device_, slot.image, nullptr);
      slot.image = VK_NULL_HANDLE;
      slot.memory = VK_NULL_HANDLE;
      return false;
    }
    vkBindImageMemory(device_, slot.image, slot.memory, 0);
  }

  one_time([&](VkCommandBuffer buffer) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = slot.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {static_cast<std::uint32_t>(texture.width),
                          static_cast<std::uint32_t>(texture.height), 1};
    vkCmdCopyBufferToImage(buffer, staging_handle, slot.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    // Mip chain: without it, distant and grazing surfaces crawl as the camera
    // moves (the sampler has a single level and picks aliasing-prone texels).
    std::uint32_t previous_width = static_cast<std::uint32_t>(texture.width);
    std::uint32_t previous_height = static_cast<std::uint32_t>(texture.height);
    for (std::uint32_t level = 1; level < mip_levels; ++level) {
      VkImageMemoryBarrier to_source = barrier;
      to_source.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 1, 0, 1};
      to_source.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      to_source.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      to_source.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      to_source.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      vkCmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                           &to_source);

      const std::uint32_t next_width = std::max(1U, previous_width >> 1U);
      const std::uint32_t next_height = std::max(1U, previous_height >> 1U);
      VkImageBlit blit{};
      blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
      blit.srcOffsets[1] = {static_cast<std::int32_t>(previous_width),
                            static_cast<std::int32_t>(previous_height), 1};
      blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
      blit.dstOffsets[1] = {static_cast<std::int32_t>(next_width),
                            static_cast<std::int32_t>(next_height), 1};
      vkCmdBlitImage(buffer, slot.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, slot.image,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

      VkImageMemoryBarrier to_final = to_source;
      to_final.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
      to_final.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      to_final.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      to_final.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      to_final.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      vkCmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                           &to_final);
      previous_width = next_width;
      previous_height = next_height;
    }

    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip_levels > 1 ? mip_levels - 1 : 0, 1,
                                0, 1};
    vkCmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &barrier);
  });

  if (slot.view == VK_NULL_HANDLE) {
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = slot.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = VK_FORMAT_R8G8B8A8_UNORM;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mip_levels, 0, 1};
    if (vkCreateImageView(device_, &view, nullptr, &slot.view) != VK_SUCCESS) {
      return false;
    }
  }
  slot.revision = texture.revision;
  slot.instance_id = texture.instance_id;
  slot.width = texture.width;
  slot.height = texture.height;
  slot.mipmaps = texture.mipmaps;
  return true;
}

void VulkanBackend::create_pipeline() {
  VkDescriptorSetLayoutBinding ubo_binding{};
  ubo_binding.binding = 0;
  ubo_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
  ubo_binding.descriptorCount = 1;
  ubo_binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo ubo_info{};
  ubo_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  ubo_info.bindingCount = 1;
  ubo_info.pBindings = &ubo_binding;
  if (vkCreateDescriptorSetLayout(device_, &ubo_info, nullptr, &ubo_layout_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorSetLayout (ubo) failed");
  }

  std::array<VkDescriptorSetLayoutBinding, 5> texture_bindings{};
  texture_bindings[0].binding = 0;  // diffuse
  texture_bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  texture_bindings[0].descriptorCount = 1;
  texture_bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  texture_bindings[1].binding = 1;  // tint mask
  texture_bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  texture_bindings[1].descriptorCount = 1;
  texture_bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  texture_bindings[2].binding = 2;  // baked lightmap
  texture_bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  texture_bindings[2].descriptorCount = 1;
  texture_bindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  texture_bindings[3].binding = 3;  // normal map
  texture_bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  texture_bindings[3].descriptorCount = 1;
  texture_bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  texture_bindings[4].binding = 4;  // specular mask
  texture_bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  texture_bindings[4].descriptorCount = 1;
  texture_bindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  VkDescriptorSetLayoutCreateInfo texture_info{};
  texture_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  texture_info.bindingCount = static_cast<std::uint32_t>(texture_bindings.size());
  texture_info.pBindings = texture_bindings.data();
  if (vkCreateDescriptorSetLayout(device_, &texture_info, nullptr, &texture_layout_) !=
      VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorSetLayout (texture) failed");
  }

  VkDescriptorSetLayoutBinding palette_binding{};
  palette_binding.binding = 0;
  palette_binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  palette_binding.descriptorCount = 1;
  palette_binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
  VkDescriptorSetLayoutCreateInfo palette_info{};
  palette_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  palette_info.bindingCount = 1;
  palette_info.pBindings = &palette_binding;
  if (vkCreateDescriptorSetLayout(device_, &palette_info, nullptr, &palette_layout_) !=
      VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorSetLayout (palette) failed");
  }

  std::array<VkDescriptorPoolSize, 3> sizes{};
  sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
  sizes[0].descriptorCount = 1;
  sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  sizes[1].descriptorCount = kMaxTextures * 5;
  sizes[2].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  sizes[2].descriptorCount = 1;
  VkDescriptorPoolCreateInfo pool{};
  pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool.maxSets = kMaxTextures + 1;
  pool.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
  pool.pPoolSizes = sizes.data();
  if (vkCreateDescriptorPool(device_, &pool, nullptr, &descriptor_pool_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorPool failed");
  }
  VkDescriptorSetAllocateInfo allocate{};
  allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  allocate.descriptorPool = descriptor_pool_;
  allocate.descriptorSetCount = 1;
  allocate.pSetLayouts = &ubo_layout_;
  if (vkAllocateDescriptorSets(device_, &allocate, &ubo_set_) != VK_SUCCESS) {
    throw std::runtime_error("vkAllocateDescriptorSets (ubo) failed");
  }
  VkDescriptorBufferInfo ubo_buffer_info{};
  ubo_buffer_info.buffer = ubo_.buffer;
  ubo_buffer_info.offset = 0;
  ubo_buffer_info.range = kUniformSlotSize;
  VkWriteDescriptorSet write{};
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = ubo_set_;
  write.dstBinding = 0;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
  write.pBufferInfo = &ubo_buffer_info;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);

  palettes_ = create_buffer(static_cast<std::size_t>(kPaletteSlotSize) * kPaletteSlots,
                            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  VkDescriptorSetAllocateInfo palette_allocate = allocate;
  palette_allocate.pSetLayouts = &palette_layout_;
  if (vkAllocateDescriptorSets(device_, &palette_allocate, &palette_set_) != VK_SUCCESS) {
    throw std::runtime_error("vkAllocateDescriptorSets (palette) failed");
  }
  VkDescriptorBufferInfo palette_buffer_info{};
  palette_buffer_info.buffer = palettes_.buffer;
  palette_buffer_info.offset = 0;
  palette_buffer_info.range = static_cast<std::size_t>(kPaletteSlotSize) * kPaletteSlots;
  VkWriteDescriptorSet palette_write{};
  palette_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  palette_write.dstSet = palette_set_;
  palette_write.dstBinding = 0;
  palette_write.descriptorCount = 1;
  palette_write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  palette_write.pBufferInfo = &palette_buffer_info;
  vkUpdateDescriptorSets(device_, 1, &palette_write, 0, nullptr);

  VkPushConstantRange range{};
  range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
  range.size = sizeof(PushConstants);
  const std::array<VkDescriptorSetLayout, 3> sets{ubo_layout_, texture_layout_,
                                                  palette_layout_};
  VkPipelineLayoutCreateInfo layout{};
  layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  layout.setLayoutCount = static_cast<std::uint32_t>(sets.size());
  layout.pSetLayouts = sets.data();
  layout.pushConstantRangeCount = 1;
  layout.pPushConstantRanges = &range;
  if (vkCreatePipelineLayout(device_, &layout, nullptr, &pipeline_layout_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreatePipelineLayout failed");
  }

  create_fixed_render_passes();
  create_scene_render_passes();
  create_hdr_scene_render_pass();
  create_scene_pipeline_set(render_pass_, VK_SAMPLE_COUNT_1_BIT, legacy_pipelines_);
  create_scene_pipeline_set(hdr_render_pass_, sample_count_, hdr_pipelines_);
  create_scene_pipeline_set(overlay_render_pass_, VK_SAMPLE_COUNT_1_BIT, overlay_pipelines_);
  create_post_pipelines();
}

OwnedImage VulkanBackend::create_owned_image(std::uint32_t width,
                                                              std::uint32_t height,
                                                              VkFormat format,
                                                              VkSampleCountFlagBits samples,
                                                              VkImageUsageFlags usage,
                                                              bool depth_view) {
  OwnedImage out{};
  out.width = width;
  out.height = height;
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = format;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = samples;
  info.tiling = VK_IMAGE_TILING_OPTIMAL;
  info.usage = usage;
  info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(device_, &info, nullptr, &out.image) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateImage failed");
  }
  VkMemoryRequirements requirements{};
  vkGetImageMemoryRequirements(device_, out.image, &requirements);
  VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocate.allocationSize = requirements.size;
  allocate.memoryTypeIndex = memory_type(requirements.memoryTypeBits,
                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (vkAllocateMemory(device_, &allocate, nullptr, &out.memory) != VK_SUCCESS) {
    throw std::runtime_error("vkAllocateMemory failed");
  }
  vkBindImageMemory(device_, out.image, out.memory, 0);
  VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  view.image = out.image;
  view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view.format = format;
  view.subresourceRange.aspectMask = depth_view ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                : VK_IMAGE_ASPECT_COLOR_BIT;
  view.subresourceRange.levelCount = 1;
  view.subresourceRange.layerCount = 1;
  if (vkCreateImageView(device_, &view, nullptr, &out.view) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateImageView failed");
  }
  return out;
}

void VulkanBackend::destroy_owned_image(OwnedImage& image) {
  if (image.view != VK_NULL_HANDLE) {
    vkDestroyImageView(device_, image.view, nullptr);
  }
  if (image.image != VK_NULL_HANDLE) {
    vkDestroyImage(device_, image.image, nullptr);
  }
  if (image.memory != VK_NULL_HANDLE) {
    vkFreeMemory(device_, image.memory, nullptr);
  }
  image = OwnedImage{};
}

void VulkanBackend::create_scene_render_passes() {
  VkAttachmentDescription attachments[2]{};
  attachments[0].format = VK_FORMAT_R8G8B8A8_UNORM;
  attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  attachments[1].format = VK_FORMAT_D32_SFLOAT;
  attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
  attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &color_ref;
  subpass.pDepthStencilAttachment = &depth_ref;
  VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  pass.attachmentCount = 2;
  pass.pAttachments = attachments;
  pass.subpassCount = 1;
  pass.pSubpasses = &subpass;
  if (vkCreateRenderPass(device_, &pass, nullptr, &render_pass_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateRenderPass (legacy scene) failed");
  }
}

void VulkanBackend::create_fixed_render_passes() {
  // Single-sample colour-only render passes for bloom targets, the composite
  // output (the existing LDR colour image) and the overlay layer drawn after
  // post-processing.
  const auto single_attachment_pass = [&](VkFormat format, VkAttachmentLoadOp loadOp,
                                          VkImageLayout initial, VkImageLayout final_layout,
                                          VkRenderPass* out) {
    VkAttachmentDescription attachment{};
    attachment.format = format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = loadOp;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = initial;
    attachment.finalLayout = final_layout;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;
    VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    pass.attachmentCount = 1;
    pass.pAttachments = &attachment;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    if (vkCreateRenderPass(device_, &pass, nullptr, out) != VK_SUCCESS) {
      throw std::runtime_error("vkCreateRenderPass (post) failed");
    }
  };
  single_attachment_pass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_ATTACHMENT_LOAD_OP_CLEAR,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                         &bloom_render_pass_);
  single_attachment_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_ATTACHMENT_LOAD_OP_CLEAR,
                         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                         &composite_render_pass_);
  single_attachment_pass(VK_FORMAT_R8G8B8A8_UNORM, VK_ATTACHMENT_LOAD_OP_LOAD,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, &overlay_render_pass_);
}

void VulkanBackend::create_hdr_scene_render_pass() {
  if (hdr_render_pass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(device_, hdr_render_pass_, nullptr);
    hdr_render_pass_ = VK_NULL_HANDLE;
  }
  const bool multisampled = sample_count_ != VK_SAMPLE_COUNT_1_BIT;
  std::array<VkAttachmentDescription, 3> attachments{};
  attachments[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
  attachments[0].samples = sample_count_;
  attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[0].storeOp = multisampled ? VK_ATTACHMENT_STORE_OP_DONT_CARE
                                        : VK_ATTACHMENT_STORE_OP_STORE;
  attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[0].finalLayout = multisampled
                                   ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                   : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  std::uint32_t attachment_count = 1;
  VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkAttachmentReference resolve_ref{};
  if (multisampled) {
    attachments[1].format = VK_FORMAT_R16G16B16A16_SFLOAT;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    resolve_ref = {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    attachment_count = 2;
  }
  const std::uint32_t depth_index = multisampled ? 2U : 1U;
  attachments[depth_index].format = VK_FORMAT_D32_SFLOAT;
  attachments[depth_index].samples = sample_count_;
  attachments[depth_index].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  attachments[depth_index].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[depth_index].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachments[depth_index].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachments[depth_index].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachments[depth_index].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
  attachment_count = depth_index + 1;
  VkAttachmentReference depth_ref{depth_index,
                                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &color_ref;
  subpass.pResolveAttachments = multisampled ? &resolve_ref : nullptr;
  subpass.pDepthStencilAttachment = &depth_ref;
  VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  pass.attachmentCount = attachment_count;
  pass.pAttachments = attachments.data();
  pass.subpassCount = 1;
  pass.pSubpasses = &subpass;
  if (vkCreateRenderPass(device_, &pass, nullptr, &hdr_render_pass_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateRenderPass (HDR scene) failed");
  }
}

void VulkanBackend::create_scene_pipeline_set(VkRenderPass pass, VkSampleCountFlagBits samples,
                                              ScenePipelines& out) {
  VkPipelineShaderStageCreateInfo stages[2]{};
  VkShaderModule modules[3]{};
  const std::pair<const std::uint32_t*, std::size_t> blobs[3] = {
      {dao_simple_vert_spv, shaders::kSimpleVertSize},
      {dao_simple_frag_spv, shaders::kSimpleFragSize},
      {dao_display_multiply_spv, shaders::kDisplayMultiplySize}};
  const VkShaderStageFlagBits stage_bits[2] = {VK_SHADER_STAGE_VERTEX_BIT,
                                               VK_SHADER_STAGE_FRAGMENT_BIT};
  for (int index = 0; index < 3; ++index) {
    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    module.codeSize = blobs[index].second;
    module.pCode = blobs[index].first;
    if (vkCreateShaderModule(device_, &module, nullptr, &modules[index]) != VK_SUCCESS) {
      throw std::runtime_error("vkCreateShaderModule failed");
    }
  }
  for (int index = 0; index < 2; ++index) {
    stages[index].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[index].stage = stage_bits[index];
    stages[index].pName = "main";
    stages[index].module = modules[index];
  }
  std::array<VkVertexInputBindingDescription, 2> bindings{};
  bindings[0] = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
  bindings[1] = {1, 80, VK_VERTEX_INPUT_RATE_INSTANCE};
  std::array<VkVertexInputAttributeDescription, 12> attributes{};
  attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, px)};
  attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, nx)};
  attributes[2] = {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)};
  attributes[3] = {3, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(Vertex, bones)};
  attributes[4] = {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, weights)};
  attributes[5] = {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
  attributes[6] = {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16};
  attributes[7] = {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32};
  attributes[8] = {8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48};
  attributes[9] = {9, 1, VK_FORMAT_R32_UINT, 64};
  attributes[10] = {10, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, lr)};
  attributes[11] = {11, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u2)};
  VkPipelineVertexInputStateCreateInfo vertex_input{
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertex_input.vertexBindingDescriptionCount = static_cast<std::uint32_t>(bindings.size());
  vertex_input.pVertexBindingDescriptions = bindings.data();
  vertex_input.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
  vertex_input.pVertexAttributeDescriptions = attributes.data();
  VkPipelineInputAssemblyStateCreateInfo assembly{
      VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport{
      VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster{
      VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  const char* cull_setting = std::getenv("DAO_CULL");
  const int cull_mode = cull_setting != nullptr ? std::atoi(cull_setting) : 0;
  raster.cullMode = cull_mode == 0
                        ? VK_CULL_MODE_NONE
                        : (cull_mode == 2 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT);
  raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
  raster.lineWidth = 1.0F;
  VkPipelineMultisampleStateCreateInfo multisample{
      VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = samples;
  VkPipelineDepthStencilStateCreateInfo depth{
      VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  const bool depth_test = std::getenv("DAO_VK_NODEPTH") == nullptr;
  depth.depthTestEnable = depth_test ? VK_TRUE : VK_FALSE;
  depth.depthWriteEnable = depth_test ? VK_TRUE : VK_FALSE;
  depth.depthCompareOp = VK_COMPARE_OP_LESS;
  depth.minDepthBounds = 0.0F;
  depth.maxDepthBounds = 1.0F;
  VkPipelineColorBlendAttachmentState blend_attachment{};
  blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blend{
      VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blend.attachmentCount = 1;
  blend.pAttachments = &blend_attachment;
  const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                           VK_DYNAMIC_STATE_SCISSOR,
                                           VK_DYNAMIC_STATE_DEPTH_BIAS};
  VkPipelineDynamicStateCreateInfo dynamic{
      VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamic_states;
  VkGraphicsPipelineCreateInfo pipeline{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  pipeline.stageCount = 2;
  pipeline.pStages = stages;
  pipeline.pVertexInputState = &vertex_input;
  pipeline.pInputAssemblyState = &assembly;
  pipeline.pViewportState = &viewport;
  pipeline.pRasterizationState = &raster;
  pipeline.pMultisampleState = &multisample;
  pipeline.pDepthStencilState = &depth;
  pipeline.pColorBlendState = &blend;
  pipeline.pDynamicState = &dynamic;
  pipeline.layout = pipeline_layout_;
  pipeline.renderPass = pass;
  pipeline.subpass = 0;
  const auto build_pipeline = [&](int mode) -> VkPipeline {
    VkPipelineDepthStencilStateCreateInfo depth_state = depth;
    VkPipelineColorBlendAttachmentState attachment = blend_attachment;
    stages[1].module = mode == 5 ? modules[2] : modules[1];
    if (mode == 1) {
      depth_state.depthTestEnable = VK_FALSE;
      depth_state.depthWriteEnable = VK_FALSE;
      attachment.blendEnable = VK_TRUE;
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      attachment.colorBlendOp = VK_BLEND_OP_ADD;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    } else if (mode == 2) {
      depth_state.depthWriteEnable = VK_FALSE;
      attachment.blendEnable = VK_TRUE;
      // Original Addv blend state: SRC_ALPHA / ONE, with the pixel shader
      // clamping alpha to max(rgb) (vfx0_addv.psh).
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.colorBlendOp = VK_BLEND_OP_ADD;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    } else if (mode == 3) {
      depth_state.depthTestEnable = VK_FALSE;
      depth_state.depthWriteEnable = VK_FALSE;
    } else if (mode == 4) {
      depth_state.depthTestEnable = VK_TRUE;
      depth_state.depthWriteEnable = VK_FALSE;
      attachment.blendEnable = VK_TRUE;
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      attachment.colorBlendOp = VK_BLEND_OP_ADD;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    } else if (mode == 5) {
      // display_multiply.frag emits the multiply factor; blending is
      // dst_colour * src_colour, alpha preserved.
      depth_state.depthTestEnable = VK_FALSE;
      depth_state.depthWriteEnable = VK_FALSE;
      attachment.blendEnable = VK_TRUE;
      attachment.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
      attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
      attachment.colorBlendOp = VK_BLEND_OP_ADD;
      attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
      attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo blend_state = blend;
    blend_state.pAttachments = &attachment;
    VkGraphicsPipelineCreateInfo info = pipeline;
    info.pDepthStencilState = &depth_state;
    info.pColorBlendState = &blend_state;
    VkPipeline created = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &created) !=
        VK_SUCCESS) {
      throw std::runtime_error("vkCreateGraphicsPipelines failed");
    }
    return created;
  };
  out.opaque = build_pipeline(0);
  out.alpha = build_pipeline(1);
  out.alpha_depth = build_pipeline(4);
  out.additive = build_pipeline(2);
  out.background = build_pipeline(3);
  out.multiply = build_pipeline(5);
  vkDestroyShaderModule(device_, modules[0], nullptr);
  vkDestroyShaderModule(device_, modules[1], nullptr);
  vkDestroyShaderModule(device_, modules[2], nullptr);
}

void VulkanBackend::destroy_scene_pipelines() {
  const auto destroy_set = [&](ScenePipelines& set) {
    for (VkPipeline* pipeline : {&set.opaque, &set.alpha, &set.alpha_depth, &set.additive,
                                 &set.background, &set.multiply}) {
      if (*pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(device_, *pipeline, nullptr);
        *pipeline = VK_NULL_HANDLE;
      }
    }
  };
  destroy_set(hdr_pipelines_);
  if (hdr_render_pass_ != VK_NULL_HANDLE) {
    vkDestroyRenderPass(device_, hdr_render_pass_, nullptr);
    hdr_render_pass_ = VK_NULL_HANDLE;
  }
}

void VulkanBackend::create_post_pipelines() {
  // Descriptor layout: two combined image samplers (scene/bloom source).
  std::array<VkDescriptorSetLayoutBinding, 2> bindings{};
  for (int binding = 0; binding < 2; ++binding) {
    bindings[binding].binding = static_cast<std::uint32_t>(binding);
    bindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[binding].descriptorCount = 1;
    bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  }
  VkDescriptorSetLayoutCreateInfo layout_info{
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  layout_info.bindingCount = static_cast<std::uint32_t>(bindings.size());
  layout_info.pBindings = bindings.data();
  if (vkCreateDescriptorSetLayout(device_, &layout_info, nullptr, &post_layout_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorSetLayout (post) failed");
  }
  VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 16};
  VkDescriptorPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pool_info.maxSets = 8;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  if (vkCreateDescriptorPool(device_, &pool_info, nullptr, &post_pool_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateDescriptorPool (post) failed");
  }
  VkPushConstantRange range{};
  range.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  range.size = sizeof(PostPushConstants);
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount = 1;
  layout.pSetLayouts = &post_layout_;
  layout.pushConstantRangeCount = 1;
  layout.pPushConstantRanges = &range;
  if (vkCreatePipelineLayout(device_, &layout, nullptr, &post_pipeline_layout_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreatePipelineLayout (post) failed");
  }
  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sampler.magFilter = VK_FILTER_LINEAR;
  sampler.minFilter = VK_FILTER_LINEAR;
  sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler.minLod = 0.0F;
  sampler.maxLod = 0.0F;
  if (vkCreateSampler(device_, &sampler, nullptr, &post_sampler_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateSampler (post) failed");
  }
  VkShaderModule vert_module = VK_NULL_HANDLE;
  {
    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    module.codeSize = shaders::kPostVertSize;
    module.pCode = dao_post_vert_spv;
    if (vkCreateShaderModule(device_, &module, nullptr, &vert_module) != VK_SUCCESS) {
      throw std::runtime_error("vkCreateShaderModule (post vert) failed");
    }
  }
  const auto build_post = [&](const std::uint32_t* fragment_code, std::size_t fragment_size,
                              VkRenderPass pass) -> VkPipeline {
    VkShaderModule frag_module = VK_NULL_HANDLE;
    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    module.codeSize = fragment_size;
    module.pCode = fragment_code;
    if (vkCreateShaderModule(device_, &module, nullptr, &frag_module) != VK_SUCCESS) {
      throw std::runtime_error("vkCreateShaderModule (post frag) failed");
    }
    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].pName = "main";
    stages[0].module = vert_module;
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].pName = "main";
    stages[1].module = frag_module;
    VkPipelineVertexInputStateCreateInfo vertex_input{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo multisample{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = VK_FALSE;
    depth.depthWriteEnable = VK_FALSE;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                             VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertex_input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = post_pipeline_layout_;
    info.renderPass = pass;
    info.subpass = 0;
    VkPipeline created = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &created) !=
        VK_SUCCESS) {
      throw std::runtime_error("vkCreateGraphicsPipelines (post) failed");
    }
    vkDestroyShaderModule(device_, frag_module, nullptr);
    return created;
  };
  post_mask_pipeline_ = build_post(dao_post_mask_spv, shaders::kPostMaskSize, bloom_render_pass_);
  post_blur_pipeline_ = build_post(dao_post_blur_spv, shaders::kPostBlurSize, bloom_render_pass_);
  post_composite_pipeline_ =
      build_post(dao_post_composite_spv, shaders::kPostCompositeSize, composite_render_pass_);
  vkDestroyShaderModule(device_, vert_module, nullptr);
}

void VulkanBackend::create_post_descriptor_sets() {
  vkResetDescriptorPool(device_, post_pool_, 0);
  const auto allocate = [&]() -> VkDescriptorSet {
    VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    info.descriptorPool = post_pool_;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &post_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(device_, &info, &set) != VK_SUCCESS) {
      throw std::runtime_error("vkAllocateDescriptorSets (post) failed");
    }
    return set;
  };
  const auto write = [&](VkDescriptorSet set, VkImageView first, VkImageView second) {
    VkDescriptorImageInfo images[2]{};
    images[0].sampler = post_sampler_;
    images[0].imageView = first;
    images[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    images[1].sampler = post_sampler_;
    images[1].imageView = second;
    images[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    std::array<VkWriteDescriptorSet, 2> writes{};
    for (int binding = 0; binding < 2; ++binding) {
      writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[binding].dstSet = set;
      writes[binding].dstBinding = static_cast<std::uint32_t>(binding);
      writes[binding].descriptorCount = 1;
      writes[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[binding].pImageInfo = &images[binding];
    }
    vkUpdateDescriptorSets(device_, 2, writes.data(), 0, nullptr);
  };
  post_set_mask_ = allocate();
  write(post_set_mask_, scene_resolve_.view, scene_resolve_.view);
  post_set_blur_h_ = allocate();
  write(post_set_blur_h_, bloom_a_.view, bloom_a_.view);
  post_set_blur_v_ = allocate();
  write(post_set_blur_v_, bloom_b_.view, bloom_b_.view);
  post_set_composite_ = allocate();
  write(post_set_composite_, scene_resolve_.view, bloom_a_.view);
}

VkSampleCountFlagBits VulkanBackend::desired_sample_count() const {
  const int index = std::clamp(settings_.antialiasing, 0, 3);
  const VkSampleCountFlags requested =
      index == 0 ? VK_SAMPLE_COUNT_1_BIT
                 : (index == 1 ? VK_SAMPLE_COUNT_2_BIT
                               : (index == 2 ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_8_BIT));
  VkSampleCountFlags available = supported_samples_ & requested;
  if ((available & VK_SAMPLE_COUNT_8_BIT) != 0) return VK_SAMPLE_COUNT_8_BIT;
  if ((available & VK_SAMPLE_COUNT_4_BIT) != 0) return VK_SAMPLE_COUNT_4_BIT;
  if ((available & VK_SAMPLE_COUNT_2_BIT) != 0) return VK_SAMPLE_COUNT_2_BIT;
  return VK_SAMPLE_COUNT_1_BIT;
}

void VulkanBackend::apply_display_params() {
  // Calibrated defaults against the retail still (docs/native/look-parity-gaps.md).
  float exposure = std::getenv("DAO_POST_EXPOSURE") ? std::strtof(std::getenv("DAO_POST_EXPOSURE"), nullptr) : 0.95F;
  float base_exp = std::getenv("DAO_POST_EXP") ? std::strtof(std::getenv("DAO_POST_EXP"), nullptr) : 0.82F;
  float slope = std::getenv("DAO_POST_SLOPE") ? std::strtof(std::getenv("DAO_POST_SLOPE"), nullptr) : 1.30F;
  float pivot = std::getenv("DAO_POST_PIVOT") ? std::strtof(std::getenv("DAO_POST_PIVOT"), nullptr) : 0.24F;
  float gain_r = std::getenv("DAO_POST_GAINR") ? std::strtof(std::getenv("DAO_POST_GAINR"), nullptr) : 1.08F;
  float gain_g = std::getenv("DAO_POST_GAING") ? std::strtof(std::getenv("DAO_POST_GAING"), nullptr) : 1.0F;
  float gain_b = std::getenv("DAO_POST_GAINB") ? std::strtof(std::getenv("DAO_POST_GAINB"), nullptr) : 1.0F;
  float saturation = std::getenv("DAO_POST_SAT") ? std::strtof(std::getenv("DAO_POST_SAT"), nullptr) : 1.0F;
  const float gamma_setting = std::clamp(settings_.gamma, 0.0F, 1.0F);
  // Video Gamma slider 0..1 with 0.5 neutral; higher = brighter (smaller exponent).
  // 0.8..1.2x exponent leaves the slider a gentle brightness trim, not a crush.
  const float gamma_exp = base_exp * (0.8F + 0.4F * (1.0F - gamma_setting));
  display_params_[0] = exposure;
  display_params_[1] = gamma_exp;
  display_params_[2] = slope;
  display_params_[3] = pivot;
  display_params_[4] = gain_r;
  display_params_[5] = gain_g;
  display_params_[6] = gain_b;
  display_params_[7] = saturation;
}

void VulkanBackend::set_render_settings(const RenderSettings& settings) {
  settings_ = settings;
  // Optional env overrides for bisecting the display transform headlessly.
  if (std::getenv("DAO_POST") != nullptr) {
    settings_.post_process = std::atoi(std::getenv("DAO_POST")) != 0;
  }
  if (std::getenv("DAO_BLOOM") != nullptr) {
    settings_.framebuffer_effects = std::atoi(std::getenv("DAO_BLOOM")) != 0;
  }
  if (std::getenv("DAO_AA") != nullptr) {
    settings_.antialiasing = std::atoi(std::getenv("DAO_AA"));
  }
  if (std::getenv("DAO_GAMMA") != nullptr) {
    settings_.gamma = std::strtof(std::getenv("DAO_GAMMA"), nullptr);
  }
  apply_display_params();
}

bool VulkanBackend::swapchain_extent_stale() {
  if (surface_ == VK_NULL_HANDLE || swapchain_ == VK_NULL_HANDLE) {
    return false;
  }
  VkSurfaceCapabilitiesKHR caps{};
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps) != VK_SUCCESS) {
    return false;
  }
  // Wayland reports an undefined current extent; the compositor scales our
  // swapchain image, so keep it at the requested render size and recreate it
  // when that size changes.  Comparing against width_/height_ (rather than
  // declaring it permanently fresh) is required: the viewer and the menu
  // presenter created on return to the main menu never trigger a window
  // resize, so a stale 1280x720 fallback would otherwise stay upscaled/blurry.
  if (caps.currentExtent.width == 0xFFFFFFFFU || caps.currentExtent.height == 0xFFFFFFFFU) {
    return width_ > 0 && height_ > 0 &&
           (swap_extent_.width != static_cast<std::uint32_t>(width_) ||
            swap_extent_.height != static_cast<std::uint32_t>(height_));
  }
  return caps.currentExtent.width != swap_extent_.width ||
         caps.currentExtent.height != swap_extent_.height;
}

void VulkanBackend::create_swapchain() {
  VkSurfaceCapabilitiesKHR caps{};
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps) != VK_SUCCESS) {
    throw std::runtime_error("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed");
  }
  const VkExtent2D requested{
      caps.currentExtent.width != 0xFFFFFFFFU
          ? caps.currentExtent.width
          : static_cast<std::uint32_t>(width_ > 0 ? width_ : 1280),
      caps.currentExtent.height != 0xFFFFFFFFU
          ? caps.currentExtent.height
          : static_cast<std::uint32_t>(height_ > 0 ? height_ : 720)};
  std::uint32_t format_count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &format_count, nullptr);
  std::vector<VkSurfaceFormatKHR> formats(format_count);
  vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &format_count, formats.data());
  VkSurfaceFormatKHR chosen = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM,
                                                                    VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}
                                              : formats.front();
  // Prefer a format the offscreen image can be blitted into without conversion
  // surprises; fall back to whatever the surface offers.
  for (const auto& candidate : formats) {
    if (candidate.format == VK_FORMAT_R8G8B8A8_UNORM) {
      chosen = candidate;
      break;
    }
    if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM) {
      chosen = candidate;
    }
  }

  VkExtent2D extent{std::clamp(requested.width, caps.minImageExtent.width,
                               caps.maxImageExtent.width),
                    std::clamp(requested.height, caps.minImageExtent.height,
                               caps.maxImageExtent.height)};

  std::uint32_t image_count = caps.minImageCount + 1;
  if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) {
    image_count = caps.maxImageCount;
  }

  VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
  info.surface = surface_;
  info.minImageCount = image_count;
  info.imageFormat = chosen.format;
  info.imageColorSpace = chosen.colorSpace;
  info.imageExtent = extent;
  info.imageArrayLayers = 1;
  info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.preTransform = caps.currentTransform;
  info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  info.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // always supported; vsync
  info.clipped = VK_TRUE;
  if (vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_) != VK_SUCCESS) {
    throw std::runtime_error("vkCreateSwapchainKHR failed");
  }
  swap_format_ = chosen.format;
  swap_extent_ = extent;

  std::uint32_t actual = 0;
  vkGetSwapchainImagesKHR(device_, swapchain_, &actual, nullptr);
  swap_images_.resize(actual);
  vkGetSwapchainImagesKHR(device_, swapchain_, &actual, swap_images_.data());
  swap_views_.resize(actual, VK_NULL_HANDLE);
  for (std::size_t index = 0; index < swap_images_.size(); ++index) {
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = swap_images_[index];
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = swap_format_;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device_, &view, nullptr, &swap_views_[index]) != VK_SUCCESS) {
      throw std::runtime_error("swapchain image view failed");
    }
  }

  VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  vkCreateSemaphore(device_, &semaphore, nullptr, &image_available_);
  vkCreateSemaphore(device_, &semaphore, nullptr, &render_finished_);
  swap_acquired_ = false;
  swap_index_ = 0;
  swap_needs_recreate_ = false;
}

void VulkanBackend::destroy_swapchain() {
  swap_acquired_ = false;
  swap_index_ = 0;
  swap_needs_recreate_ = false;
  if (image_available_ != VK_NULL_HANDLE) {
    vkDestroySemaphore(device_, image_available_, nullptr);
    image_available_ = VK_NULL_HANDLE;
  }
  if (render_finished_ != VK_NULL_HANDLE) {
    vkDestroySemaphore(device_, render_finished_, nullptr);
    render_finished_ = VK_NULL_HANDLE;
  }
  for (auto view : swap_views_) {
    if (view != VK_NULL_HANDLE) {
      vkDestroyImageView(device_, view, nullptr);
    }
  }
  swap_views_.clear();
  swap_images_.clear();
  if (swapchain_ != VK_NULL_HANDLE) {
    vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
  }
}

void VulkanBackend::create_targets(std::int32_t width, std::int32_t height) {
  destroy_targets();
  width_ = width;
  height_ = height;

  const auto extent_width = static_cast<std::uint32_t>(width);
  const auto extent_height = static_cast<std::uint32_t>(height);

  // Legacy LDR target used by the no-post path (parity tests / dao-view) and
  // as the final LDR destination for the composite + overlay passes.
  VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  image.imageType = VK_IMAGE_TYPE_2D;
  image.format = VK_FORMAT_R8G8B8A8_UNORM;
  image.extent = {extent_width, extent_height, 1};
  image.mipLevels = 1;
  image.arrayLayers = 1;
  image.samples = VK_SAMPLE_COUNT_1_BIT;
  image.tiling = VK_IMAGE_TILING_OPTIMAL;
  image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  vkCreateImage(device_, &image, nullptr, &color_image_);
  VkMemoryRequirements color_requirements{};
  vkGetImageMemoryRequirements(device_, color_image_, &color_requirements);
  VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocate.allocationSize = color_requirements.size;
  allocate.memoryTypeIndex = memory_type(color_requirements.memoryTypeBits,
                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkAllocateMemory(device_, &allocate, nullptr, &color_memory_);
  vkBindImageMemory(device_, color_image_, color_memory_, 0);
  VkImageViewCreateInfo color_view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  color_view.image = color_image_;
  color_view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  color_view.format = VK_FORMAT_R8G8B8A8_UNORM;
  color_view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCreateImageView(device_, &color_view, nullptr, &color_view_);

  VkImageCreateInfo depth = image;
  depth.format = VK_FORMAT_D32_SFLOAT;
  depth.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  vkCreateImage(device_, &depth, nullptr, &depth_image_);
  VkMemoryRequirements depth_requirements{};
  vkGetImageMemoryRequirements(device_, depth_image_, &depth_requirements);
  allocate.allocationSize = depth_requirements.size;
  allocate.memoryTypeIndex = memory_type(depth_requirements.memoryTypeBits,
                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkAllocateMemory(device_, &allocate, nullptr, &depth_memory_);
  vkBindImageMemory(device_, depth_image_, depth_memory_, 0);
  VkImageViewCreateInfo depth_view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  depth_view.image = depth_image_;
  depth_view.viewType = VK_IMAGE_VIEW_TYPE_2D;
  depth_view.format = VK_FORMAT_D32_SFLOAT;
  depth_view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
  vkCreateImageView(device_, &depth_view, nullptr, &depth_view_);

  {
    const std::array<VkImageView, 2> views{color_view_, depth_view_};
    VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    framebuffer.renderPass = render_pass_;
    framebuffer.attachmentCount = static_cast<std::uint32_t>(views.size());
    framebuffer.pAttachments = views.data();
    framebuffer.width = extent_width;
    framebuffer.height = extent_height;
    framebuffer.layers = 1;
    vkCreateFramebuffer(device_, &framebuffer, nullptr, &framebuffer_);
  }

  // HDR scene target (+ MSAA resolve when anti-aliasing is on) and half-res
  // bloom ping-pong targets.
  const VkSampleCountFlagBits samples = sample_count_;
  const bool multisampled = samples != VK_SAMPLE_COUNT_1_BIT;
  scene_resolve_ = create_owned_image(extent_width, extent_height,
                                      VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT,
                                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                          VK_IMAGE_USAGE_SAMPLED_BIT,
                                      false);
  if (multisampled) {
    scene_multisample_ = create_owned_image(extent_width, extent_height,
                                            VK_FORMAT_R16G16B16A16_SFLOAT, samples,
                                            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, false);
  }
  scene_depth_ = create_owned_image(extent_width, extent_height, VK_FORMAT_D32_SFLOAT, samples,
                                    VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, true);
  {
    std::array<VkImageView, 3> views{};
    std::uint32_t count = 0;
    views[count++] = multisampled ? scene_multisample_.view : scene_resolve_.view;
    if (multisampled) {
      views[count++] = scene_resolve_.view;
    }
    views[count++] = scene_depth_.view;
    VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    framebuffer.renderPass = hdr_render_pass_;
    framebuffer.attachmentCount = count;
    framebuffer.pAttachments = views.data();
    framebuffer.width = extent_width;
    framebuffer.height = extent_height;
    framebuffer.layers = 1;
    vkCreateFramebuffer(device_, &framebuffer, nullptr, &scene_framebuffer_);
  }

  const std::uint32_t half_width = std::max(1U, extent_width / 2U);
  const std::uint32_t half_height = std::max(1U, extent_height / 2U);
  bloom_a_ = create_owned_image(half_width, half_height, VK_FORMAT_R16G16B16A16_SFLOAT,
                                VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                false);
  bloom_b_ = create_owned_image(half_width, half_height, VK_FORMAT_R16G16B16A16_SFLOAT,
                                VK_SAMPLE_COUNT_1_BIT,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                false);
  const auto make_framebuffer = [&](VkRenderPass pass, VkImageView view, std::uint32_t fw,
                                    std::uint32_t fh) -> VkFramebuffer {
    VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    framebuffer.renderPass = pass;
    framebuffer.attachmentCount = 1;
    framebuffer.pAttachments = &view;
    framebuffer.width = fw;
    framebuffer.height = fh;
    framebuffer.layers = 1;
    VkFramebuffer created = VK_NULL_HANDLE;
    if (vkCreateFramebuffer(device_, &framebuffer, nullptr, &created) != VK_SUCCESS) {
      throw std::runtime_error("vkCreateFramebuffer (post) failed");
    }
    return created;
  };
  bloom_a_framebuffer_ =
      make_framebuffer(bloom_render_pass_, bloom_a_.view, half_width, half_height);
  bloom_b_framebuffer_ =
      make_framebuffer(bloom_render_pass_, bloom_b_.view, half_width, half_height);
  composite_framebuffer_ =
      make_framebuffer(composite_render_pass_, color_view_, extent_width, extent_height);
  overlay_framebuffer_ =
      make_framebuffer(overlay_render_pass_, color_view_, extent_width, extent_height);

  create_post_descriptor_sets();

  const auto bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
  if (readback_.buffer != VK_NULL_HANDLE && readback_.size < bytes) {
    destroy_buffer(readback_);
  }
  if (readback_.buffer == VK_NULL_HANDLE) {
    readback_ = create_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  }
  targets_ready_ = true;
}

void VulkanBackend::destroy_targets() {
  if (!targets_ready_) {
    return;
  }
  vkDeviceWaitIdle(device_);
  const auto destroy_framebuffer = [&](VkFramebuffer& framebuffer) {
    if (framebuffer != VK_NULL_HANDLE) {
      vkDestroyFramebuffer(device_, framebuffer, nullptr);
      framebuffer = VK_NULL_HANDLE;
    }
  };
  destroy_framebuffer(framebuffer_);
  destroy_framebuffer(scene_framebuffer_);
  destroy_framebuffer(bloom_a_framebuffer_);
  destroy_framebuffer(bloom_b_framebuffer_);
  destroy_framebuffer(composite_framebuffer_);
  destroy_framebuffer(overlay_framebuffer_);
  vkDestroyImageView(device_, color_view_, nullptr);
  vkDestroyImage(device_, color_image_, nullptr);
  vkFreeMemory(device_, color_memory_, nullptr);
  vkDestroyImageView(device_, depth_view_, nullptr);
  vkDestroyImage(device_, depth_image_, nullptr);
  vkFreeMemory(device_, depth_memory_, nullptr);
  destroy_owned_image(scene_resolve_);
  destroy_owned_image(scene_multisample_);
  destroy_owned_image(scene_depth_);
  destroy_owned_image(bloom_a_);
  destroy_owned_image(bloom_b_);
  color_view_ = VK_NULL_HANDLE;
  color_image_ = VK_NULL_HANDLE;
  color_memory_ = VK_NULL_HANDLE;
  depth_view_ = VK_NULL_HANDLE;
  depth_image_ = VK_NULL_HANDLE;
  depth_memory_ = VK_NULL_HANDLE;
  targets_ready_ = false;
}

void VulkanBackend::mark_dynamic(const MeshData& mesh) { dynamic_meshes_.insert(&mesh); }

void VulkanBackend::preload_texture(const Texture& texture) {
  if (ensure_image(&texture) == VK_NULL_HANDLE) {
    return;
  }
}

const VulkanBackend::MeshSlot& VulkanBackend::mesh_slot(const MeshData& mesh) {
  // Mesh buffers survive across frames: re-uploading a whole level every frame
  // cost ~6 ms. The cache is keyed by the MeshData address plus its sizes, which
  // is valid because callers keep their meshes alive and do not resize them;
  // animation is expressed through palettes, not by rewriting vertices.
  const auto found = meshes_.find(&mesh);
  const bool dynamic = dynamic_meshes_.count(&mesh) != 0;
  const std::size_t vertex_bytes = mesh.vertices.size() * sizeof(Vertex);
  const std::size_t index_bytes = mesh.indices.size() * sizeof(std::uint32_t);
  if (found != meshes_.end() && found->second.instance_id != mesh.instance_id) {
    // A different MeshData object now lives at this address (rebuilds reuse
    // heap blocks): the cached buffers belong to the old object. Dynamic
    // buffers can be rewritten in place when they still fit.
    if (dynamic && found->second.vertices.mapped != nullptr &&
        found->second.indices.mapped != nullptr &&
        found->second.vertices.size >= vertex_bytes &&
        found->second.indices.size >= index_bytes) {
      write_buffer(found->second.vertices, mesh.vertices.data(), vertex_bytes);
      write_buffer(found->second.indices, mesh.indices.data(), index_bytes);
      found->second.vertex_count = mesh.vertices.size();
      found->second.index_count = mesh.indices.size();
      found->second.instance_id = mesh.instance_id;
      return found->second;
    }
    destroy_buffer(found->second.vertices);
    destroy_buffer(found->second.indices);
    meshes_.erase(found);
  } else if (found != meshes_.end()) {
    if (dynamic && found->second.vertices.mapped != nullptr &&
        found->second.indices.mapped != nullptr &&
        found->second.vertices.size >= vertex_bytes &&
        found->second.indices.size >= index_bytes) {
      // Per-frame overlay text (HUD, dialogue): rewrite the mapped buffers and
      // keep the GPU allocation. Destroying and re-creating both buffers each
      // frame (vkCreateBuffer + vkAllocateMemory x2 per overlay draw) cost
      // ~2 ms per frame on the HUD alone.
      write_buffer(found->second.vertices, mesh.vertices.data(), vertex_bytes);
      write_buffer(found->second.indices, mesh.indices.data(), index_bytes);
      found->second.vertex_count = mesh.vertices.size();
      found->second.index_count = mesh.indices.size();
      found->second.instance_id = mesh.instance_id;
      return found->second;
    }
    if (!dynamic && found->second.vertex_count == mesh.vertices.size() &&
        found->second.index_count == mesh.indices.size()) {
      return found->second;
    }
    destroy_buffer(found->second.vertices);
    destroy_buffer(found->second.indices);
    meshes_.erase(found);
  }
  MeshSlot slot;
  slot.vertex_count = mesh.vertices.size();
  slot.index_count = mesh.indices.size();
  slot.instance_id = mesh.instance_id;
  if (dynamic) {
    // Per-frame HUD meshes are tiny; skip the staging round trip. Round the
    // capacity up so slightly longer text next frame reuses the same buffers.
    const std::size_t vertex_capacity = std::max<std::size_t>(vertex_bytes, 4096);
    const std::size_t index_capacity = std::max<std::size_t>(index_bytes, 4096);
    slot.vertices = create_buffer(vertex_capacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    slot.indices = create_buffer(index_capacity, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                     VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    write_buffer(slot.vertices, mesh.vertices.data(), vertex_bytes);
    write_buffer(slot.indices, mesh.indices.data(), index_bytes);
  } else {
    slot.vertices = create_device_buffer(vertex_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                         mesh.vertices.data());
    slot.indices = create_device_buffer(index_bytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                        mesh.indices.data());
  }
  return meshes_.emplace(&mesh, std::move(slot)).first->second;
}

VkImageView VulkanBackend::ensure_image(const Texture* texture) {
  if (texture == nullptr || texture->width <= 0 || texture->height <= 0 ||
      texture->rgba.empty()) {
    return white_.view;
  }
  const auto found = image_slots_.find(texture);
  if (found != image_slots_.end()) {
    TextureSlot& slot = found->second;
    if (slot.view != VK_NULL_HANDLE && slot.revision == texture->revision &&
        slot.instance_id == texture->instance_id && slot.width == texture->width &&
        slot.height == texture->height && slot.mipmaps == texture->mipmaps) {
      return slot.view;
    }
    // Mutable texture (menu overlay) edited in place: upload_texture reuses
    // the image/view when the shape is unchanged so descriptor sets stay valid.
    if (!upload_texture(*texture, slot) || slot.view == VK_NULL_HANDLE) {
      return white_.view;
    }
    return slot.view;
  }
  TextureSlot slot;
  if (!upload_texture(*texture, slot) || slot.view == VK_NULL_HANDLE) {
    return white_.view;
  }
  const auto inserted = image_slots_.emplace(texture, slot).first;
  return inserted->second.view;
}

VkDescriptorSet VulkanBackend::texture_set(const Texture* diffuse, const Texture* mask,
                                           const Texture* lightmap, const Texture* normal_map,
                                           const Texture* specular_mask) {
  TextureKey key;
  key.textures[0] = diffuse;
  key.textures[1] = mask;
  key.textures[2] = lightmap;
  key.textures[3] = normal_map;
  key.textures[4] = specular_mask;
  const std::array<VkImageView, 5> views{
      ensure_image(diffuse),
      mask != nullptr ? ensure_image(mask) : white_.view,
      lightmap != nullptr ? ensure_image(lightmap) : white_.view,
      normal_map != nullptr ? ensure_image(normal_map) : white_.view,
      specular_mask != nullptr ? ensure_image(specular_mask) : white_.view};
  if (std::getenv("DAO_VK_DIAG") != nullptr) {
    static int calls = 0;
    std::fprintf(stderr, "texture_set call %d ptr %p size %dx%d rev %llu\n", ++calls,
                 static_cast<const void*>(diffuse), diffuse ? diffuse->width : 0,
                 diffuse ? diffuse->height : 0,
                 diffuse ? static_cast<unsigned long long>(diffuse->revision) : 0ULL);
  }

  const auto write_set = [&](VkDescriptorSet set, std::array<VkImageView, 5>& target) {
    std::array<VkDescriptorImageInfo, 5> images{};
    for (int binding = 0; binding < 5; ++binding) {
      images[binding].sampler = sampler_;
      images[binding].imageView = views[binding];
      images[binding].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    std::array<VkWriteDescriptorSet, 5> writes{};
    for (int binding = 0; binding < 5; ++binding) {
      writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[binding].dstSet = set;
      writes[binding].dstBinding = static_cast<std::uint32_t>(binding);
      writes[binding].descriptorCount = 1;
      writes[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[binding].pImageInfo = &images[binding];
    }
    vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()), writes.data(),
                           0, nullptr);
    target = views;
  };

  const auto found = texture_sets_.find(key);
  if (found != texture_sets_.end()) {
    auto& slot = found->second;
    if (slot.generation == texture_generation_ && slot.views == views) {
      return slot.set;
    }
    // An image view was recreated (shape change): refresh the descriptors.
    write_set(slot.set, slot.views);
    slot.generation = texture_generation_;
    return slot.set;
  }

  VkDescriptorSet set = VK_NULL_HANDLE;
  VkDescriptorSetAllocateInfo allocate{};
  allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  allocate.descriptorPool = descriptor_pool_;
  allocate.descriptorSetCount = 1;
  allocate.pSetLayouts = &texture_layout_;
  const auto allocate_result = vkAllocateDescriptorSets(device_, &allocate, &set);
  if (allocate_result != VK_SUCCESS) {
    if (std::getenv("DAO_VK_DIAG") != nullptr) {
      std::fprintf(stderr, "descriptor set allocation failed: %s (ptr %p)\n",
                   error_text("vkAllocateDescriptorSets", allocate_result).c_str(),
                   static_cast<const void*>(diffuse));
    }
    return VK_NULL_HANDLE;
  }
  TextureSetSlot slot;
  slot.set = set;
  slot.generation = texture_generation_;
  write_set(set, slot.views);
  texture_sets_.emplace(key, slot);
  return set;
}

namespace {
double g_begin_ms = 0.0;
double g_draw_ms = 0.0;
double g_resolve_ms = 0.0;
double g_wait_ms = 0.0;
bool timing() { return std::getenv("DAO_VULKAN_TIMING") != nullptr; }
}  // namespace

void VulkanBackend::begin_frame(std::int32_t width, std::int32_t height, Color clear) {
  const auto started = std::chrono::steady_clock::now();
  apply_display_params();
  // Anti-aliasing changes the scene attachment sample count: recreate the HDR
  // render pass/targets before acquiring a swapchain image.
  const VkSampleCountFlagBits wanted_samples = desired_sample_count();
  if (wanted_samples != sample_count_) {
    vkDeviceWaitIdle(device_);
    destroy_targets();
    destroy_scene_pipelines();
    sample_count_ = wanted_samples;
    create_hdr_scene_render_pass();
    create_scene_pipeline_set(hdr_render_pass_, sample_count_, hdr_pipelines_);
    targets_ready_ = false;
  }
  post_active_frame_ = settings_.post_process;
  deferred_overlays_.clear();
  if (post_active_frame_ && std::getenv("DAO_POST_DEBUG") != nullptr) {
    static int reported = -1;
    if (reported != static_cast<int>(sample_count_)) {
      reported = static_cast<int>(sample_count_);
      std::fprintf(stderr, "post chain: post=%d bloom=%d msaa=%ux gamma=%.2f\n",
                   post_active_frame_ ? 1 : 0, settings_.framebuffer_effects ? 1 : 0,
                   static_cast<int>(sample_count_), settings_.gamma);
    }
  }
  // Resize targets before acquiring a swapchain image: create_targets() calls
  // vkDeviceWaitIdle(), which must not run with an acquired image/signalled
  // acquire semaphore pending on the queue (NVIDIA stalls indefinitely), and
  // on Wayland the swapchain fallback extent should see the new size.
  if (!targets_ready_ || width != width_ || height != height_) {
    create_targets(width, height);
  }
  for (auto& buffer : frame_buffers_) {
    destroy_buffer(buffer);
  }
  frame_buffers_.clear();
  if (target_ != nullptr && !presenting()) {
    create_swapchain();
  }
  if (presenting()) {
    if (swap_needs_recreate_ || swapchain_extent_stale()) {
      vkDeviceWaitIdle(device_);
      destroy_swapchain();
      create_swapchain();
    }
    auto acquire = [&]() {
      return vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, image_available_,
                                   VK_NULL_HANDLE, &swap_index_);
    };
    VkResult acquired = acquire();
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
      // Window/full-screen state changed: recreate once, then acquire.  If the
      // compositor has not settled the new window size yet, skip this frame and
      // retry on the next one instead of faulting/losing the device.
      vkDeviceWaitIdle(device_);
      destroy_swapchain();
      create_swapchain();
      acquired = acquire();
    }
    // SUBOPTIMAL is a successful acquire; use the image.  Drivers/compositors
    // can report it persistently, so it must not trigger per-frame swapchain
    // recreation; the next begin_frame's extent check handles real resizes.
    if (acquired == VK_SUCCESS || acquired == VK_SUBOPTIMAL_KHR) {
      swap_acquired_ = true;
    } else if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
      swap_acquired_ = false;
      swap_needs_recreate_ = true;
      recording_ = false;
      return;
    } else if (acquired == VK_NOT_READY || acquired == VK_TIMEOUT) {
      swap_acquired_ = false;
      recording_ = false;
      return;
    } else {
      swap_acquired_ = false;
      throw std::runtime_error(error_text("vkAcquireNextImageKHR", acquired));
    }
  }

  // Grow the instance arena to cover the previous frame with headroom. Growth
  // must happen before recording: recorded commands reference the buffer handle.
  const std::size_t needed = instance_demand_ + instance_demand_ / 2 + (1U << 20U);
  if (instance_arena_.buffer == VK_NULL_HANDLE || instance_arena_.size < needed) {
    destroy_buffer(instance_arena_);
    instance_arena_ = create_buffer(
        needed, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  }
  instance_cursor_ = 0;
  instance_demand_ = 0;
  draw_index_ = 0;
  // Per-frame cursors: without these the uniform and palette arenas wrap into
  // stale slots once a frame has enough draws (or after a dozen frames).
  uniform_slot_ = 0;
  palette_cursor_ = 0;
  palette_reuse_ptr_ = nullptr;
  palette_reuse_base_ = 0;
  palette_reuse_count_ = 0;

  VkCommandBufferBeginInfo begin{};
  begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkResetCommandBuffer(command_, 0);
  const auto result = vkBeginCommandBuffer(command_, &begin);
  if (result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkBeginCommandBuffer", result));
  }
  recording_ = true;

  std::array<VkClearValue, 3> clears{};
  clears[0].color = {{clear.r / 255.0F, clear.g / 255.0F, clear.b / 255.0F,
                      clear.a / 255.0F}};
  const bool hdr_multisampled =
      post_active_frame_ && sample_count_ != VK_SAMPLE_COUNT_1_BIT;
  clears[hdr_multisampled ? 2 : 1].depthStencil = {1.0F, 0};
  VkRenderPassBeginInfo pass{};
  pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  pass.renderPass = post_active_frame_ ? hdr_render_pass_ : render_pass_;
  pass.framebuffer = post_active_frame_ ? scene_framebuffer_ : framebuffer_;
  pass.renderArea = {{0, 0},
                     {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}};
  pass.clearValueCount = hdr_multisampled ? 3U : 2U;
  pass.pClearValues = clears.data();
  vkCmdBeginRenderPass(command_, &pass, VK_SUBPASS_CONTENTS_INLINE);

  // Vulkan's NDC has +Y down; a negative-height viewport keeps the same
  // orientation as the software backend (and the original game).
  VkViewport viewport{0.0F, static_cast<float>(height), static_cast<float>(width),
                      -static_cast<float>(height), 0.0F, 1.0F};
  VkRect2D scissor{{0, 0},
                   {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}};
  vkCmdSetViewport(command_, 0, 1, &viewport);
  vkCmdSetScissor(command_, 0, 1, &scissor);
  vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    post_active_frame_ ? hdr_pipelines_.opaque : legacy_pipelines_.opaque);
  g_begin_ms += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - started)
                    .count();
}

void VulkanBackend::set_pending_from(const DrawItem& item) {
  pending_alpha_ = item.blend == Blend::Alpha;
  pending_additive_ = item.blend == Blend::Additive;
  pending_multiply_ = item.blend == Blend::Multiply;
  pending_depth_test_ = item.depth_test;
  pending_alpha_test_ = item.alpha_test;
  pending_luminance_ = item.tint_luminance;
  pending_tint_mask_ = item.tint_mask;
  pending_world_lit_ = item.world_lit;
  pending_world_ = item.world;
  pending_lighting_ = item.lighting;
  pending_lightmap_ = item.lightmap;
  pending_normal_map_ = item.normal_map;
  pending_specular_mask_ = item.specular_mask;
  pending_fog_enabled_ = item.fog_enabled;
  pending_specular_mult_ = item.specular_mult;
  for (int slot = 0; slot < 4; ++slot) {
    pending_tint_[slot] = item.tint[slot];
    pending_glow_[slot] = item.glow[slot];
    pending_fog_colour_[slot] = item.fog_colour[slot];
    pending_fog_params_[slot] = item.fog_params[slot];
    pending_falloff_[slot] = item.falloff[slot];
    pending_view_position_[slot] = item.view_position[slot];
  }
}

void VulkanBackend::clear_pending() {
  pending_alpha_ = false;
  pending_additive_ = false;
  pending_multiply_ = false;
  pending_depth_test_ = true;
  pending_alpha_test_ = false;
  pending_luminance_ = false;
  pending_tint_mask_ = nullptr;
  pending_world_lit_ = false;
  pending_world_ = Mat4{};
  pending_lighting_ = WorldLighting{};
  pending_lightmap_ = nullptr;
  pending_normal_map_ = nullptr;
  pending_specular_mask_ = nullptr;
  pending_fog_enabled_ = false;
  pending_specular_mult_ = 1.0F;
  for (float& component : pending_tint_) {
    component = 1.0F;
  }
  for (float& component : pending_glow_) {
    component = 0.0F;
  }
  for (float& component : pending_fog_colour_) {
    component = 0.0F;
  }
  for (float& component : pending_fog_params_) {
    component = 0.0F;
  }
  for (float& component : pending_view_position_) {
    component = 0.0F;
  }
  pending_falloff_[0] = 0.0F;
  pending_falloff_[1] = 0.0F;
  pending_falloff_[2] = 1.5F;
  pending_falloff_[3] = 1.5F;
}

void VulkanBackend::record_item(const DrawItem& item) {
  if (!recording_ || item.mesh == nullptr || item.mesh->indices.empty()) {
    return;
  }
  set_pending_from(item);
  const Instance single{item.transform, item.palette, item.palette_size};
  draw_instanced(*item.mesh, item.texture, Mat4{}, item.normals, item.lit, item.colour,
                 std::span<const Instance>(&single, 1));
  clear_pending();
}

void VulkanBackend::draw(const DrawItem& item) {
  if (!recording_ || item.mesh == nullptr || item.mesh->indices.empty()) {
    return;
  }
  if (item.world_lit) {
    frame_has_world_lit_ = true;
  }
  // The post chain ends by compositing the HDR scene into the LDR target;
  // screen-space alpha overlays (HUD/dialogue/menu quads) belong after it, not
  // in the tonemapped scene, so hold them until resolve().
  if (post_active_frame_ && !item.depth_test && item.blend == Blend::Alpha) {
    deferred_overlays_.push_back(item);
    return;
  }
  record_item(item);
}

void VulkanBackend::draw_instanced(const MeshData& mesh, const Texture* texture,
                                   const Mat4& view_projection, const Mat4& normals,
                                   bool lit, Color colour,
                                   std::span<const Instance> instances) {
  if (!recording_ || mesh.indices.empty() || instances.empty()) {
    return;
  }
  struct InstanceRaw {
    float model[16];
    std::uint32_t palette_base = 0;
    std::uint32_t padding[3] = {0, 0, 0};
  };
  static thread_local std::vector<InstanceRaw> raw;
  raw.resize(instances.size());
  std::size_t palette_bones = palette_cursor_;
  for (std::size_t index = 0; index < instances.size(); ++index) {
    std::memcpy(raw[index].model, instances[index].transform.m, sizeof(raw[index].model));
    raw[index].palette_base = static_cast<std::uint32_t>(palette_bones);
    const auto count = std::min<std::size_t>(instances[index].palette_size, kPaletteBones);
    if (instances[index].palette != nullptr && count > 0) {
      if (instances[index].palette == palette_reuse_ptr_ && count <= palette_reuse_count_) {
        raw[index].palette_base = static_cast<std::uint32_t>(palette_reuse_base_);
      } else {
        const auto byte_offset = palette_bones * sizeof(Mat4);
        if (byte_offset + count * sizeof(Mat4) <= palettes_.size) {
          std::memcpy(static_cast<std::uint8_t*>(palettes_.mapped) + byte_offset,
                      instances[index].palette, count * sizeof(Mat4));
          raw[index].palette_base = static_cast<std::uint32_t>(palette_bones);
          palette_reuse_ptr_ = instances[index].palette;
          palette_reuse_base_ = palette_bones;
          palette_reuse_count_ = count;
          palette_bones += count;
        } else {
          // Never point the shader past the storage buffer; an absurd cast can
          // only fall back to the first slab (bind-like) instead of vanishing.
          raw[index].palette_base = 0;
        }
      }
    }
  }
  palette_cursor_ = palette_bones;

  const std::size_t instance_bytes = raw.size() * sizeof(InstanceRaw);
  instance_demand_ += instance_bytes;
  VkBuffer instance_handle = VK_NULL_HANDLE;
  VkDeviceSize instance_bind_offset = 0;
  if (instance_arena_.buffer != VK_NULL_HANDLE &&
      instance_cursor_ + instance_bytes <= instance_arena_.size) {
    std::memcpy(static_cast<std::uint8_t*>(instance_arena_.mapped) + instance_cursor_, raw.data(),
                instance_bytes);
    instance_handle = instance_arena_.buffer;
    instance_bind_offset = instance_cursor_;
    instance_cursor_ += instance_bytes;
  } else {
    // The prediction from the previous frame ran out. Pay for a one-off buffer
    // now; the next ``begin_frame`` grows the arena so this stops happening.
    Buffer temporary = create_buffer(
        instance_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    write_buffer(temporary, raw.data(), instance_bytes);
    instance_handle = temporary.buffer;
    frame_buffers_.push_back(temporary);
  }

  PushConstants constants{};
  std::memcpy(constants.transform, view_projection.m, sizeof(constants.transform));
  constants.colour[0] = colour.r / 255.0F;
  constants.colour[1] = colour.g / 255.0F;
  constants.colour[2] = colour.b / 255.0F;
  constants.colour[3] = colour.a / 255.0F;
  constants.flags[0] = lit ? 1.0F : 0.0F;
  constants.flags[1] = texture != nullptr ? 1.0F : 0.0F;
  bool skinned = false;
  for (const auto& instance : instances) {
    if (instance.palette != nullptr && instance.palette_size > 0) {
      skinned = true;
      break;
    }
  }
  constants.flags[2] = skinned ? 1.0F : 0.0F;
  constants.flags[3] = pending_alpha_test_ ? 1.0F : 0.0F;
  constants.info[0] = pending_tint_[0];
  constants.info[1] = pending_tint_[1];
  constants.info[2] = pending_tint_[2];
  constants.info[3] = pending_luminance_ ? 1.0F : (pending_tint_mask_ != nullptr ? 2.0F : 0.0F);
  for (int slot = 0; slot < 4; ++slot) {
    constants.glow[slot] = pending_glow_[slot];
  }
  const auto uniform_slot = std::min(uniform_slot_, kUniformSlots - 1U);
  if (uniform_slot_ < kUniformSlots) {
    ++uniform_slot_;
  }
  const auto uniform_offset = static_cast<std::uint32_t>(uniform_slot * kUniformSlotSize);
  std::memcpy(uniforms_.normals, normals.m, sizeof(uniforms_.normals));
  if (pending_world_lit_) {
    std::memcpy(uniforms_.world, pending_world_.m, sizeof(uniforms_.world));
    for (int index = 0; index < 3; ++index) {
      uniforms_.light_pos[index][0] = 0.0F;
      uniforms_.light_pos[index][1] = 0.0F;
      uniforms_.light_pos[index][2] = 0.0F;
      uniforms_.light_pos[index][3] = 1.0F;
      uniforms_.light_colour[index][0] = 0.0F;
      uniforms_.light_colour[index][1] = 0.0F;
      uniforms_.light_colour[index][2] = 0.0F;
      uniforms_.light_colour[index][3] = 1.0F;
    }
    for (int index = 0; index < pending_lighting_.count && index < 4; ++index) {
      const auto& light = pending_lighting_.lights[index];
      uniforms_.light_pos[index][0] = light.position[0];
      uniforms_.light_pos[index][1] = light.position[1];
      uniforms_.light_pos[index][2] = light.position[2];
      uniforms_.light_pos[index][3] = light.reach;
      for (int component = 0; component < 4; ++component) {
        uniforms_.light_colour[index][component] = light.colour[component];
      }
    }
    for (int component = 0; component < 4; ++component) {
      uniforms_.ambient[component] = pending_lighting_.ambient[component];
      uniforms_.sun_colour[component] = pending_lighting_.sun_colour[component];
      if (component < 3) {
        uniforms_.sun_direction[component] = pending_lighting_.sun_direction[component];
      }
    }
    uniforms_.sun_direction[3] = 1.0F;
    uniforms_.lighting_flags[0] = 1.0F;
    uniforms_.lighting_flags[1] = static_cast<float>(
        std::clamp(pending_lighting_.count, 0, 4));
    uniforms_.lighting_flags[2] = 0.0F;
    uniforms_.lighting_flags[3] = 0.0F;
  } else {
    std::memcpy(uniforms_.world, Mat4{}.m, sizeof(uniforms_.world));
    std::memset(uniforms_.light_pos, 0, sizeof(uniforms_.light_pos));
    std::memset(uniforms_.light_colour, 0, sizeof(uniforms_.light_colour));
    for (int component = 0; component < 4; ++component) {
      uniforms_.ambient[component] = 0.0F;
      uniforms_.sun_direction[component] = 0.0F;
      uniforms_.sun_colour[component] = 0.0F;
      uniforms_.lighting_flags[component] = 0.0F;
    }
  }
  uniforms_.lighting_flags[2] = pending_fog_enabled_ ? 1.0F : 0.0F;
  // w: HDR post chain active for this draw (world-lit raw output, unlit input
  // inverse-encoded).  Overlays replayed after the composite stay display-space.
  uniforms_.lighting_flags[3] = (post_active_frame_ && !recording_overlay_) ? 1.0F : 0.0F;
  for (int component = 0; component < 4; ++component) {
    uniforms_.view_position[component] = pending_view_position_[component];
    uniforms_.fog_colour[component] = pending_fog_colour_[component];
    uniforms_.fog_params[component] = pending_fog_params_[component];
    uniforms_.falloff[component] = pending_falloff_[component];
    uniforms_.post_display[component] = display_params_[component];
    uniforms_.post_white[component] = display_params_[4 + component];
  }
  // z/w of fog_params are unused by the fog model; w tags additive particle
  // cards so dao_simple.frag applies the original min(alpha, max(rgb)) rule.
  uniforms_.fog_params[2] = 0.0F;
  uniforms_.fog_params[3] = pending_additive_ ? 1.0F : 0.0F;
  uniforms_.material_flags[0] = pending_lightmap_ != nullptr ? 1.0F : 0.0F;
  uniforms_.material_flags[1] = pending_normal_map_ != nullptr ? 1.0F : 0.0F;
  uniforms_.material_flags[2] = pending_specular_mask_ != nullptr ? 1.0F : 0.0F;
  uniforms_.material_flags[3] = pending_specular_mult_;
  std::memcpy(static_cast<std::uint8_t*>(ubo_.mapped) + uniform_offset, &uniforms_,
              sizeof(uniforms_));

  // Optional per-draw depth bias: coincident or near-coincident surfaces (two
  // floor pieces at the same height) otherwise resolve by float noise, which
  // flickers while the camera moves. Nudging each successive draw towards the
  // viewer by a tiny, monotonic amount makes the last draw win deterministically.
  if (std::getenv("DAO_VK_DEPTHBIAS") != nullptr) {
    const float bias = -1.0e-6F * static_cast<float>(draw_index_ % 64);
    vkCmdSetDepthBias(command_, bias, 0.0F, 0.0F);
  }
  ++draw_index_;

  const auto& slot = mesh_slot(mesh);
  const VkDeviceSize offset = 0;
  vkCmdBindVertexBuffers(command_, 0, 1, &slot.vertices.buffer, &offset);
  vkCmdBindVertexBuffers(command_, 1, 1, &instance_handle, &instance_bind_offset);
  vkCmdBindIndexBuffer(command_, slot.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
  vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 1,
                          &ubo_set_, 1, &uniform_offset);
  const auto set = texture_set(texture, pending_tint_mask_, pending_lightmap_,
                               pending_normal_map_, pending_specular_mask_);
  if (set != VK_NULL_HANDLE) {
    vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 1, 1,
                            &set, 0, nullptr);
  }
  vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 2, 1,
                          &palette_set_, 0, nullptr);
  vkCmdPushConstants(command_, pipeline_layout_,
                     VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                     sizeof(constants), &constants);
  const ScenePipelines& scene_set = recording_overlay_
                                        ? overlay_pipelines_
                                        : (post_active_frame_ ? hdr_pipelines_
                                                              : legacy_pipelines_);
  vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    pending_multiply_
                        ? scene_set.multiply
                        : (!pending_depth_test_ && !pending_alpha_ && !pending_additive_
                               ? scene_set.background
                               : (pending_additive_
                                      ? scene_set.additive
                                      : (pending_alpha_
                                             ? (pending_depth_test_ ? scene_set.alpha_depth
                                                                    : scene_set.alpha)
                                             : scene_set.opaque))));
  vkCmdDrawIndexed(command_, static_cast<std::uint32_t>(mesh.indices.size()),
                   static_cast<std::uint32_t>(instances.size()), 0, 0, 0);
}

Surface VulkanBackend::resolve() {
  const auto started = std::chrono::steady_clock::now();
  Surface surface;
  surface.width = width_;
  surface.height = height_;
  if (!recording_) {
    return surface;
  }
  recording_ = false;
  vkCmdEndRenderPass(command_);

  if (post_active_frame_) {
    // HDR post chain: bloom mask -> H blur -> V blur -> composite into the LDR
    // colour image, then replay deferred screen-space overlays on top.
    const auto env_float = [](const char* name, float fallback) {
      const char* value = std::getenv(name);
      return value != nullptr ? std::strtof(value, nullptr) : fallback;
    };
    const auto barrier_to_shader_read = [&](VkImage image) {
      VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
      barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barrier.image = image;
      barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
      barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                           1, &barrier);
    };
    const auto post_viewport = [&](VkCommandBuffer cb, std::uint32_t w, std::uint32_t h) {
      VkViewport vp{0.0F, 0.0F, static_cast<float>(w), static_cast<float>(h), 0.0F, 1.0F};
      VkRect2D sc{{0, 0}, {w, h}};
      vkCmdSetViewport(cb, 0, 1, &vp);
      vkCmdSetScissor(cb, 0, 1, &sc);
    };
    const std::uint32_t half_width = std::max(1, width_ / 2);
    const std::uint32_t half_height = std::max(1, height_ / 2);
    const bool bloom_on = settings_.framebuffer_effects;
    const float bloom_threshold = env_float("DAO_POST_THRESH", 0.70F);
    const float bloom_slope = env_float("DAO_POST_BLOOMSLOPE", 2.0F);
    const float bloom_width = env_float("DAO_POST_BLURWIDTH", 2.0F);
    const float bloom_strength = env_float("DAO_POST_BLOOM", 0.06F);

    barrier_to_shader_read(scene_resolve_.image);

    PostPushConstants push{};
    if (bloom_on) {
      // 1) Downsample + illumination mask into half-res bloom_a.
      VkRenderPassBeginInfo mask_pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      mask_pass.renderPass = bloom_render_pass_;
      mask_pass.framebuffer = bloom_a_framebuffer_;
      mask_pass.renderArea = {{0, 0}, {half_width, half_height}};
      VkClearValue mask_clear{};
      mask_clear.color = {{0.0F, 0.0F, 0.0F, 1.0F}};
      mask_pass.clearValueCount = 1;
      mask_pass.pClearValues = &mask_clear;
      vkCmdBeginRenderPass(command_, &mask_pass, VK_SUBPASS_CONTENTS_INLINE);
      post_viewport(command_, half_width, half_height);
      vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_mask_pipeline_);
      vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_pipeline_layout_, 0,
                              1, &post_set_mask_, 0, nullptr);
      push.a[0] = bloom_threshold;
      push.a[1] = bloom_slope;
      vkCmdPushConstants(command_, post_pipeline_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                         sizeof(push), &push);
      vkCmdDraw(command_, 3, 1, 0, 0);
      vkCmdEndRenderPass(command_);
      barrier_to_shader_read(bloom_a_.image);

      // 2) Horizontal Gaussian blur bloom_a -> bloom_b.
      VkRenderPassBeginInfo h_pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      h_pass.renderPass = bloom_render_pass_;
      h_pass.framebuffer = bloom_b_framebuffer_;
      h_pass.renderArea = {{0, 0}, {half_width, half_height}};
      h_pass.clearValueCount = 1;
      h_pass.pClearValues = &mask_clear;
      vkCmdBeginRenderPass(command_, &h_pass, VK_SUBPASS_CONTENTS_INLINE);
      post_viewport(command_, half_width, half_height);
      vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_blur_pipeline_);
      vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_pipeline_layout_, 0,
                              1, &post_set_blur_h_, 0, nullptr);
      push = PostPushConstants{};
      push.a[0] = 1.0F;
      push.a[1] = 0.0F;
      push.a[2] = bloom_width;
      vkCmdPushConstants(command_, post_pipeline_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                         sizeof(push), &push);
      vkCmdDraw(command_, 3, 1, 0, 0);
      vkCmdEndRenderPass(command_);
      barrier_to_shader_read(bloom_b_.image);
      {
        // bloom_a was sampled by the H pass and is now the V pass attachment:
        // write-after-read hazard barrier before the render pass clears it.
        VkMemoryBarrier war{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        war.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        war.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 1, &war, 0,
                             nullptr, 0, nullptr);
      }

      // 3) Vertical Gaussian blur bloom_b -> bloom_a.
      VkRenderPassBeginInfo v_pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      v_pass.renderPass = bloom_render_pass_;
      v_pass.framebuffer = bloom_a_framebuffer_;
      v_pass.renderArea = {{0, 0}, {half_width, half_height}};
      v_pass.clearValueCount = 1;
      v_pass.pClearValues = &mask_clear;
      vkCmdBeginRenderPass(command_, &v_pass, VK_SUBPASS_CONTENTS_INLINE);
      post_viewport(command_, half_width, half_height);
      vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_blur_pipeline_);
      vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_pipeline_layout_, 0,
                              1, &post_set_blur_v_, 0, nullptr);
      push = PostPushConstants{};
      push.a[0] = 0.0F;
      push.a[1] = 1.0F;
      push.a[2] = bloom_width;
      vkCmdPushConstants(command_, post_pipeline_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                         sizeof(push), &push);
      vkCmdDraw(command_, 3, 1, 0, 0);
      vkCmdEndRenderPass(command_);
      barrier_to_shader_read(bloom_a_.image);
    }

    // 4) Composite into the LDR colour image.
    {
      VkRenderPassBeginInfo comp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      comp.renderPass = composite_render_pass_;
      comp.framebuffer = composite_framebuffer_;
      comp.renderArea = {{0, 0}, {static_cast<std::uint32_t>(width_),
                                 static_cast<std::uint32_t>(height_)}};
      VkClearValue comp_clear{};
      comp_clear.color = {{0.0F, 0.0F, 0.0F, 1.0F}};
      comp.clearValueCount = 1;
      comp.pClearValues = &comp_clear;
      vkCmdBeginRenderPass(command_, &comp, VK_SUBPASS_CONTENTS_INLINE);
      post_viewport(command_, static_cast<std::uint32_t>(width_),
                    static_cast<std::uint32_t>(height_));
      vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_composite_pipeline_);
      vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, post_pipeline_layout_, 0,
                              1, &post_set_composite_, 0, nullptr);
      push = PostPushConstants{};
      for (int index = 0; index < 4; ++index) {
        push.a[index] = display_params_[index];
        push.c[index] = display_params_[4 + index];
      }
      push.b[0] = bloom_on ? bloom_strength : 0.0F;
      // Menu backdrop blur (inventory): radius in render pixels, 0 = off.
      push.b[1] = backdrop_blur_px_ > 0.5F ? backdrop_blur_px_ : 0.0F;
      if (std::getenv("DAO_POST_COPY_ONLY") != nullptr) {
        push.a[0] = 1.0F;
        push.a[1] = 1.0F;
        push.a[2] = 1.0F;
        push.a[3] = 0.0F;
        push.b[0] = 0.0F;
        push.c[0] = 1.0F;
        push.c[1] = 1.0F;
        push.c[2] = 1.0F;
        push.c[3] = 1.0F;
      }
      vkCmdPushConstants(command_, post_pipeline_layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                         sizeof(push), &push);
      vkCmdDraw(command_, 3, 1, 0, 0);
      vkCmdEndRenderPass(command_);
    }

    // 5) Replay deferred overlays (HUD/menus) in display space.
    {
      VkRenderPassBeginInfo ov{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
      ov.renderPass = overlay_render_pass_;
      ov.framebuffer = overlay_framebuffer_;
      ov.renderArea = {{0, 0}, {static_cast<std::uint32_t>(width_),
                                 static_cast<std::uint32_t>(height_)}};
      ov.clearValueCount = 0;
      vkCmdBeginRenderPass(command_, &ov, VK_SUBPASS_CONTENTS_INLINE);
      VkViewport vp{0.0F, static_cast<float>(height_), static_cast<float>(width_),
                    -static_cast<float>(height_), 0.0F, 1.0F};
      VkRect2D sc{{0, 0}, {static_cast<std::uint32_t>(width_),
                           static_cast<std::uint32_t>(height_)}};
      vkCmdSetViewport(command_, 0, 1, &vp);
      vkCmdSetScissor(command_, 0, 1, &sc);
      recording_overlay_ = true;
      recording_ = true;
      for (const DrawItem& item : deferred_overlays_) {
        record_item(item);
      }
      recording_ = false;
      recording_overlay_ = false;
      deferred_overlays_.clear();
      vkCmdEndRenderPass(command_);
    }
  }

  if (presenting() && swap_acquired_) {
    // Move the rendered image to a blit source, blit it into the acquired
    // swapchain image and hand that to the presentation engine.
    VkImageMemoryBarrier to_source{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_source.oldLayout = post_active_frame_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                             : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    to_source.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_source.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_source.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_source.image = color_image_;
    to_source.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    to_source.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_source.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_source);

    VkImageMemoryBarrier to_destination{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_destination.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    to_destination.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_destination.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_destination.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_destination.image = swap_images_[swap_index_];
    to_destination.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    to_destination.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_destination);

    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {width_, height_, 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[1] = {static_cast<std::int32_t>(swap_extent_.width),
                          static_cast<std::int32_t>(swap_extent_.height), 1};
    vkCmdBlitImage(command_, color_image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   swap_images_[swap_index_], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                   VK_FILTER_NEAREST);

    VkImageMemoryBarrier to_present{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    to_present.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_present.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_present.image = swap_images_[swap_index_];
    to_present.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    to_present.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_present.dstAccessMask = 0;
    vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_present);
  } else {
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_),
                          1};
    vkCmdCopyImageToBuffer(command_, color_image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           readback_.buffer, 1, &region);
  }
  VkBufferMemoryBarrier to_host{};
  to_host.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
  to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_host.buffer = readback_.buffer;
  to_host.size = VK_WHOLE_SIZE;
  to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                       0, nullptr, 1, &to_host, 0, nullptr);

  const auto end_result = vkEndCommandBuffer(command_);
  if (end_result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkEndCommandBuffer", end_result));
  }
  const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO,
                            nullptr,
                            presenting() && swap_acquired_ ? 1U : 0U,
                            presenting() && swap_acquired_ ? &image_available_ : nullptr,
                            presenting() && swap_acquired_ ? &wait_stage : nullptr,
                            1,
                            &command_,
                            presenting() && swap_acquired_ ? 1U : 0U,
                            presenting() && swap_acquired_ ? &render_finished_ : nullptr};
  vkResetFences(device_, 1, &fence_);
  const auto submit_started = std::chrono::steady_clock::now();
  const auto submit_result = vkQueueSubmit(queue_, 1, &submit, fence_);
  if (submit_result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkQueueSubmit", submit_result));
  }
  const VkResult wait_result = vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX);
  if (wait_result != VK_SUCCESS) {
    throw std::runtime_error(error_text("vkWaitForFences", wait_result));
  }
  g_wait_ms = std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - submit_started)
                  .count();
  g_resolve_ms = std::chrono::duration<double, std::milli>(
                     std::chrono::steady_clock::now() - started)
                     .count();

  if (presenting() && swap_acquired_) {
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &render_finished_;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &swap_index_;
    const VkResult present_result = vkQueuePresentKHR(queue_, &present);
    swap_acquired_ = false;
    if (present_result == VK_ERROR_OUT_OF_DATE_KHR) {
      swap_needs_recreate_ = true;
    } else if (present_result != VK_SUCCESS && present_result != VK_SUBOPTIMAL_KHR) {
      if (timing()) {
        std::fprintf(stderr, "vulkan present failed: %s\n",
                     error_text("vkQueuePresentKHR", present_result).c_str());
      }
    }
    if (timing()) {
      std::fprintf(stderr,
                   "vulkan frame: begin %.2f ms, draw %.2f ms, submit+wait %.2f ms, "
                   "resolve %.2f ms\n",
                   g_begin_ms, g_draw_ms, g_wait_ms, g_resolve_ms);
      g_begin_ms = g_draw_ms = g_resolve_ms = g_wait_ms = 0.0;
    }
    return surface;  // presented: no pixels to hand back
  }
  surface.rgba.resize(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_) * 4);
  VkMappedMemoryRange range{};
  range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
  range.memory = readback_.memory;
  range.size = surface.rgba.size();
  vkInvalidateMappedMemoryRanges(device_, 1, &range);
  std::memcpy(surface.rgba.data(), readback_.mapped, surface.rgba.size());
  if (timing()) {
    std::fprintf(stderr,
                 "vulkan frame: begin %.2f ms, draw %.2f ms, submit+wait %.2f ms, "
                 "resolve %.2f ms\n",
                 g_begin_ms, g_draw_ms, g_wait_ms, g_resolve_ms);
    g_begin_ms = g_draw_ms = g_resolve_ms = g_wait_ms = 0.0;
  }
  return surface;
}

}  // namespace

std::unique_ptr<Backend> create_vulkan_backend(const WindowTarget* target) {
  try {
    return std::make_unique<VulkanBackend>(target);
  } catch (const std::exception&) {
    return nullptr;
  }
}

bool vulkan_available() {
  return g_available;
}

}  // namespace dao::render
