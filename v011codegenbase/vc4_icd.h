#ifndef VC4_ICD_H
#define VC4_ICD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VC4_MAX_BO_HANDLES 64
#define VC4_CL_BUFFER_SIZE (32 * 1024)

/* Linux DRM / Broadcom VC4 IOCTL Definitions */
#define VC4_DRM_IOCTL_BASE 'd'
#define VC4_COMMAND_BASE 0x40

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

struct drm_gem_close {
    uint32_t handle;
    uint32_t pad;
};

/* Dispatchable ICD objects require VK_LOADER_DATA as their first member */
struct vc4_instance {
    VK_LOADER_DATA loader_data;
    VkAllocationCallbacks alloc;
    uint32_t api_version;
    struct vc4_physical_device *phys_dev;
};

struct vc4_physical_device {
    VK_LOADER_DATA loader_data;
    struct vc4_instance *instance;
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem_props;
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

/* Non-dispatchable ICD objects */
struct vc4_device_memory {
    uint32_t bo_handle;
    VkDeviceSize size;
    uint32_t mem_type_index;
    uint64_t mmap_offset;
    void *mapped_ptr;
};

struct vc4_buffer {
    VkDeviceSize size;
    VkBufferUsageFlags usage;
    struct vc4_device_memory *mem;
    VkDeviceSize mem_offset;
};

struct vc4_image {
    VkExtent3D extent;
    VkFormat format;
    VkImageUsageFlags usage;
    struct vc4_device_memory *mem;
    VkDeviceSize mem_offset;
    uint32_t stride;
};

struct vc4_shader_module {
    size_t code_size;
    uint32_t *qpu_code;
};

struct vc4_fence {
    uint64_t seqno;
    bool signaled;
};

struct vc4_semaphore {
    bool signaled;
};

struct vc4_command_pool {
    uint32_t queue_family_index;
};

struct vc4_command_buffer {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
    struct vc4_command_pool *pool;
    struct vc4_device_memory *cl_bo;
    uint8_t *bin_cl;
    uint32_t bin_cl_size;
    uint8_t *render_cl;
    uint32_t render_cl_size;
    uint32_t bo_handles[VC4_MAX_BO_HANDLES];
    uint32_t bo_count;
    struct vc4_buffer *bound_vbo;
    struct vc4_image *color_target;
    uint32_t clear_color[2];
    uint32_t width;
    uint32_t height;
    bool is_recording;
};

struct vc4_surface {
    void *native_window;
    uint32_t width;
    uint32_t height;
};

struct vc4_swapchain {
    struct vc4_device *device;
    struct vc4_surface *surface;
    VkFormat format;
    VkExtent2D extent;
    uint32_t image_count;
    struct vc4_image *images[3];
    uint32_t current_index;
};

/* Cross-module dispatch and helper functions */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion);
PFN_vkVoidFunction vc4_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_wsi_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_mem_res_lookup_proc_addr(const char *name);
PFN_vkVoidFunction vc4_cmd_submit_lookup_proc_addr(const char *name);

int vc4_drm_ioctl(int fd, unsigned long request, void *arg);
VkResult vc4_bo_alloc(struct vc4_device *dev, VkDeviceSize size, uint32_t mem_type, struct vc4_device_memory **out_mem);
void vc4_bo_free(struct vc4_device *dev, struct vc4_device_memory *mem);
void vc4_cmd_add_bo(struct vc4_command_buffer *cmd, uint32_t handle);

#ifdef __cplusplus
}
#endif

#endif /* VC4_ICD_H */
#include <sys/ioctl.h>

/* Missing VC4 DRM IOCTL Command Numbers */
#define DRM_VC4_SUBMIT_CL       0x00
#define DRM_VC4_WAIT_SEQNO      0x01
#define DRM_VC4_WAIT_BO         0x02
#define DRM_VC4_CREATE_BO       0x03
#define DRM_VC4_MMAP_BO         0x04
#define DRM_VC4_CREATE_SHADER_BO 0x05

