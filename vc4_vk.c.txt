#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#include <drm/drm.h>
#include <drm/vc4_drm.h>

#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

/* VC4 Hardware Packet Opcodes */
#define VC4_PACKET_HALT                       0
#define VC4_PACKET_NOP                        1
#define VC4_PACKET_FLUSH                      4
#define VC4_PACKET_FLUSH_ALL                  5
#define VC4_PACKET_START_TILE_BINNING         6
#define VC4_PACKET_INCREMENT_SEMAPHORE        7
#define VC4_PACKET_TILE_BINNING_MODE_CONFIG   112
#define VC4_PACKET_TILE_RENDERING_MODE_CONFIG 113
#define VC4_PACKET_CLEAR_COLORS               114
#define VC4_PACKET_TILE_COORDINATES           115
#define VC4_PACKET_STORE_MULTI_SAMPLE         24

struct vc4_instance {
    VK_LOADER_DATA loader_data;
};

struct vc4_physical_device {
    VK_LOADER_DATA loader_data;
    struct vc4_instance *instance;
    int drm_fd;
};

struct vc4_device {
    VK_LOADER_DATA loader_data;
    struct vc4_physical_device *pdev;
    VkQueue queue;
};

struct vc4_queue {
    VK_LOADER_DATA loader_data;
    struct vc4_device *dev;
};

struct vc4_bo {
    uint32_t handle;
    uint32_t size;
    void *map;
};

static int open_vc4_drm(void) {
    const char *nodes[] = { "/dev/dri/renderD128", "/dev/dri/card0", "/dev/dri/card1" };
    for (int i = 0; i < 3; i++) {
        int fd = open(nodes[i], O_RDWR | O_CLOEXEC);
        if (fd >= 0) return fd;
    }
    return -1;
}

static int vc4_bo_create(int fd, uint32_t size, struct vc4_bo *bo) {
    struct drm_vc4_create_bo create = { .size = size, .flags = 0 };
    if (ioctl(fd, DRM_IOCTL_VC4_CREATE_BO, &create) < 0) return -1;

    struct drm_vc4_mmap_bo mmap_bo = { .handle = create.handle };
    if (ioctl(fd, DRM_IOCTL_VC4_MMAP_BO, &mmap_bo) < 0) return -1;

    void *ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mmap_bo.offset);
    if (ptr == MAP_FAILED) return -1;

    bo->handle = create.handle;
    bo->size = size;
    bo->map = ptr;
    return 0;
}

static void vc4_bo_destroy(int fd, struct vc4_bo *bo) {
    if (bo->map) munmap(bo->map, bo->size);
    struct drm_gem_close close_args = { .handle = bo->handle };
    ioctl(fd, DRM_IOCTL_GEM_CLOSE, &close_args);
}

