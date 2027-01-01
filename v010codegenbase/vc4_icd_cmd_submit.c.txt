#include "vc4_icd.h"
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

#define DRM_IOCTL_VC4_SUBMIT_CL _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + 0x00, struct drm_vc4_submit_cl)

/* Broadcom VideoCore IV Hardware Control List (BCL / RCL) Packet Opcodes */
#define VC4_PACKET_HALT                                               0
#define VC4_PACKET_FLUSH                                              4
#define VC4_PACKET_START_TILE_BINNING                                 6
#define VC4_PACKET_BRANCH_TO_SUB_LIST                                 17
#define VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER_EXT  25
#define VC4_PACKET_VERTEX_ARRAY_PRIMS                                 33
#define VC4_PACKET_PRIMITIVE_LIST_FORMAT                              56
#define VC4_PACKET_CONFIGURATION_BITS                                 96
#define VC4_PACKET_CLIP_WINDOW                                        102
#define VC4_PACKET_VIEWPORT_OFFSET                                    103
#define VC4_PACKET_TILE_BINNING_MODE_CONFIG                           112
#define VC4_PACKET_TILE_RENDERING_MODE_CONFIG                         113
#define VC4_PACKET_CLEAR_COLORS                                       114
#define VC4_PACKET_TILE_COORDINATES                                   115

static inline void cl_u8(uint8_t *b, uint32_t *o, uint8_t v) { if (*o < VC4_CL_BUFFER_SIZE) b[(*o)++] = v; }
static inline void cl_u16(uint8_t *b, uint32_t *o, uint16_t v) { cl_u8(b, o, v & 0xFF); cl_u8(b, o, v >> 8); }
static inline void cl_u32(uint8_t *b, uint32_t *o, uint32_t v) { cl_u16(b, o, v & 0xFFFF); cl_u16(b, o, v >> 16); }

void vc4_cmd_add_bo(struct vc4_command_buffer *cmd, uint32_t handle) {
    if (!handle) return;
    for (uint32_t i = 0; i < cmd->bo_count; i++) if (cmd->bo_handles[i] == handle) return;
    if (cmd->bo_count < VC4_MAX_BO_HANDLES) cmd->bo_handles[cmd->bo_count++] = handle;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateCommandPool(
    VkDevice device, const VkCommandPoolCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkCommandPool *pCommandPool) {
    (void)device; (void)pAllocator;
    struct vc4_command_pool *pool = calloc(1, sizeof(*pool));
    if (!pool) return VK_ERROR_OUT_OF_HOST_MEMORY;
    pool->queue_family_index = pCreateInfo->queueFamilyIndex;
    *pCommandPool = (VkCommandPool)(uintptr_t)pool;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyCommandPool(
    VkDevice device, VkCommandPool commandPool, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    free((void *)(uintptr_t)commandPool);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateCommandBuffers(
    VkDevice device, const VkCommandBufferAllocateInfo *pAllocateInfo, VkCommandBuffer *pCommandBuffers) {
    struct vc4_device *dev = (struct vc4_device *)device;
    for (uint32_t i = 0; i < pAllocateInfo->commandBufferCount; i++) {
        struct vc4_command_buffer *cmd = calloc(1, sizeof(*cmd));
        if (!cmd) return VK_ERROR_OUT_OF_HOST_MEMORY;
        set_loader_magic_value(cmd);
        cmd->device = dev;
        cmd->pool = (struct vc4_command_pool *)(uintptr_t)pAllocateInfo->commandPool;
        if (vc4_bo_alloc(dev, VC4_CL_BUFFER_SIZE * 2, 0, &cmd->cl_bo) != VK_SUCCESS) {
            free(cmd);
            return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        }
        void *mapped = NULL;
        vkMapMemory(device, (VkDeviceMemory)(uintptr_t)cmd->cl_bo, 0, VC4_CL_BUFFER_SIZE * 2, 0, &mapped);
        cmd->bin_cl = (uint8_t *)mapped;
        cmd->render_cl = (uint8_t *)mapped + VC4_CL_BUFFER_SIZE;
        pCommandBuffers[i] = (VkCommandBuffer)cmd;
    }
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_FreeCommandBuffers(
    VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer *pCommandBuffers) {
    (void)commandPool;
    struct vc4_device *dev = (struct vc4_device *)device;
    for (uint32_t i = 0; i < commandBufferCount; i++) {
        struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)pCommandBuffers[i];
        if (cmd) { vc4_bo_free(dev, cmd->cl_bo); free(cmd); }
    }
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_BeginCommandBuffer(
    VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo *pBeginInfo) {
    (void)pBeginInfo;
    struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)commandBuffer;
    cmd->bin_cl_size = 0;
    cmd->render_cl_size = 0;
    cmd->bo_count = 0;
    cmd->is_recording = true;
    cmd->width = 800;
    cmd->height = 600;
    cmd->clear_color[0] = 0xFF1E1E2E;
    cmd->clear_color[1] = 0xFF1E1E2E;

    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_TILE_BINNING_MODE_CONFIG);
    cl_u32(cmd->bin_cl, &cmd->bin_cl_size, 0);
    cl_u32(cmd->bin_cl, &cmd->bin_cl_size, 0);
    cl_u32(cmd->bin_cl, &cmd->bin_cl_size, 0);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, (uint8_t)((cmd->width + 63) / 64));
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, (uint8_t)((cmd->height + 63) / 64));
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, 0x04);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_START_TILE_BINNING);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_PRIMITIVE_LIST_FORMAT);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, 0x32);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_CmdSetViewport(
    VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport *pViewports) {
    (void)firstViewport;
    struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)commandBuffer;
    if (!viewportCount) return;
    cmd->width = (uint32_t)pViewports[0].width;
    cmd->height = (uint32_t)pViewports[0].height;

    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_CLIP_WINDOW);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)pViewports[0].x);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)pViewports[0].y);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)pViewports[0].width);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)pViewports[0].height);

    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_VIEWPORT_OFFSET);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)((pViewports[0].x + pViewports[0].width * 0.5f) * 16.0f));
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, (uint16_t)((pViewports[0].y + pViewports[0].height * 0.5f) * 16.0f));
}

