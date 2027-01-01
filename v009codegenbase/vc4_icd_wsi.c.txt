#include "vc4_icd.h"
#include <stdlib.h>
#include <string.h>

VKAPI_ATTR void VKAPI_CALL vc4_DestroySurfaceKHR(
    VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks *pAllocator) {
    (void)instance; (void)pAllocator;
    free((void *)(uintptr_t)surface);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceSupportKHR(
    VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32 *pSupported) {
    (void)physicalDevice; (void)queueFamilyIndex; (void)surface;
    *pSupported = VK_TRUE;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceCapabilitiesKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *pSurfaceCapabilities) {
    (void)physicalDevice;
    struct vc4_surface *surf = (struct vc4_surface *)(uintptr_t)surface;
    uint32_t w = (surf && surf->width) ? surf->width : 800;
    uint32_t h = (surf && surf->height) ? surf->height : 600;

    memset(pSurfaceCapabilities, 0, sizeof(*pSurfaceCapabilities));
    pSurfaceCapabilities->minImageCount = 2;
    pSurfaceCapabilities->maxImageCount = 3;
    pSurfaceCapabilities->currentExtent = (VkExtent2D){w, h};
    pSurfaceCapabilities->minImageExtent = (VkExtent2D){1, 1};
    pSurfaceCapabilities->maxImageExtent = (VkExtent2D){2048, 2048};
    pSurfaceCapabilities->maxImageArrayLayers = 1;
    pSurfaceCapabilities->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    pSurfaceCapabilities->supportedUsageFlags =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceFormatsKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t *pSurfaceFormatCount, VkSurfaceFormatKHR *pSurfaceFormats) {
    (void)physicalDevice; (void)surface;
    if (!pSurfaceFormats) { *pSurfaceFormatCount = 1; return VK_SUCCESS; }
    if (*pSurfaceFormatCount >= 1) {
        pSurfaceFormats[0].format = VK_FORMAT_B8G8R8A8_UNORM;
        pSurfaceFormats[0].colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        *pSurfaceFormatCount = 1;
        return VK_SUCCESS;
    }
    return VK_INCOMPLETE;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfacePresentModesKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t *pPresentModeCount, VkPresentModeKHR *pPresentModes) {
    (void)physicalDevice; (void)surface;
    if (!pPresentModes) { *pPresentModeCount = 1; return VK_SUCCESS; }
    if (*pPresentModeCount >= 1) {
        pPresentModes[0] = VK_PRESENT_MODE_FIFO_KHR;
        *pPresentModeCount = 1;
        return VK_SUCCESS;
    }
    return VK_INCOMPLETE;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSwapchainKHR(
    VkDevice device, const VkSwapchainCreateInfoKHR *pCreateInfo,
    const VkAllocationCallbacks *pAllocator, VkSwapchainKHR *pSwapchain) {
    (void)pAllocator;
    struct vc4_device *dev = (struct vc4_device *)device;
    struct vc4_swapchain *sc = calloc(1, sizeof(*sc));
    if (!sc) return VK_ERROR_OUT_OF_HOST_MEMORY;

    sc->device = dev;
    sc->surface = (struct vc4_surface *)(uintptr_t)pCreateInfo->surface;
    sc->format = pCreateInfo->imageFormat;
    sc->extent = pCreateInfo->imageExtent;
    sc->image_count = pCreateInfo->minImageCount > 3 ? 3 : pCreateInfo->minImageCount;
    if (sc->image_count < 2) sc->image_count = 2;

    for (uint32_t i = 0; i < sc->image_count; i++) {
        struct vc4_image *img = calloc(1, sizeof(*img));
        img->extent = (VkExtent3D){sc->extent.width, sc->extent.height, 1};
        img->format = sc->format;
        img->usage = pCreateInfo->imageUsage;
        img->stride = sc->extent.width * 4;
        vc4_bo_alloc(dev, (VkDeviceSize)img->stride * sc->extent.height, 0, &img->mem);
        sc->images[i] = img;
    }
    *pSwapchain = (VkSwapchainKHR)(uintptr_t)sc;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL vc4_DestroySwapchainKHR(
    VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks *pAllocator) {
    (void)pAllocator;
    struct vc4_device *dev = (struct vc4_device *)device;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    if (!sc) return;
    for (uint32_t i = 0; i < sc->image_count; i++) {
        if (sc->images[i]) {
            vc4_bo_free(dev, sc->images[i]->mem);
            free(sc->images[i]);
        }
    }
    free(sc);
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_GetSwapchainImagesKHR(
    VkDevice device, VkSwapchainKHR swapchain, uint32_t *pSwapchainImageCount, VkImage *pSwapchainImages) {
    (void)device;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    if (!pSwapchainImages) { *pSwapchainImageCount = sc->image_count; return VK_SUCCESS; }
    uint32_t count = *pSwapchainImageCount < sc->image_count ? *pSwapchainImageCount : sc->image_count;
    for (uint32_t i = 0; i < count; i++) {
        pSwapchainImages[i] = (VkImage)(uintptr_t)sc->images[i];
    }
    *pSwapchainImageCount = count;
    return count < sc->image_count ? VK_INCOMPLETE : VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_AcquireNextImageKHR(
    VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout,
    VkSemaphore semaphore, VkFence fence, uint32_t *pImageIndex) {
    (void)device; (void)timeout;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    *pImageIndex = sc->current_index;
    sc->current_index = (sc->current_index + 1) % sc->image_count;

    if (semaphore != VK_NULL_HANDLE) ((struct vc4_semaphore *)(uintptr_t)semaphore)->signaled = true;
    if (fence != VK_NULL_HANDLE) ((struct vc4_fence *)(uintptr_t)fence)->signaled = true;
    return VK_SUCCESS;
}

VKAPI_ATTR VkResult VKAPI_CALL vc4_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *pPresentInfo) {
    (void)queue; (void)pPresentInfo;
    return VK_SUCCESS;
}

#define RESOLVE_WSI(fn) if (strcmp(name, "vk" #fn) == 0) return (PFN_vkVoidFunction)vc4_##fn

PFN_vkVoidFunction vc4_wsi_lookup_proc_addr(const char *name) {
    RESOLVE_WSI(DestroySurfaceKHR);
    RESOLVE_WSI(GetPhysicalDeviceSurfaceSupportKHR);
    RESOLVE_WSI(GetPhysicalDeviceSurfaceCapabilitiesKHR);
    RESOLVE_WSI(GetPhysicalDeviceSurfaceFormatsKHR);
    RESOLVE_WSI(GetPhysicalDeviceSurfacePresentModesKHR);
    RESOLVE_WSI(CreateSwapchainKHR);
    RESOLVE_WSI(DestroySwapchainKHR);
    RESOLVE_WSI(GetSwapchainImagesKHR);
    RESOLVE_WSI(AcquireNextImageKHR);
    RESOLVE_WSI(QueuePresentKHR);
    return NULL;
}