/* --- Vulkan Entrypoints --- */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkInstance *pInstance)
{
    (void)pCreateInfo;
    (void)pAllocator;
    struct vc4_instance *inst = calloc(1, sizeof(*inst));
    if (!inst) return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(inst);
    *pInstance = (VkInstance)inst;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyInstance(
    VkInstance instance, const VkAllocationCallbacks *pAllocator)
{
    (void)pAllocator;
    free(instance);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumeratePhysicalDevices(
    VkInstance instance, uint32_t *pPhysicalDeviceCount, VkPhysicalDevice *pPhysicalDevices)
{
    struct vc4_instance *inst = (struct vc4_instance *)instance;
    if (!pPhysicalDevices) {
        *pPhysicalDeviceCount = 1;
        return VK_SUCCESS;
    }
    if (*pPhysicalDeviceCount < 1) return VK_INCOMPLETE;

    struct vc4_physical_device *pdev = calloc(1, sizeof(*pdev));
    set_loader_magic_value(pdev);
    pdev->instance = inst;
    pdev->drm_fd = open_vc4_drm();

    pPhysicalDevices[0] = (VkPhysicalDevice)pdev;
    *pPhysicalDeviceCount = 1;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties *pProperties)
{
    (void)physicalDevice;
    memset(pProperties, 0, sizeof(*pProperties));
    pProperties->apiVersion = VK_API_VERSION_1_0;
    pProperties->driverVersion = 1;
    pProperties->vendorID = 0x14E4; /* Broadcom */
    pProperties->deviceID = 0x2708; /* BCM2835 / VC4 */
    pProperties->deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    strcpy(pProperties->deviceName, "Broadcom VideoCore IV (Vibecoded)");
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFeatures(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures *pFeatures)
{
    (void)physicalDevice;
    memset(pFeatures, 0, sizeof(*pFeatures));
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceMemoryProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties *pMemProps)
{
    (void)physicalDevice;
    memset(pMemProps, 0, sizeof(*pMemProps));
    pMemProps->memoryTypeCount = 1;
    pMemProps->memoryTypes[0].propertyFlags =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    pMemProps->memoryTypes[0].heapIndex = 0;

    pMemProps->memoryHeapCount = 1;
    pMemProps->memoryHeaps[0].size = 256 * 1024 * 1024;
    pMemProps->memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice physicalDevice, uint32_t *pCount, VkQueueFamilyProperties *pProps)
{
    (void)physicalDevice;
    if (!pProps) {
        *pCount = 1;
        return;
    }
    if (*pCount < 1) return;
    memset(pProps, 0, sizeof(*pProps));
    pProps[0].queueFlags = VK_QUEUE_GRAPHICS_BIT;
    pProps[0].queueCount = 1;
    pProps[0].timestampValidBits = 0;
    *pCount = 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDevice *pDevice)
{
    (void)pCreateInfo;
    (void)pAllocator;
    struct vc4_physical_device *pdev = (struct vc4_physical_device *)physicalDevice;
    struct vc4_device *dev = calloc(1, sizeof(*dev));
    struct vc4_queue *q = calloc(1, sizeof(*q));

    set_loader_magic_value(dev);
    set_loader_magic_value(q);

    dev->pdev = pdev;
    q->dev = dev;
    dev->queue = (VkQueue)q;

    *pDevice = (VkDevice)dev;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyDevice(
    VkDevice device, const VkAllocationCallbacks *pAllocator)
{
    (void)pAllocator;
    struct vc4_device *dev = (struct vc4_device *)device;
    if (dev) free(dev->queue);
    free(dev);
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetDeviceQueue(
    VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue)
{
    (void)queueFamilyIndex;
    (void)queueIndex;
    struct vc4_device *dev = (struct vc4_device *)device;
    *pQueue = dev->queue;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueSubmit(
    VkQueue queue, uint32_t submitCount, const VkSubmitInfo *pSubmits, VkFence fence)
{
    (void)submitCount;
    (void)pSubmits;
    (void)fence;
    struct vc4_queue *q = (struct vc4_queue *)queue;
    int fd = q->dev->pdev->drm_fd;
    if (fd < 0) return VK_ERROR_DEVICE_LOST;

    /* Allocate 4KB Binner Command List BO and 1MB Render Target BO (640x480 RGBA8) */
    struct vc4_bo bcl_bo = {0}, rt_bo = {0};
    if (vc4_bo_create(fd, 4096, &bcl_bo) < 0) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (vc4_bo_create(fd, 640 * 480 * 4, &rt_bo) < 0) {
        vc4_bo_destroy(fd, &bcl_bo);
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    }

    /* Record minimal VC4 Binner Control List (10x8 tiles = 640x512) */
    uint8_t *cl = (uint8_t *)bcl_bo.map;
    uint32_t offset = 0;

    cl[offset++] = VC4_PACKET_TILE_BINNING_MODE_CONFIG;
    *(uint32_t *)(cl + offset) = 0; offset += 4; /* Tile alloc addr (kernel patches) */
    *(uint32_t *)(cl + offset) = 0; offset += 4; /* Tile alloc size (kernel patches) */
    *(uint32_t *)(cl + offset) = 0; offset += 4; /* Tile state addr (kernel patches) */
    cl[offset++] = 10; /* Width in 64px tiles (640px) */
    cl[offset++] = 8;  /* Height in 64px tiles (512px) */
    cl[offset++] = (1 << 2); /* Auto-initialize tile state data array */

    cl[offset++] = VC4_PACKET_START_TILE_BINNING;
    cl[offset++] = VC4_PACKET_INCREMENT_SEMAPHORE;
    cl[offset++] = VC4_PACKET_FLUSH;

    uint32_t bo_handles[2] = { bcl_bo.handle, rt_bo.handle };

    struct drm_vc4_submit_cl submit = {
        .bin_cl = (uintptr_t)bcl_bo.map,
        .bin_cl_size = offset,
        .bo_handles = (uintptr_t)bo_handles,
        .bo_handle_count = 2,
        .width = 640,
        .height = 480,
        .max_x_tile = 9,
        .max_y_tile = 7,
        .color_write = {
            .hindex = 1, /* rt_bo */
            .bits = 0,   /* RGBA8888 linear */
        },
        .clear_color = { 0xFF0000FF, 0xFF0000FF }, /* Solid Red */
        .flags = DRM_VC4_SUBMIT_CL_USE_CLEAR_COLOR,
    };

    int ret = ioctl(fd, DRM_IOCTL_VC4_SUBMIT_CL, &submit);

    vc4_bo_destroy(fd, &rt_bo);
    vc4_bo_destroy(fd, &bcl_bo);

    return (ret < 0) ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueWaitIdle(VkQueue queue) {
    (void)queue;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_DeviceWaitIdle(VkDevice device) {
    (void)device;
    return VK_SUCCESS;
}

/* --- ICD Dispatch Table --- */

#define GET_PROC(name) if (strcmp(pName, "vk" #name) == 0) return (PFN_vkVoidFunction)vc4_##name

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(
    VkInstance instance, const char *pName)
{
    (void)instance;
    GET_PROC(CreateInstance);
    GET_PROC(DestroyInstance);
    GET_PROC(EnumeratePhysicalDevices);
    GET_PROC(GetPhysicalDeviceProperties);
    GET_PROC(GetPhysicalDeviceFeatures);
    GET_PROC(GetPhysicalDeviceMemoryProperties);
    GET_PROC(GetPhysicalDeviceQueueFamilyProperties);
    GET_PROC(CreateDevice);
    GET_PROC(DestroyDevice);
    GET_PROC(GetDeviceQueue);
    GET_PROC(QueueSubmit);
    GET_PROC(QueueWaitIdle);
    GET_PROC(DeviceWaitIdle);
    return NULL;
}

VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(
    uint32_t *pSupportedVersion)
{
    if (*pSupportedVersion > 5) {
        *pSupportedVersion = 5;
    }
    return VK_SUCCESS;
}
