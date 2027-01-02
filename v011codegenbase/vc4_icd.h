#ifndef VC4_ICD_H
#define VC4_ICD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <sys/ioctl.h>
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Hardware & Implementation Limits
 * ============================================================================ */
#define VC4_MAX_BO_HANDLES          64
#define VC4_CL_BUFFER_SIZE          (32 * 1024)
#define VC4_MAX_VERTEX_ATTRIBS      8
#define VC4_MAX_COLOR_ATTACHMENTS   1
#define VC4_MAX_DESCRIPTOR_SETS     4
#define VC4_MAX_PUSH_CONSTANTS_SIZE 128
#define VC4_MAX_TEXTURE_UNITS       8
#define VC4_TILE_WIDTH              64
#define VC4_TILE_HEIGHT             64

/* ============================================================================
 * Linux DRM / Broadcom VC4 IOCTL Definitions & Flags
 * ============================================================================ */
#define VC4_DRM_IOCTL_BASE          'd'
#define VC4_COMMAND_BASE            0x40

#define DRM_VC4_SUBMIT_CL           0x00
#define DRM_VC4_WAIT_SEQNO          0x01
#define DRM_VC4_WAIT_BO             0x02
#define DRM_VC4_CREATE_BO           0x03
#define DRM_VC4_MMAP_BO             0x04
#define DRM_VC4_CREATE_SHADER_BO    0x05
#define DRM_VC4_GET_HANG_STATE      0x06
#define DRM_VC4_GET_PARAM           0x07
#define DRM_VC4_LABEL_BO            0x08
#define DRM_VC4_SET_TILING          0x09
#define DRM_VC4_GET_TILING          0x0a
#define DRM_VC4_PERFMON_CREATE      0x0b
#define DRM_VC4_PERFMON_DESTROY     0x0c
#define DRM_VC4_PERFMON_GET_VALUES  0x0d

/* Submit CL Flags */
#define VC4_SUBMIT_CL_USE_CLEAR_COLOR           (1 << 0)
#define VC4_SUBMIT_CL_FIXED_RCL_ORDER           (1 << 1)
#define VC4_SUBMIT_CL_RCL_ORDER_INCREASING_X    (1 << 2)
#define VC4_SUBMIT_CL_RCL_ORDER_INCREASING_Y    (1 << 3)

/* Tiling Formats */
#define DRM_FORMAT_MOD_BROADCOM_VC4_T_TILED     1

/* VC4 Hardware Control List (CL) Packet Opcodes */
enum vc4_cl_opcode {
    VC4_PACKET_HALT                         = 0,
    VC4_PACKET_NOP                          = 1,
    VC4_PACKET_FLUSH                        = 4,
    VC4_PACKET_FLUSH_ALL                    = 5,
    VC4_PACKET_START_TILE_BINNING           = 6,
    VC4_PACKET_INCREMENT_SEMAPHORE          = 7,
    VC4_PACKET_WAIT_ON_SEMAPHORE            = 8,
    VC4_PACKET_BRANCH                       = 16,
    VC4_PACKET_BRANCH_TO_SUB_LIST           = 17,
    VC4_PACKET_RETURN_FROM_SUB_LIST         = 18,
    VC4_PACKET_STORE_MS_TILE_BUFFER         = 24,
    VC4_PACKET_STORE_MS_TILE_BUFFER_AND_EOF = 25,
    VC4_PACKET_STORE_FULL_RES_TILE_BUFFER   = 26,
    VC4_PACKET_LOAD_FULL_RES_TILE_BUFFER    = 27,
    VC4_PACKET_STORE_TILE_BUFFER_GENERAL    = 28,
    VC4_PACKET_LOAD_TILE_BUFFER_GENERAL     = 29,
    VC4_PACKET_GL_INDEXED_PRIMITIVE         = 32,
    VC4_PACKET_GL_ARRAY_PRIMITIVE           = 33,
    VC4_PACKET_COMPRESSED_PRIMITIVE         = 48,
    VC4_PACKET_CLIPPED_COMPRESSED_PRIMITIVE = 49,
    VC4_PACKET_PRIMITIVE_LIST_FORMAT        = 56,
    VC4_PACKET_GL_SHADER_STATE              = 64,
    VC4_PACKET_NV_SHADER_STATE              = 65,
    VC4_PACKET_VG_SHADER_STATE              = 66,
    VC4_PACKET_VG_INLINE_SHADER_RECORD      = 67,
    VC4_PACKET_CONFIGURATION_BITS           = 96,
    VC4_PACKET_FLAT_SHADE_FLAGS             = 97,
    VC4_PACKET_POINT_SIZE                   = 98,
    VC4_PACKET_LINE_WIDTH                   = 99,
    VC4_PACKET_RHT_X_BOUNDARY               = 100,
    VC4_PACKET_DEPTH_OFFSET                 = 101,
    VC4_PACKET_CLIP_WINDOW                  = 102,
    VC4_PACKET_VIEWPORT_OFFSET              = 103,
    VC4_PACKET_Z_MIN_AND_MAX_CLAMPING_VALUES= 104,
    VC4_PACKET_CLIPPER_XY_SCALING           = 105,
    VC4_PACKET_CLIPPER_Z_SCALING            = 106,
    VC4_PACKET_TILE_BINNING_MODE_CONFIG     = 112,
    VC4_PACKET_TILE_RENDERING_MODE_CONFIG   = 113,
    VC4_PACKET_CLEAR_COLORS                 = 114,
    VC4_PACKET_TILE_COORDINATES             = 115,
};

