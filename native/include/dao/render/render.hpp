#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace dao::render {

/// 8-bit RGBA colour, un-premultiplied.
struct Color {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 255;
};

/// Column-major 4x4 matrix (the layout Vulkan and GL both take directly).
struct Mat4 {
  float m[16] = {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F,
                 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F};

  [[nodiscard]] static Mat4 translation(float x, float y, float z);
  [[nodiscard]] static Mat4 scale(float x, float y, float z);
  [[nodiscard]] static Mat4 multiply(const Mat4& left, const Mat4& right);
  [[nodiscard]] Mat4 operator*(const Mat4& other) const { return multiply(*this, other); }
};

/// Interleaved vertex: position, normal, texture coordinates and four
/// linear-blend-skinning influences (left zero for rigid geometry).
struct Vertex {
  float px = 0.0F;
  float py = 0.0F;
  float pz = 0.0F;
  float nx = 0.0F;
  float ny = 0.0F;
  float nz = 1.0F;
  float u = 0.0F;
  float v = 0.0F;
  std::uint16_t bones[4] = {0, 0, 0, 0};
  float weights[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  /// Baked lightmap multiplier sampled from the room atlas (white by default).
  float lr = 1.0F;
  float lg = 1.0F;
  float lb = 1.0F;
  /// Lightmap atlas coordinates (already offset/scaled by the room LMAT into
  /// the atlas, so the shader samples ``lightmap`` directly).
  float u2 = 0.0F;
  float v2 = 0.0F;
};

/// Immutable geometry, shared by every draw that references it.
/// Monotonic cookie assigned to every distinct resource object. Caching
/// backends key resources by address; when an owner frees a resource and a new
/// one is allocated at the same address (frequent during chargen rebuilds),
/// the cookie changes and forces a fresh upload instead of stale GPU data.
inline std::uint64_t next_resource_instance() {
  static std::atomic<std::uint64_t> counter{1};
  return counter.fetch_add(1, std::memory_order_relaxed);
}

struct MeshData {
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> indices;
  std::uint64_t instance_id = next_resource_instance();

  MeshData() = default;
  MeshData(const MeshData& other)
      : vertices(other.vertices), indices(other.indices),
        instance_id(next_resource_instance()) {}
  MeshData& operator=(const MeshData& other) {
    if (this != &other) {
      vertices = other.vertices;
      indices = other.indices;
      instance_id = next_resource_instance();
    }
    return *this;
  }
  MeshData(MeshData&& other) noexcept
      : vertices(std::move(other.vertices)), indices(std::move(other.indices)),
        instance_id(other.instance_id) {}
  MeshData& operator=(MeshData&& other) noexcept {
    if (this != &other) {
      vertices = std::move(other.vertices);
      indices = std::move(other.indices);
      instance_id = other.instance_id;
    }
    return *this;
  }
};

/// Display/post-processing settings matching the original Video options and
/// the shipped framebuffer-effect chain (`da_bloom.ffx` + `tonemapshader.psh`
/// + the Video Gamma slider). `post_process` is the viewer's default; the
/// software/legacy parity paths leave it off so their output is unchanged.
struct RenderSettings {
  /// `VideoOptions.Gamma` (0..1, shipped default 0.5 = neutral).
  float gamma = 0.5F;
  /// `VideoOptions.EnableFrameBufferEffects`: bloom chain on/off.
  bool framebuffer_effects = true;
  /// `VideoOptions.AntialiasIndex`: 0 off, 1=2x, 2=4x, 3=8x MSAA.
  int antialiasing = 0;
  /// Render the HDR scene + post chain (bloom, exposure/tonemap, gamma).
  bool post_process = false;
};

/// RGBA8 image used for sampling (`dds` payloads decoded once, uploaded once).
struct Texture {
  std::int32_t width = 0;
  std::int32_t height = 0;
  std::vector<std::uint8_t> rgba;
  /// Increment when ``rgba`` changes in place.  Backends cache uploads by
  /// texture address, so a mutable texture (the menu overlay) must bump this
  /// to be re-uploaded; 0 is the normal immutable value.
  std::uint64_t revision = 0;
  /// Screen-space overlays sample 1:1 and do not need a mip chain; skipping
  /// it keeps per-redraw uploads cheap.
  bool mipmaps = true;
  /// Object identity cookie (see next_resource_instance): detects a new
  /// texture object allocated at a previously cached address.
  std::uint64_t instance_id = next_resource_instance();

