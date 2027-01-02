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