struct drm_vc4_submit_cl {
    uint64_t bin_cl;
    uint64_t render_cl;
    uint64_t shader_rec;
    uint64_t uniforms;
    uint64_t bo_handles;

    uint32_t bin_cl_size;
    uint32_t render_cl_size;
    uint32_t shader_rec_size;
    uint32_t shader_rec_count;
    uint32_t uniforms_size;
    uint32_t bo_handle_count;

    uint32_t width;
    uint32_t height;
    uint32_t min_x_tile;
    uint32_t min_y_tile;
    uint32_t max_x_tile;
    uint32_t max_y_tile;

    struct {
        uint32_t handle;
        uint32_t read_write_flag;
        uint32_t pad;
    } color_read, color_write, zs_read, zs_write, msaa_color_write, msaa_zs_write;

    uint32_t clear_color[2];
    uint32_t clear_z;
    uint8_t clear_s;
    uint8_t pad[3];
    uint32_t flags;
    uint64_t seqno;
    uint32_t perfmonid;
};

struct drm_vc4_wait_seqno {
    uint64_t seqno;
    uint64_t timeout_ns;
};

struct drm_vc4_wait_bo {
    uint32_t handle;
    uint32_t pad;
    uint64_t timeout_ns;
};

struct drm_vc4_create_bo {
    uint32_t size;
    uint32_t flags;
    uint32_t handle;
    uint32_t pad;
};

struct drm_vc4_mmap_bo {
    uint32_t handle;
    uint32_t flags;
    uint64_t offset;
};

struct drm_vc4_create_shader_bo {
    uint32_t size;
    uint32_t flags;
    uint64_t data;
    uint32_t handle;
    uint32_t pad;
};

struct drm_vc4_get_param {
    uint32_t param;
    uint32_t pad;
    uint64_t value;
};

struct drm_vc4_set_tiling {
    uint32_t handle;
    uint32_t flags;
    uint64_t modifier;
};

struct drm_gem_close {
    uint32_t handle;
    uint32_t pad;
};

#define DRM_IOCTL_VC4_SUBMIT_CL         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_SUBMIT_CL, struct drm_vc4_submit_cl)
#define DRM_IOCTL_VC4_WAIT_SEQNO        _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_SEQNO, struct drm_vc4_wait_seqno)
#define DRM_IOCTL_VC4_WAIT_BO           _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_BO, struct drm_vc4_wait_bo)
#define DRM_IOCTL_VC4_CREATE_BO         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_BO, struct drm_vc4_create_bo)
#define DRM_IOCTL_VC4_MMAP_BO           _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_MMAP_BO, struct drm_vc4_mmap_bo)
#define DRM_IOCTL_VC4_CREATE_SHADER_BO  _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_SHADER_BO, struct drm_vc4_create_shader_bo)
#define DRM_IOCTL_VC4_GET_PARAM         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_GET_PARAM, struct drm_vc4_get_param)
#define DRM_IOCTL_VC4_SET_TILING        _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_SET_TILING, struct drm_vc4_set_tiling)
#define DRM_IOCTL_GEM_CLOSE             _IOW (VC4_DRM_IOCTL_BASE, 0x09, struct drm_gem_close)