  Texture() = default;
  Texture(const Texture& other)
      : width(other.width), height(other.height), rgba(other.rgba),
        revision(other.revision), mipmaps(other.mipmaps),
        instance_id(next_resource_instance()) {}
  Texture& operator=(const Texture& other) {
    if (this != &other) {
      width = other.width;
      height = other.height;
      rgba = other.rgba;
      revision = other.revision;
      mipmaps = other.mipmaps;
      instance_id = next_resource_instance();
    }
    return *this;
  }
  Texture(Texture&& other) noexcept
      : width(other.width), height(other.height), rgba(std::move(other.rgba)),
        revision(other.revision), mipmaps(other.mipmaps),
        instance_id(other.instance_id) {}
  Texture& operator=(Texture&& other) noexcept {
    if (this != &other) {
      width = other.width;
      height = other.height;
      rgba = std::move(other.rgba);
      revision = other.revision;
      mipmaps = other.mipmaps;
      instance_id = other.instance_id;
    }
    return *this;
  }
};

/// How a draw combines with what is already in the colour buffer.
enum class Blend {
  Opaque,   ///< overwrite
  Alpha,    ///< source-over: texel alpha (times ``colour.a``) fades into the target
  Additive, ///< add texel colour to the target (fire, glow sprites)
  Multiply, ///< dst * mix(1, texel.rgb, colour.a) (windowed shadow/vignette maps)
};

/// One static point light for actor lighting (``_lc.mmh`` ``nplt`` nodes:
/// world position, reach/radius, and RGBA colour). Actors are lit by the
/// room's ``Char_*`` lights; room geometry keeps its baked lightmap.
struct WorldLight {
  float position[3] = {0.0F, 0.0F, 0.0F};
  float reach = 1.0F;
  float colour[4] = {0.0F, 0.0F, 0.0F, 1.0F};
};

/// Per-draw lighting block: static point lights (the engine's static register
/// set plus the room's dynamic slot) plus ambient and sun, in world space.
struct WorldLighting {
  int count = 0;
  WorldLight lights[4]{};
  float ambient[4] = {0.0F, 0.0F, 0.0F, 1.0F};
  float sun_direction[3] = {0.0F, 0.0F, 0.0F};
  float sun_colour[4] = {0.0F, 0.0F, 0.0F, 0.0F};
};

/// One draw: geometry, placement and shading inputs. The backend owns no state
/// of a caller's; the same item can be reused every frame.
struct DrawItem {
  const MeshData* mesh = nullptr;
  const Texture* texture = nullptr;  ///< null shades with ``colour``
  /// Optional tint mask sampled with the same UVs: its **alpha** channel is the
  /// blend weight between the raw texel and the skin-tinted texel (RGB carries
  /// clothing dye masks; exposed skin is the fourth tint pairing).
  const Texture* tint_mask = nullptr;
  Mat4 transform{};
  /// Rotation applied to normals for shading (translation/perspective excluded).
  Mat4 normals{};
  /// Model-space -> world matrix (z-up) for world-space actor lighting. Only
  /// used when ``world_lit`` is true; other draws use the legacy view-normal
  /// headlight or their baked lightmap.
  Mat4 world{};
  bool world_lit = false;
  WorldLighting lighting{};
  /// True when the material is baked-lightmapped (Static1): draw item keeps
  /// track for diagnostics / software fallback; the Vulkan path uses
  /// ``lightmap != nullptr``.
  bool lightmapped = false;
  /// Baked room lightmap atlas (Static1 ``smpLightmap``) sampled per pixel with
  /// the vertex lightmap UVs (already LMAT-transformed at load).
  const Texture* lightmap = nullptr;
  /// Tangent-space normal map (RGB, unpacked from DXT5nm at load).
  const Texture* normal_map = nullptr;
  /// Specular mask (Static1 ``smpSpecularMask``): rgb scales specular, alpha is
  /// the Blinn exponent (alpha * 255 + 1).
  const Texture* specular_mask = nullptr;
  /// ``mml_vFalloffParams`` (x y z w); z/w drive the grazing-angle fresnel
  /// factor that multiplies specular in Static1.vsh/Ch1.vsh.
  float falloff[4] = {0.0F, 0.0F, 1.5F, 1.5F};
  /// ``mml_fSpecularReflectionMult`` (reflection probe contribution; reserved
  /// for the cubemap pass and the specular self-gain).
  float specular_mult = 1.0F;
  /// Fog mix matching ``mml_vFogParams``: rgb fog colour, params.x = 1-fogCap
  /// (minimum remaining scene factor), params.y = fog density squared.
  bool fog_enabled = false;
  float fog_colour[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  float fog_params[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  /// Lighting-space camera position (x y z, w = 1 when valid) for specular.
  float view_position[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  /// ``false`` uses ``colour`` flat; ``true`` shades by the view-space normal.
  bool lit = false;
  /// Multiplied into sampled texels (hair/skin tint, and the HUD's text colour).
  /// White leaves the texture untouched. Both backends apply it.
  float tint[4] = {1.0F, 1.0F, 1.0F, 1.0F};
  /// Hair shells store a strand/luminance map, not a diffuse: use the texel's
  /// brightness as detail and take the hue from ``tint``.
  bool tint_luminance = false;
  /// Object tint/glow: the engine character shader computes
  /// ``(1 - glow.a) * saturate(colour / (1 - glow.rgb))`` after lighting
  /// (``mml_vTintColor`` in ``ch1.psh``/``face0.psh``; CTAB register c29/c48;
  /// ``SelectCharacter.mat`` comment). All-zero means no change.
  float glow[4] = {0.0F, 0.0F, 0.0F, 0.0F};
  /// Optional label for diagnostics (``DAO_PIXEL_DEBUG``), never used for shading.
  const char* debug_name = nullptr;
  /// Drop texels with zero alpha. DAO materials decide blending by state, and
  /// many diffuse maps carry a fully zero alpha channel that must be ignored.
  bool alpha_test = false;
  /// Skinning palette (one matrix per bone): position/normal are blended by the
  /// vertex weights. Null keeps the geometry rigid.
  const Mat4* palette = nullptr;
  std::size_t palette_size = 0;
  Color colour{255, 255, 255, 255};
  /// Blending mode; ``Alpha`` is what the HUD (and later transparency) needs.
  Blend blend = Blend::Opaque;
  /// Screen-space overlays sit on top of the 3D pass and must not be depth-tested.
  bool depth_test = true;
  /// Runtime shadow participation (``mshh`` flags 6176 cast / 6304 receive).
  /// Only used by backends that implement the retail shadow-map passes; the
  /// shader gate (``receive_shadow`` into w) is independent of lighting intent.
  bool cast_shadow = false;
  bool receive_shadow = false;
};

/// Retail dynamic shadow-map settings for one frame (``ShadowMaps``: near/far
/// partitions, ``LightManagerDefault::PrepareFrame`` light direction).
struct ShadowSettings {
  bool enabled = false;
  /// Light travel direction in render space (Y-up), normalised by the caller.
  float direction[3] = {0.0F, -1.0F, 0.0F};
  /// View-projection of the main camera; slice planes and near-end plane are
  /// derived from it (retail: camera near, slice end 7/20 per detail level).
  Mat4 view_projection{};
  float near_end = 7.0F;
  float far_end = 20.0F;
  int map_size = 512;
  float blur_width = 0.35F;
};

/// One instance of a mesh: its placement and (optionally) its own bone palette.
struct Instance {
  Mat4 transform{};
  const Mat4* palette = nullptr;
  std::size_t palette_size = 0;
};

/// CPU-visible framebuffer result.
struct Surface {
  std::int32_t width = 0;
  std::int32_t height = 0;
  std::vector<std::uint8_t> rgba;

  [[nodiscard]] const std::uint8_t* pixel(std::int32_t x, std::int32_t y) const;
};

/// Renderer interface. The software backend is the deterministic reference;
/// the Vulkan backend (phase-31 next step) implements the same contract.
class Backend {
 public:
  virtual ~Backend() = default;

  /// Start a frame, clearing to ``clear``; the depth buffer resets to far.
  virtual void begin_frame(std::int32_t width, std::int32_t height, Color clear) = 0;

  /// Submit one draw. Items are rasterised in call order with z-testing.
  virtual void draw(const DrawItem& item) = 0;

  /// Tell the backend this mesh's vertices/indices change every frame (HUD text), so a
  /// caching backend must re-upload it instead of trusting its contents.
  virtual void mark_dynamic(const MeshData& mesh) { static_cast<void>(mesh); }

  /// Pre-upload an immutable texture without drawing it (used to move UI tab
  /// artwork uploads out of interactive tab-switch frames).
  virtual void preload_texture(const Texture& texture) { static_cast<void>(texture); }

  /// Blur the HDR/LDR scene behind the sharp HUD/overlay pass while a book
  /// menu (inventory) is open.  ``radius_px`` is in render pixels; 0 disables.
  /// Backends without a post chain rasterise the scene into a first pass and
  /// blur it before replaying the screen-space overlays.
  virtual void set_menu_backdrop_blur(float radius_px) { static_cast<void>(radius_px); }

  /// Apply display/post-processing settings (Video options). Backends that do
  /// not implement the chain ignore this; Vulkan applies it on the next frame.
  virtual void set_render_settings(const RenderSettings& settings) {
    static_cast<void>(settings);
  }

  /// Arm the retail dynamic shadow-map passes for the next frame (called by
  /// the viewer before ``begin_frame``). Backends without shadow maps ignore
  /// it; the software reference keeps its legacy path.
  virtual void set_shadow_settings(const ShadowSettings& settings) {
    static_cast<void>(settings);
  }

  /// Draw one mesh once per instance (one GPU draw where the backend allows).
  virtual void draw_instanced(const MeshData& mesh, const Texture* texture,
                              const Mat4& view_projection, const Mat4& normals, bool lit,
                              Color colour, std::span<const Instance> instances) = 0;

  /// Finish the frame and return the colour buffer (backend may move it).
  [[nodiscard]] virtual Surface resolve() = 0;

  [[nodiscard]] virtual const char* name() const noexcept = 0;
};

/// Deterministic CPU rasteriser: z-buffered, nearest-sampled, no threading.
class SoftwareBackend final : public Backend {
 public:
  SoftwareBackend() = default;
  ~SoftwareBackend() override = default;

  void begin_frame(std::int32_t width, std::int32_t height, Color clear) override;
  void draw(const DrawItem& item) override;
  void draw_instanced(const MeshData& mesh, const Texture* texture,
                      const Mat4& view_projection, const Mat4& normals, bool lit,
                      Color colour, std::span<const Instance> instances) override;
  void set_menu_backdrop_blur(float radius_px) override {
    backdrop_blur_px_ = radius_px > 0.0F ? radius_px : 0.0F;
  }
  [[nodiscard]] Surface resolve() override;
  /// Rasterise everything queued so far into the persistent colour/depth
  /// buffers without returning the surface (used to snapshot a static layer).
  void flush();
  /// Copy the current colour/depth buffers out/in (same width/height only).
  void save_state(std::vector<std::uint8_t>& out_color, std::vector<float>& out_depth) const;
  bool restore_state(const std::vector<std::uint8_t>& in_color,
                     const std::vector<float>& in_depth);

  /// Rasteriser counters, useful when a frame comes out empty.
  struct Stats {
    std::size_t triangles = 0;
    std::size_t fragments = 0;
    std::size_t depth_passed = 0;
  };
  [[nodiscard]] const Stats& stats() const noexcept { return stats_; }
  [[nodiscard]] const char* name() const noexcept override { return "software"; }

 private:
  void render_pending();
  struct RasterVertex {
    float x = 0.0F;  ///< clip-space x
    float y = 0.0F;  ///< clip-space y
    float w = 1.0F;  ///< clip-space w (view depth)
    float inv_w = 1.0F;  ///< cached 1/w: recomputing it per band per triangle was hot
    float sx = 0.0F;     ///< cached screen x (pixels)
    float sy = 0.0F;     ///< cached screen y (pixels)
    float u = 0.0F;
    float v = 0.0F;
    float u2 = 0.0F;
    float v2 = 0.0F;
    float lr = 1.0F;
    float lg = 1.0F;
    float lb = 1.0F;
    float light = 1.0F;
  };

  /// Project every vertex of ``item`` once (main thread); the band workers then
  /// only rasterise triangles against the shared, read-only projection.
  struct ProjectedItem {
    std::vector<RasterVertex> vertices;
    float min_y = 0.0F;  ///< screen-space y range, so a band can skip the item
    float max_y = 0.0F;
  };
  void project_item(const DrawItem& item, ProjectedItem& projected) const;
  void rasterise_item(const DrawItem& item, const ProjectedItem& projected) const;
  [[nodiscard]] RasterVertex project(const Vertex& vertex, const Mat4& transform,
                                     const Mat4& normals, bool lit,
                                     const DrawItem& item) const;
  void rasterise(const DrawItem& item, const RasterVertex& a, const RasterVertex& b,
                 const RasterVertex& c) const;
  void rasterise_triangle(const DrawItem& item, const RasterVertex& a, const RasterVertex& b,
                          const RasterVertex& c) const;
  /// Separable box blur of ``color_`` in place (clamped edges), used for the
  /// inventory-menu backdrop between the scene pass and the overlay pass.
  void blur_backdrop(int radius) const;

  mutable Stats stats_;
  /// Draws are queued and rasterised band-parallel in ``resolve``; each band
  /// owns whole scanlines, so the result is identical to the serial order.
  std::vector<DrawItem> queued_;
  /// Diagnostics only: which item last wrote each pixel, so near-equal-depth
  /// overwrites (z-fighting) can be attributed to a pair of materials.
  mutable std::vector<const char*> writers_;
  std::int32_t width_ = 0;
  std::int32_t height_ = 0;
  mutable std::vector<std::uint8_t> color_;
  mutable std::vector<float> depth_;
  /// Menu backdrop blur radius in render pixels (0 = off, set per frame by
  /// the viewer while a book screen is open).
  float backdrop_blur_px_ = 0.0F;
};

}  // namespace dao::render
