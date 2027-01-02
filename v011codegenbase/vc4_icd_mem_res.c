#include "vc4_icd.h"
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#define DRM_IOCTL_VC4_CREATE_BO _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + 0x03, struct drm_vc4_create_bo)
#define DRM_IOCTL_VC4_MMAP_BO   _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + 0x04, struct drm_vc4_mmap_bo)
#define DRM_IOCTL_GEM_CLOSE     _IOW (VC4_DRM_IOCTL_BASE, 0x09, struct drm_gem_close)

VkResult vc4_bo_alloc(struct vc4_device *dev, VkDeviceSize size, uint32_t mem_type, struct vc4_device_memory **out_mem) {
    struct vc4_device_memory *mem = calloc(1, sizeof(*mem));
    if (!mem) return VK_ERROR_OUT_OF_HOST_MEMORY;
    mem->size = (size + 4095) & ~4095ULL;
    if (mem->size == 0) mem->size = 4096;
    mem->mem_type_index = mem_type;

    if (!dev->userland_fallback && dev->drm_fd >= 0) {
        struct drm_vc4_create_bo create_req = { .size = (uint32_t)mem->size, .flags = 0 };
        if (vc4_drm_ioctl(dev->drm_fd, DRM_IOCTL_VC4_CREATE_BO, &create_req) != 0) {
            free(mem);
            return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        }
        mem->bo_handle = create_req.handle;

        struct drm_vc4_mmap_bo mmap_req = { .handle = mem->bo_handle, .flags = 0 };
        if (vc4_drm_ioctl(dev->drm_fd, DRM_IOCTL_VC4_MMAP_BO, &mmap_req) == 0) {
            mem->mmap_offset = mmap_req.offset;
        }
    } else {
        mem->bo_handle = dev->next_fake_handle++;
        mem->mapped_ptr = calloc(1, mem->size);
        if (!mem->mapped_ptr) {
            free(mem);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    *out_mem = mem;
    return VK_SUCCESS;
}

void vc4_bo_free(struct vc4_device *dev, struct vc4_device_memory *mem) {
    if (!mem) return;
    if (!dev->userland_fallback && dev->drm_fd >= 0 && mem->bo_handle != 0) {
        if (mem->mapped_ptr) munmap(mem->mapped_ptr, mem->size);
        struct drm_gem_close close_req = { .handle = mem->bo_handle };
        vc4_drm_ioctl(dev->drm_fd, DRM_IOCTL_GEM_CLOSE, &close_req);
    } else {
        free(mem->mapped_ptr);
    }
    free(mem);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateMemory(
    VkDevice device, const VkMemoryAllocateInfo *pAllocateInfo,
    const VkAllocationCallbacks *pAllocator, VkDeviceMemory *pMemory) {
    (void)pAllocator;
    struct vc4_device_memory *mem = NULL;
    VkResult res = vc4_bo_alloc((struct vc4_device *)device, pAllocateInfo->allocationSize,
                                pAllocateInfo->memoryTypeIndex, &mem);
    if (res == VK_SUCCESS) *pMemory = (VkDeviceMemory)(uintptr_t)mem;
    return res;
}

VKAPI_ATTR void VKAPI_CALL vc4_FreeMemory(
    VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks *pAllocator) {
    (void)pAllocator;
    vc4_bo_free((struct vc4_device *)device, (struct vc4_device_memory *)(uintptr_t)memory);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_MapMemory(
    VkDevice device, VkDeviceMemory memory, VkDeviceSize offset,
    VkDeviceSize size, VkMemoryMapFlags flags, void **ppData) {
    (void)size; (void)flags;
    struct vc4_device *dev = (struct vc4_device *)device;
    struct vc4_device_memory *mem = (struct vc4_device_memory *)(uintptr_t)memory;

    if (!mem->mapped_ptr && !dev->userland_fallback && dev->drm_fd >= 0) {
        mem->mapped_ptr = mmap(NULL, mem->size, PROT_READ | PROT_WRITE, MAP_SHARED,
                               dev->drm_fd, (off_t)mem->mmap_offset);
        if (mem->mapped_ptr == MAP_FAILED) {
            mem->mapped_ptr = NULL;
            return VK_ERROR_MEMORY_MAP_FAILED;
        }
    }
    *ppData = (uint8_t *)mem->mapped_ptr + offset;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_UnmapMemory(VkDevice device, VkDeviceMemory memory) {
    (void)device; (void)memory;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateBuffer(
    VkDevice device, const VkBufferCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkBuffer *pBuffer) {
    (void)device; (void)pAllocator;
    struct vc4_buffer *buf = calloc(1, sizeof(*buf));
    if (!buf) return VK_ERROR_OUT_OF_HOST_MEMORY;
    buf->size = pCreateInfo->size;
    buf->usage = pCreateInfo->usage;
    *pBuffer = (VkBuffer)(uintptr_t)buf;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyBuffer(
    VkDevice device, VkBuffer buffer, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    free((void *)(uintptr_t)buffer);
}

VKAPI_ATTR void VKAPI_CALL vc4_GetBufferMemoryRequirements(
    VkDevice device, VkBuffer buffer, VkMemoryRequirements *pMemoryRequirements) {
    (void)device;
    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    pMemoryRequirements->size = (buf->size + 4095) & ~4095ULL;
    pMemoryRequirements->alignment = 4096;
    pMemoryRequirements->memoryTypeBits = 0x1;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_BindBufferMemory(
    VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    (void)device;
    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    buf->mem = (struct vc4_device_memory *)(uintptr_t)memory;
    buf->mem_offset = memoryOffset;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateImage(
    VkDevice device, const VkImageCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkImage *pImage) {
    (void)device; (void)pAllocator;
    struct vc4_image *img = calloc(1, sizeof(*img));
    if (!img) return VK_ERROR_OUT_OF_HOST_MEMORY;
    img->extent = pCreateInfo->extent;
    img->format = pCreateInfo->format;
    img->usage = pCreateInfo->usage;
    img->stride = pCreateInfo->extent.width * 4;
    *pImage = (VkImage)(uintptr_t)img;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyImage(
    VkDevice device, VkImage image, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    free((void *)(uintptr_t)image);
}

VKAPI_ATTR void VKAPI_CALL vc4_GetImageMemoryRequirements(
    VkDevice device, VkImage image, VkMemoryRequirements *pMemoryRequirements) {
    (void)device;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    VkDeviceSize raw = (VkDeviceSize)img->stride * img->extent.height;
    pMemoryRequirements->size = (raw + 4095) & ~4095ULL;
    pMemoryRequirements->alignment = 4096;
    pMemoryRequirements->memoryTypeBits = 0x1;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_BindImageMemory(
    VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    (void)device;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    img->mem = (struct vc4_device_memory *)(uintptr_t)memory;
    img->mem_offset = memoryOffset;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateShaderModule(
    VkDevice device, const VkShaderModuleCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkShaderModule *pShaderModule) {
    (void)device; (void)pAllocator;
    struct vc4_shader_module *sm = calloc(1, sizeof(*sm));
    if (!sm) return VK_ERROR_OUT_OF_HOST_MEMORY;
    sm->code_size = pCreateInfo->codeSize;
    sm->qpu_code = malloc(sm->code_size);
    if (sm->qpu_code && pCreateInfo->pCode) memcpy(sm->qpu_code, pCreateInfo->pCode, sm->code_size);
    *pShaderModule = (VkShaderModule)(uintptr_t)sm;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyShaderModule(
    VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    struct vc4_shader_module *sm = (struct vc4_shader_module *)(uintptr_t)shaderModule;
    if (sm) { free(sm->qpu_code); free(sm); }
}

#define RESOLVE_MEM(fn) if (strcmp(name, "vk" #fn) == 0) return (PFN_vkVoidFunction)vc4_##fn

PFN_vkVoidFunction vc4_mem_res_lookup_proc_addr(const char *name) {
    RESOLVE_MEM(AllocateMemory);
    RESOLVE_MEM(FreeMemory);
    RESOLVE_MEM(MapMemory);
    RESOLVE_MEM(UnmapMemory);
    RESOLVE_MEM(CreateBuffer);
    RESOLVE_MEM(DestroyBuffer);
    RESOLVE_MEM(GetBufferMemoryRequirements);
    RESOLVE_MEM(BindBufferMemory);
    RESOLVE_MEM(CreateImage);
    RESOLVE_MEM(DestroyImage);
    RESOLVE_MEM(GetImageMemoryRequirements);
    RESOLVE_MEM(BindImageMemory);
    RESOLVE_MEM(CreateShaderModule);
    RESOLVE_MEM(DestroyShaderModule);
    return NULL;
}