/* ============================================================================
 * Dispatchable ICD Objects (Must start with VK_LOADER_DATA)
 * ============================================================================ */
struct vc4_instance {
    VK_LOADER_DATA loader_data;
    VkAllocationCallbacks alloc;
    uint32_t api_version;
    bool debug_report_enabled;
    struct vc4_physical_device *phys_dev;
};

struct vc4_physical_device {
    VK_LOADER_DATA loader_data;
    struct vc4_instance *instance;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceFeatures features;
    VkPhysicalDeviceMemoryProperties mem_props;
    VkQueueFamilyProperties queue_family_props;
    uint64_t v3d_ident0;
    uint64_t v3d_ident1;
};

struct vc4_queue {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
    uint32_t family_index;
    uint32_t queue_index;
    uint64_t last_seqno;
};

struct vc4_device {
    VK_LOADER_DATA loader_data;
    struct vc4_physical_device *phys_dev;
    VkAllocationCallbacks alloc;
    int drm_fd;
    bool userland_fallback;
    uint32_t next_fake_handle;
    struct vc4_queue *queue;
};

/* ============================================================================
 * Non-Dispatchable ICD Objects & Resource Handles
 * ============================================================================ */
struct vc4_device_memory {
    uint32_t bo_handle;
    VkDeviceSize size;
    uint32_t mem_type_index;
    uint64_t mmap_offset;
    void *mapped_ptr;
    bool is_shader_bo;
};

struct vc4_buffer {
    VkDeviceSize size;
    VkBufferUsageFlags usage;
    struct vc4_device_memory *mem;
    VkDeviceSize mem_offset;
};

struct vc4_buffer_view {
    struct vc4_buffer *buffer;
    VkFormat format;
    VkDeviceSize offset;
    VkDeviceSize range;
};

struct vc4_image {
    VkExtent3D extent;
    VkFormat format;
    VkImageType image_type;
    VkImageTiling tiling;
    VkImageUsageFlags usage;
    VkImageLayout current_layout;
    uint32_t mip_levels;
    uint32_t array_layers;
    struct vc4_device_memory *mem;
    VkDeviceSize mem_offset;
    uint32_t stride;
    bool is_t_tiled;
};

struct vc4_image_view {
    struct vc4_image *image;
    VkImageViewType view_type;
    VkFormat format;
    VkComponentMapping components;
    VkImageSubresourceRange subresource_range;
};

struct vc4_sampler {
    VkFilter mag_filter;
    VkFilter min_filter;
    VkSamplerMipmapMode mipmap_mode;
    VkSamplerAddressMode address_mode_u;
    VkSamplerAddressMode address_mode_v;
    VkSamplerAddressMode address_mode_w;
    float mip_lod_bias;
    float min_lod;
    float max_lod;
    VkBorderColor border_color;
    uint32_t hw_tex_param0; /* Pre-packed VC4 TMU config word 0 */
    uint32_t hw_tex_param1; /* Pre-packed VC4 TMU config word 1 */
};

struct vc4_shader_module {
    size_t code_size;
    uint32_t *qpu_code;
    uint32_t num_uniforms;
    uint32_t num_inputs;
    bool uses_discard;
};

/* ============================================================================
 * Synchronization Primitives
 * ============================================================================ */
struct vc4_fence {
    uint64_t seqno;
    bool signaled;
};

struct vc4_semaphore {
    uint64_t seqno;
    bool signaled;
};

struct vc4_event {
    bool signaled;
};

/* ============================================================================
 * Render Pass & Framebuffer
 * ============================================================================ */