#define DRM_IOCTL_VC4_SUBMIT_CL        _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_SUBMIT_CL, struct drm_vc4_submit_cl)
#define DRM_IOCTL_VC4_WAIT_SEQNO       _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_SEQNO, struct drm_vc4_wait_seqno)
#define DRM_IOCTL_VC4_WAIT_BO          _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_BO, struct drm_vc4_wait_bo)
#define DRM_IOCTL_VC4_CREATE_BO        _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_BO, struct drm_vc4_create_bo)
#define DRM_IOCTL_VC4_MMAP_BO          _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_MMAP_BO, struct drm_vc4_mmap_bo)
#define DRM_IOCTL_VC4_CREATE_SHADER_BO _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_SHADER_BO, struct drm_vc4_create_shader_bo)

struct drm_vc4_wait_seqno {
    uint64_t seqno;
    uint64_t timeout_ns;
};

struct drm_vc4_wait_bo {
    uint32_t handle;
    uint32_t pad;
    uint64_t timeout_ns;
};

struct drm_vc4_create_shader_bo {
    uint32_t size;
    uint32_t flags;
    uint64_t data;
    uint32_t handle;
    uint32_t pad;
};
#define VC4_MAX_VERTEX_ATTRIBS 8
#define VC4_MAX_COLOR_ATTACHMENTS 1

struct vc4_image_view {
    struct vc4_image * image;
    VkFormat format;
    VkImageSubresourceRange subresource_range;
};

struct vc4_render_pass {
    uint32_t attachment_count;
    VkAttachmentDescription attachments[2]; /* Color + Depth/Stencil */
};

struct vc4_framebuffer {
    struct vc4_render_pass * render_pass;
    uint32_t attachment_count;
    struct vc4_image_view * attachments[2];
    uint32_t width;
    uint32_t height;
};

struct vc4_pipeline_layout {
    uint32_t set_layout_count;
    struct vc4_descriptor_set_layout ** set_layouts;
    uint32_t push_constant_range_count;
};

struct vc4_graphics_pipeline {
    struct vc4_pipeline_layout * layout;
    struct vc4_shader_module * vert_shader;
    struct vc4_shader_module * frag_shader;
    struct vc4_device_memory * shader_bo; /* Compiled QPU binary BO */
    
    /* Vertex input state */
    uint32_t vertex_binding_stride;
    uint32_t vertex_attrib_count;
    VkVertexInputAttributeDescription vertex_attribs[VC4_MAX_VERTEX_ATTRIBS];

    /* Fixed-function raster/blend state */
    VkPrimitiveTopology topology;
    VkViewport viewport;
    VkRect2D scissor;
    bool depth_test_enable;
    bool depth_write_enable;
    VkCompareOp depth_compare_op;
    bool blend_enable;
};
struct vc4_descriptor_set_layout {
    uint32_t binding_count;
    VkDescriptorSetLayoutBinding * bindings;
};

struct vc4_descriptor_pool {
    uint32_t max_sets;
    uint32_t allocated_sets;
};

struct vc4_descriptor_set {
    struct vc4_descriptor_set_layout * layout;
    struct vc4_buffer * bound_ubo;
    VkDeviceSize ubo_offset;
    VkDeviceSize ubo_range;
    struct vc4_image_view * bound_texture;
};
/* Add inside struct vc4_command_buffer */
    uint8_t * shader_rec;
    uint32_t shader_rec_size;
    uint32_t shader_rec_count;
    uint32_t * uniforms;
    uint32_t uniforms_size;

    struct vc4_render_pass * active_render_pass;
    struct vc4_framebuffer * active_framebuffer;
    struct vc4_graphics_pipeline * bound_pipeline;
    struct vc4_descriptor_set * bound_descriptor_set;
    struct vc4_image * depth_target;
    float clear_depth;
    uint8_t clear_stencil;

/* Add to Cross-module dispatch declarations */
PFN_vkVoidFunction vc4_pipeline_lookup_proc_addr(const char * name);

