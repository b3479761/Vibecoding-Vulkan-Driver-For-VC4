#include "vc4_icd.h"
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>

int vc4_drm_ioctl(int fd, unsigned long request, void *arg) {
    int ret;
    do { ret = ioctl(fd, request, arg); } while (ret == -1 && (errno == EINTR || errno == EAGAIN));
    return ret;
}

static void *vc4_alloc(const VkAllocationCallbacks *alloc, size_t size, size_t align) {
    (void)align;
    if (alloc && alloc->pfnAllocation)
        return alloc->pfnAllocation(alloc->pUserData, size, align, VK_SYSTEM_ALLOCATION_SCOPE_INSTANCE);
    return calloc(1, size);
}

static void vc4_free(const VkAllocationCallbacks *alloc, void *ptr) {
    if (!ptr) return;
    if (alloc && alloc->pfnFree) { alloc->pfnFree(alloc->pUserData, ptr); return; }
    free(ptr);
}

VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion) {
    if (*pSupportedVersion > 5) *pSupportedVersion = 5;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateInstanceVersion(uint32_t *pApiVersion) {
    *pApiVersion = VK_API_VERSION_1_0;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkInstance *pInstance) {
    struct vc4_instance *inst = vc4_alloc(pAllocator, sizeof(*inst), 8);
    if (!inst) return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(inst);
    if (pAllocator) inst->alloc = *pAllocator;
    inst->api_version = (pCreateInfo && pCreateInfo->pApplicationInfo)
        ? pCreateInfo->pApplicationInfo->apiVersion : VK_API_VERSION_1_0;

    struct vc4_physical_device *pdev = vc4_alloc(pAllocator, sizeof(*pdev), 8);
    if (!pdev) { vc4_free(pAllocator, inst); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    set_loader_magic_value(pdev);
    pdev->instance = inst;

    pdev->props.apiVersion = VK_API_VERSION_1_0;
    pdev->props.driverVersion = VK_MAKE_VERSION(0, 2, 1);
    pdev->props.vendorID = 0x14E4;
    pdev->props.deviceID = 0x2708;
    pdev->props.deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    strncpy(pdev->props.deviceName, "Broadcom VideoCore IV (VC4 ICD)", VK_MAX_PHYSICAL_DEVICE_NAME_SIZE - 1);
    pdev->props.limits.maxImageDimension2D = 2048;
    pdev->props.limits.maxUniformBufferRange = 16384;

    pdev->mem_props.memoryTypeCount = 1;
    pdev->mem_props.memoryTypes[0].propertyFlags =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    pdev->mem_props.memoryTypes[0].heapIndex = 0;
    pdev->mem_props.memoryHeapCount = 1;
    pdev->mem_props.memoryHeaps[0].size = 256ULL * 1024ULL * 1024ULL;
    pdev->mem_props.memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;

    inst->phys_dev = pdev;
    *pInstance = (VkInstance)inst;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator) {
    struct vc4_instance *inst = (struct vc4_instance *)instance;
    if (!inst) return;
    vc4_free(pAllocator, inst->phys_dev);
    vc4_free(pAllocator, inst);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumeratePhysicalDevices(
    VkInstance instance, uint32_t *pPhysicalDeviceCount, VkPhysicalDevice *pPhysicalDevices) {
    struct vc4_instance *inst = (struct vc4_instance *)instance;
    if (!pPhysicalDevices) { *pPhysicalDeviceCount = 1; return VK_SUCCESS; }
    if (*pPhysicalDeviceCount < 1) return VK_INCOMPLETE;
    pPhysicalDevices[0] = (VkPhysicalDevice)inst->phys_dev;
    *pPhysicalDeviceCount = 1;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties *pProperties) {
    *pProperties = ((struct vc4_physical_device *)physicalDevice)->props;
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFeatures(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures *pFeatures) {
    (void)physicalDevice; memset(pFeatures, 0, sizeof(*pFeatures));
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties *pFormatProperties) {
    (void)physicalDevice;
    memset(pFormatProperties, 0, sizeof(*pFormatProperties));
    if (format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_R8G8B8A8_UNORM ||
        format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB) {
        pFormatProperties->linearTilingFeatures =
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        pFormatProperties->optimalTilingFeatures =
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        pFormatProperties->bufferFeatures = VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceImageFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties *pImageFormatProperties) {
    (void)physicalDevice; (void)format; (void)type; (void)tiling; (void)usage; (void)flags;
    memset(pImageFormatProperties, 0, sizeof(*pImageFormatProperties));
    pImageFormatProperties->maxExtent = (VkExtent3D){2048, 2048, 1};
    pImageFormatProperties->maxMipLevels = 1;
    pImageFormatProperties->maxArrayLayers = 1;
    pImageFormatProperties->sampleCounts = VK_SAMPLE_COUNT_1_BIT;
    pImageFormatProperties->maxResourceSize = 64ULL * 1024ULL * 1024ULL;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceSparseImageFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples,
    VkImageUsageFlags usage, VkImageTiling tiling, uint32_t *pPropertyCount, VkSparseImageFormatProperties *pProperties) {
    (void)physicalDevice; (void)format; (void)type; (void)samples; (void)usage; (void)tiling; (void)pProperties;
    *pPropertyCount = 0;
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceMemoryProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties *pMemoryProperties) {
    *pMemoryProperties = ((struct vc4_physical_device *)physicalDevice)->mem_props;
}

VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice physicalDevice, uint32_t *pQueueFamilyPropertyCount, VkQueueFamilyProperties *pQueueFamilyProperties) {
    (void)physicalDevice;
    if (!pQueueFamilyProperties) { *pQueueFamilyPropertyCount = 1; return; }
    if (*pQueueFamilyPropertyCount >= 1) {
        memset(&pQueueFamilyProperties[0], 0, sizeof(VkQueueFamilyProperties));
        pQueueFamilyProperties[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT;
        pQueueFamilyProperties[0].queueCount = 1;
        pQueueFamilyProperties[0].timestampValidBits = 32;
        *pQueueFamilyPropertyCount = 1;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDevice(
    VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkDevice *pDevice) {
    (void)pCreateInfo;
    struct vc4_physical_device *pdev = (struct vc4_physical_device *)physicalDevice;
    struct vc4_device *dev = vc4_alloc(pAllocator, sizeof(*dev), 8);
    if (!dev) return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(dev);
    dev->phys_dev = pdev;
    if (pAllocator) dev->alloc = *pAllocator;

    dev->drm_fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
    if (dev->drm_fd < 0) dev->drm_fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (dev->drm_fd < 0) { dev->userland_fallback = true; dev->next_fake_handle = 1; }

    struct vc4_queue *q = vc4_alloc(pAllocator, sizeof(*q), 8);
    if (!q) { if (dev->drm_fd >= 0) close(dev->drm_fd); vc4_free(pAllocator, dev); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    set_loader_magic_value(q);
    q->device = dev;
    dev->queue = q;
    *pDevice = (VkDevice)dev;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroyDevice(VkDevice device, const VkAllocationCallbacks *pAllocator) {
    struct vc4_device *dev = (struct vc4_device *)device;
    if (!dev) return;
    if (dev->drm_fd >= 0) close(dev->drm_fd);
    vc4_free(pAllocator, dev->queue);
    vc4_free(pAllocator, dev);
}

VKAPI_ATTR void VKAPI_CALL vc4_GetDeviceQueue(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue) {
    (void)queueFamilyIndex; (void)queueIndex;
    *pQueue = (VkQueue)((struct vc4_device *)device)->queue;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateInstanceExtensionProperties(
    const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties) {
    (void)pLayerName;
    if (!pProperties) { *pPropertyCount = 1; return VK_SUCCESS; }
    if (*pPropertyCount >= 1) {
        strcpy(pProperties[0].extensionName, "VK_KHR_surface");
        pProperties[0].specVersion = 25;
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }
    return VK_INCOMPLETE;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice, const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties) {
    (void)physicalDevice; (void)pLayerName;
    if (!pProperties) { *pPropertyCount = 1; return VK_SUCCESS; }
    if (*pPropertyCount >= 1) {
        strcpy(pProperties[0].extensionName, "VK_KHR_swapchain");
        pProperties[0].specVersion = 70;
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }
    return VK_INCOMPLETE;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char *pName) {
    (void)device; return vc4_lookup_proc_addr(pName);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char *pName) {
    (void)instance; return vc4_lookup_proc_addr(pName);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName) {
    return vkGetInstanceProcAddr(instance, pName);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName) {
    (void)instance; return vc4_lookup_proc_addr(pName);
}

#define RESOLVE_FN(fn) if (strcmp(name, "vk" #fn) == 0) return (PFN_vkVoidFunction)vc4_##fn

PFN_vkVoidFunction vc4_lookup_proc_addr(const char *name) {
    if (!name) return NULL;
    if (strcmp(name, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (strcmp(name, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    RESOLVE_FN(EnumerateInstanceVersion); RESOLVE_FN(CreateInstance); RESOLVE_FN(DestroyInstance);
    RESOLVE_FN(EnumeratePhysicalDevices); RESOLVE_FN(GetPhysicalDeviceProperties);
    RESOLVE_FN(GetPhysicalDeviceFeatures); RESOLVE_FN(GetPhysicalDeviceFormatProperties);
    RESOLVE_FN(GetPhysicalDeviceImageFormatProperties); RESOLVE_FN(GetPhysicalDeviceSparseImageFormatProperties);
    RESOLVE_FN(GetPhysicalDeviceMemoryProperties); RESOLVE_FN(GetPhysicalDeviceQueueFamilyProperties);
    RESOLVE_FN(CreateDevice); RESOLVE_FN(DestroyDevice); RESOLVE_FN(GetDeviceQueue);
    RESOLVE_FN(EnumerateInstanceExtensionProperties); RESOLVE_FN(EnumerateDeviceExtensionProperties);

    PFN_vkVoidFunction fn = vc4_wsi_lookup_proc_addr(name);
    if (fn) return fn;
    fn = vc4_mem_res_lookup_proc_addr(name);
    if (fn) return fn;
    return vc4_cmd_submit_lookup_proc_addr(name);
}