struct vc4_render_pass {
    uint32_t attachment_count;
    VkAttachmentDescription attachments[2]; /* Color + Depth/Stencil */
    VkAttachmentLoadOp color_load_op;
    VkAttachmentStoreOp color_store_op;
    VkAttachmentLoadOp depth_load_op;
    VkAttachmentStoreOp depth_store_op;
};

struct vc4_framebuffer {
    struct vc4_render_pass *render_pass;
    uint32_t attachment_count;
    struct vc4_image_view *attachments[2];
    uint32_t width;
    uint32_t height;
    uint32_t layers;
};

/* ============================================================================
 * Descriptors, Push Constants & Pipeline State
 * ============================================================================ */
struct vc4_descriptor_set_layout {
    uint32_t binding_count;
    VkDescriptorSetLayoutBinding *bindings;
};

struct vc4_descriptor_pool {
    uint32_t max_sets;
    uint32_t allocated_sets;
};

struct vc4_descriptor_set {
    struct vc4_descriptor_set_layout *layout;
    struct vc4_buffer *bound_ubo;
    VkDeviceSize ubo_offset;
    VkDeviceSize ubo_range;
    struct vc4_image_view *bound_textures[VC4_MAX_TEXTURE_UNITS];
    struct vc4_sampler *bound_samplers[VC4_MAX_TEXTURE_UNITS];
};

struct vc4_pipeline_layout {
    uint32_t set_layout_count;
    struct vc4_descriptor_set_layout **set_layouts;
    uint32_t push_constant_range_count;
    VkPushConstantRange *push_constant_ranges;
};

struct vc4_graphics_pipeline {
    struct vc4_pipeline_layout *layout;
    struct vc4_shader_module *vert_shader;
    struct vc4_shader_module *frag_shader;
    struct vc4_device_memory *shader_bo; /* Compiled QPU binary BO */

    /* Vertex input state */
    uint32_t vertex_binding_stride;
    uint32_t vertex_attrib_count;
    VkVertexInputAttributeDescription vertex_attribs[VC4_MAX_VERTEX_ATTRIBS];

    /* Fixed-function rasterizer & depth/stencil state */
    VkPrimitiveTopology topology;
    VkPolygonMode polygon_mode;
    VkCullModeFlags cull_mode;
    VkFrontFace front_face;
    float line_width;
    bool depth_bias_enable;
    float depth_bias_constant;
    float depth_bias_slope;

    VkViewport viewport;
    VkRect2D scissor;
    uint32_t dynamic_state_mask; /* Bitmask for dynamic viewport, scissor, line width, etc. */

    bool depth_test_enable;
    bool depth_write_enable;
    VkCompareOp depth_compare_op;
    bool stencil_test_enable;

    /* Color blend state */
    bool blend_enable;
    VkBlendFactor src_color_blend_factor;
    VkBlendFactor dst_color_blend_factor;
    VkBlendOp color_blend_op;
    VkBlendFactor src_alpha_blend_factor;
    VkBlendFactor dst_alpha_blend_factor;
    VkBlendOp alpha_blend_op;
    VkColorComponentFlags color_write_mask;

    /* Pre-packed VC4 hardware configuration bits */
    uint8_t hw_cfg_bits[3];
};

/* ============================================================================
 * Command Recording & Hardware Control Lists (CL)
 * ============================================================================ */
struct vc4_command_pool {
    uint32_t queue_family_index;
    VkCommandPoolCreateFlags flags;
};

struct vc4_command_buffer {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
    struct vc4_command_pool *pool;
    VkCommandBufferLevel level;

    /* Control List (CL) & Uniform Backing Storage */
    struct vc4_device_memory *cl_bo;
    uint8_t *bin_cl;
    uint32_t bin_cl_size;
    uint32_t bin_cl_capacity;

    uint8_t *render_cl;
    uint32_t render_cl_size;
    uint32_t render_cl_capacity;

    uint8_t *shader_rec;
    uint32_t shader_rec_size;
    uint32_t shader_rec_count;

    uint32_t *uniforms;
    uint32_t uniforms_size;