VKAPI_ATTR void VKAPI_CALL vc4_CmdBindVertexBuffers(
    VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount,
    const VkBuffer *pBuffers, const VkDeviceSize *pOffsets) {
    (void)firstBinding; (void)pOffsets;
    struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)commandBuffer;
    if (bindingCount > 0 && pBuffers[0] != VK_NULL_HANDLE) {
        cmd->bound_vbo = (struct vc4_buffer *)(uintptr_t)pBuffers[0];
        if (cmd->bound_vbo->mem) vc4_cmd_add_bo(cmd, cmd->bound_vbo->mem->bo_handle);
    }
}

VKAPI_ATTR void VKAPI_CALL vc4_CmdDraw(
    VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount,
    uint32_t firstVertex, uint32_t firstInstance) {
    (void)instanceCount; (void)firstInstance;
    struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)commandBuffer;
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_CONFIGURATION_BITS);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, 0x03);
    cl_u16(cmd->bin_cl, &cmd->bin_cl_size, 0x0000);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_VERTEX_ARRAY_PRIMS);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, 4);
    cl_u32(cmd->bin_cl, &cmd->bin_cl_size, vertexCount);
    cl_u32(cmd->bin_cl, &cmd->bin_cl_size, firstVertex);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_EndCommandBuffer(VkCommandBuffer commandBuffer) {
    struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)commandBuffer;
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_FLUSH);
    cl_u8(cmd->bin_cl, &cmd->bin_cl_size, VC4_PACKET_HALT);

    uint32_t tiles_x = (cmd->width + 63) / 64, tiles_y = (cmd->height + 63) / 64;
    cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_CLEAR_COLORS);
    cl_u32(cmd->render_cl, &cmd->render_cl_size, cmd->clear_color[0]);
    cl_u32(cmd->render_cl, &cmd->render_cl_size, cmd->clear_color[1]);
    cl_u32(cmd->render_cl, &cmd->render_cl_size, 0);
    cl_u8(cmd->render_cl, &cmd->render_cl_size, 0);

    cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_TILE_RENDERING_MODE_CONFIG);
    cl_u32(cmd->render_cl, &cmd->render_cl_size, 0);
    cl_u16(cmd->render_cl, &cmd->render_cl_size, (uint16_t)cmd->width);
    cl_u16(cmd->render_cl, &cmd->render_cl_size, (uint16_t)cmd->height);
    cl_u16(cmd->render_cl, &cmd->render_cl_size, 0x0004);

    for (uint32_t y = 0; y < tiles_y; y++) {
        for (uint32_t x = 0; x < tiles_x; x++) {
            cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_TILE_COORDINATES);
            cl_u8(cmd->render_cl, &cmd->render_cl_size, (uint8_t)x);
            cl_u8(cmd->render_cl, &cmd->render_cl_size, (uint8_t)y);
            cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_BRANCH_TO_SUB_LIST);
            cl_u32(cmd->render_cl, &cmd->render_cl_size, 0);
            cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER_EXT);
            cl_u8(cmd->render_cl, &cmd->render_cl_size, (x == tiles_x - 1 && y == tiles_y - 1) ? 0x01 : 0x00);
        }
    }
    cl_u8(cmd->render_cl, &cmd->render_cl_size, VC4_PACKET_HALT);
    cmd->is_recording = false;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueSubmit(
    VkQueue queue, uint32_t submitCount, const VkSubmitInfo *pSubmits, VkFence fence) {
    struct vc4_queue *q = (struct vc4_queue *)queue;
    struct vc4_device *dev = q->device;
    for (uint32_t s = 0; s < submitCount; s++) {
        for (uint32_t c = 0; c < pSubmits[s].commandBufferCount; c++) {
            struct vc4_command_buffer *cmd = (struct vc4_command_buffer *)pSubmits[s].pCommandBuffers[c];
            struct drm_vc4_submit_cl submit = {
                .bin_cl = (uintptr_t)cmd->bin_cl, .bin_cl_size = cmd->bin_cl_size,
                .render_cl = (uintptr_t)cmd->render_cl, .render_cl_size = cmd->render_cl_size,
                .bo_handles = (uintptr_t)cmd->bo_handles, .bo_handle_count = cmd->bo_count,
                .clear_color = { cmd->clear_color[0], cmd->clear_color[1] },
                .width = cmd->width, .height = cmd->height,
                .max_x_tile = (cmd->width + 63) / 64 - 1, .max_y_tile = (cmd->height + 63) / 64 - 1,
                .flags = 0x01
            };
            if (cmd->color_target && cmd->color_target->mem)
                submit.color_write.handle = cmd->color_target->mem->bo_handle;

            if (!dev->userland_fallback && dev->drm_fd >= 0) {
                vc4_drm_ioctl(dev->drm_fd, DRM_IOCTL_VC4_SUBMIT_CL, &submit);
                q->last_seqno = submit.seqno;
            } else {
                q->last_seqno++;
            }
        }
    }
    if (fence != VK_NULL_HANDLE) {
        struct vc4_fence *f = (struct vc4_fence *)(uintptr_t)fence;
        f->seqno = q->last_seqno;
        f->signaled = true;
    }
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateFence(
    VkDevice device, const VkFenceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkFence *pFence) {
    (void)device; (void)pAllocator;
    struct vc4_fence *f = calloc(1, sizeof(*f));
    if (!f) return VK_ERROR_OUT_OF_HOST_MEMORY;
    f->signaled = (pCreateInfo->flags & VK_FENCE_CREATE_SIGNALED_BIT) != 0;
    *pFence = (VkFence)(uintptr_t)f;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator; free((void *)(uintptr_t)fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_WaitForFences(
    VkDevice device, uint32_t fenceCount, const VkFence *pFences, VkBool32 waitAll, uint64_t timeout) {
    (void)device; (void)fenceCount; (void)pFences; (void)waitAll; (void)timeout; return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSemaphore(
    VkDevice device, const VkSemaphoreCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkSemaphore *pSemaphore) {
    (void)device; (void)pCreateInfo; (void)pAllocator;
    struct vc4_semaphore *sem = calloc(1, sizeof(*sem));
    if (!sem) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *pSemaphore = (VkSemaphore)(uintptr_t)sem;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroySemaphore(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator; free((void *)(uintptr_t)semaphore);
}

#define RESOLVE_CMD(fn) if (strcmp(name, "vk" #fn) == 0) return (PFN_vkVoidFunction)vc4_##fn

PFN_vkVoidFunction vc4_cmd_submit_lookup_proc_addr(const char *name) {
    RESOLVE_CMD(CreateCommandPool); RESOLVE_CMD(DestroyCommandPool);
    RESOLVE_CMD(AllocateCommandBuffers); RESOLVE_CMD(FreeCommandBuffers);
    RESOLVE_CMD(BeginCommandBuffer); RESOLVE_CMD(CmdSetViewport);
    RESOLVE_CMD(CmdBindVertexBuffers); RESOLVE_CMD(CmdDraw);
    RESOLVE_CMD(EndCommandBuffer); RESOLVE_CMD(QueueSubmit);
    RESOLVE_CMD(CreateFence); RESOLVE_CMD(DestroyFence); RESOLVE_CMD(WaitForFences);
    RESOLVE_CMD(CreateSemaphore); RESOLVE_CMD(DestroySemaphore);
    return NULL;
}