    /* Referenced Buffer Objects for Kernel Validation */
    uint32_t bo_handles[VC4_MAX_BO_HANDLES];
    uint32_t bo_count;

    /* Active Render Pass & Pipeline State */
    struct vc4_render_pass *active_render_pass;
    struct vc4_framebuffer *active_framebuffer;
    struct vc4_graphics_pipeline *bound_pipeline;
    struct vc4_descriptor_set *bound_descriptor_sets[VC4_MAX_DESCRIPTOR_SETS];

    /* Vertex & Index Buffer Bindings */
    struct vc4_buffer *bound_vbo;
    VkDeviceSize bound_vbo_offset;
    struct vc4_buffer *bound_ibo;
    VkDeviceSize bound_ibo_offset;
    VkIndexType bound_index_type;

    /* Dynamic State Overrides */
    VkViewport dynamic_viewport;
    VkRect2D dynamic_scissor;
    float dynamic_line_width;
    float dynamic_depth_bias_constant;
    float dynamic_depth_bias_slope;
    float dynamic_blend_constants[4];
    uint8_t push_constants[VC4_MAX_PUSH_CONSTANTS_SIZE];

    /* Render Targets & Clear Values */
    struct vc4_image *color_target;
    struct vc4_image *depth_target;
    uint32_t clear_color[2];
    float clear_depth;
    uint8_t clear_stencil;
    uint32_t width;
    uint32_t height;

    /* Execution & Recording Flags */
    bool is_recording;
    bool state_dirty;
};

/* ============================================================================
 * Window System Integration (WSI)
 * ============================================================================ */
struct vc4_surface {
    void *native_display;
    void *native_window;
    uint32_t width;
    uint32_t height;
};

struct vc4_swapchain {
    struct vc4_device *device;
    struct vc4_surface *surface;
    VkFormat format;
    VkColorSpaceKHR color_space;
    VkPresentModeKHR present_mode;
    VkExtent2D extent;
    uint32_t image_count;
    struct vc4_image *images[3];
    uint32_t current_index;
};

/* ============================================================================
 * Cross-Module Dispatch & Driver Helper Functions
 * ============================================================================ */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion);

PFN_vkVoidFunction vc4_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_wsi_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_mem_res_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_cmd_submit_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_pipeline_lookup_proc_addr(const char *name);

/* Kernel DRM & Buffer Object Management */
int vc4_drm_ioctl(int fd, unsigned long request, void *arg);
VkResult vc4_bo_alloc(struct vc4_device *dev, VkDeviceSize size, uint32_t mem_type, struct vc4_device_memory **out_mem);
VkResult vc4_bo_alloc_shader(struct vc4_device *dev, const void *qpu_code, size_t size, struct vc4_device_memory **out_mem);
void vc4_bo_free(struct vc4_device *dev, struct vc4_device_memory *mem);
VkResult vc4_bo_map(struct vc4_device *dev, struct vc4_device_memory *mem, void **out_ptr);
void vc4_bo_unmap(struct vc4_device *dev, struct vc4_device_memory *mem);
VkResult vc4_bo_wait(struct vc4_device *dev, uint32_t handle, uint64_t timeout_ns);
VkResult vc4_seqno_wait(struct vc4_device *dev, uint64_t seqno, uint64_t timeout_ns);

/* Hardware Control List (CL) Emission Helpers */
void vc4_cmd_add_bo(struct vc4_command_buffer *cmd, uint32_t handle);
void vc4_cl_emit_u8(uint8_t **cl, uint32_t *size, uint8_t val);
void vc4_cl_emit_u16(uint8_t **cl, uint32_t *size, uint16_t val);
void vc4_cl_emit_u32(uint8_t **cl, uint32_t *size, uint32_t val);
void vc4_cl_emit_f32(uint8_t **cl, uint32_t *size, float val);
VkResult vc4_cmd_emit_state_changes(struct vc4_command_buffer *cmd);
VkResult vc4_cmd_build_rcl(struct vc4_command_buffer *cmd);

#ifdef __cplusplus
}
#endif

#endif /* VC4_ICD_H */
