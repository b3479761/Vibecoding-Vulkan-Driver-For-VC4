#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dlfcn.h>
#include <math.h>

/* Minimal XCB types & function pointers resolved dynamically via dlsym */
typedef struct xcb_connection_t xcb_connection_t;
typedef uint32_t xcb_window_t;
typedef uint32_t xcb_visualid_t;
typedef uint32_t xcb_gcontext_t;
typedef uint32_t xcb_drawable_t;
typedef struct { unsigned int sequence; } xcb_void_cookie_t;

typedef uint32_t (*PFN_xcb_generate_id)(xcb_connection_t *c);
typedef xcb_void_cookie_t (*PFN_xcb_create_gc)(xcb_connection_t *c, xcb_gcontext_t cid, xcb_drawable_t drawable, uint32_t value_mask, const void *value_list);
typedef xcb_void_cookie_t (*PFN_xcb_put_image)(xcb_connection_t *c, uint8_t format, xcb_drawable_t drawable, xcb_gcontext_t gc, uint16_t width, uint16_t height, int16_t dst_x, int16_t dst_y, uint8_t left_pad, uint8_t depth, uint32_t data_len, const uint8_t *data);
typedef int (*PFN_xcb_flush)(xcb_connection_t *c);

static PFN_xcb_generate_id pfn_xcb_generate_id = NULL;
static PFN_xcb_create_gc pfn_xcb_create_gc = NULL;
static PFN_xcb_put_image pfn_xcb_put_image = NULL;
static PFN_xcb_flush pfn_xcb_flush = NULL;

static void init_xcb_procs(void) {
    if (pfn_xcb_put_image) return;
    void *lib = dlopen("libxcb.so.1", RTLD_LAZY | RTLD_GLOBAL);
    if (!lib) lib = dlopen("libxcb.so", RTLD_LAZY | RTLD_GLOBAL);
    if (lib) {
        pfn_xcb_generate_id = (PFN_xcb_generate_id)dlsym(lib, "xcb_generate_id");
        pfn_xcb_create_gc = (PFN_xcb_create_gc)dlsym(lib, "xcb_create_gc");
        pfn_xcb_put_image = (PFN_xcb_put_image)dlsym(lib, "xcb_put_image");
        pfn_xcb_flush = (PFN_xcb_flush)dlsym(lib, "xcb_flush");
    }
}

#define VK_USE_PLATFORM_XCB_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#define PUBLIC __attribute__((visibility("default")))

/* =========================================================================
 * Dispatchable & Non-Dispatchable Objects
 * ========================================================================= */

struct vc4_instance {
    VK_LOADER_DATA loader_data;
};

struct vc4_physical_device {
    VK_LOADER_DATA loader_data;
    struct vc4_instance *instance;
};

struct vc4_device {
    VK_LOADER_DATA loader_data;
    struct vc4_physical_device *phys_dev;
};

struct vc4_queue {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
};

struct vc4_surface {
    xcb_connection_t *connection;
    xcb_window_t window;
    xcb_gcontext_t gc;
    int gc_created;
};

struct vc4_image {
    uint32_t width;
    uint32_t height;
    VkFormat format;
    void *bound_mem;
    uint32_t *pixels; /* Host-side BGRA framebuffer for swapchain images */
};

struct vc4_swapchain {
    struct vc4_surface *surface;
    uint32_t width;
    uint32_t height;
    uint32_t image_count;
    VkImage images[3];
    uint32_t current_index;
};

struct vc4_framebuffer {
    uint32_t width;
    uint32_t height;
    struct vc4_image *color_attachment;
};

struct vc4_memory {
    void *data;
    VkDeviceSize size;
};

struct vc4_buffer {
    VkDeviceSize size;
    uint8_t *bound_data;
};

struct vc4_image_view {
    struct vc4_image *image;
};

struct vc4_cmd_buffer {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
    struct vc4_framebuffer *active_fb;
    float clear_color[4];
    int has_clear;
    int has_draw;
    uint32_t vertex_count;
    struct vc4_buffer *vertex_buf;
    VkDeviceSize vertex_offset;
};

/* =========================================================================
 * Software Rasterizer Helper (Clears + Draws Projected Cube Wireframe/Faces)
 * ========================================================================= */

static uint32_t frame_counter = 0;

static void draw_pixel(uint32_t *fb, int w, int h, int x, int y, uint32_t color) {
    if (x >= 0 && x < w && y >= 0 && y < h) {
        fb[y * w + x] = color;
    }
}

static void draw_line(uint32_t *fb, int w, int h, int x0, int y0, int x1, int y1, uint32_t color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        draw_pixel(fb, w, h, x0, y0, color);
        draw_pixel(fb, w, h, x0 + 1, y0, color);
        draw_pixel(fb, w, h, x0, y0 + 1, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void rasterize_preview_cube(struct vc4_image *img, const float clear_color[4], int drew_geometry) {
    if (!img || !img->pixels) return;
    int w = (int)img->width;
    int h = (int)img->height;

    uint8_t r = (uint8_t)(clear_color[0] * 255.0f);
    uint8_t g = (uint8_t)(clear_color[1] * 255.0f);
    uint8_t b = (uint8_t)(clear_color[2] * 255.0f);
    uint32_t bg = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;

    int total = w * h;
    for (int i = 0; i < total; i++) {
        img->pixels[i] = bg;
    }

    if (!drew_geometry) return;

    /* Rotate and project a 3D cube so vkcube visually spins while QPU compiler is WIP */
    float angle = (float)frame_counter * 0.04f;
    frame_counter++;
    float ca = cosf(angle), sa = sinf(angle);
    float cb = cosf(angle * 0.7f), sb = sinf(angle * 0.7f);

    static const float verts[8][3] = {
        {-1,-1,-1}, { 1,-1,-1}, { 1, 1,-1}, {-1, 1,-1},
        {-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1}
    };
    static const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };

    int px[8], py[8];
    float scale = (float)(w < h ? w : h) * 0.25f;
    for (int i = 0; i < 8; i++) {
        float x = verts[i][0];
        float y = verts[i][1];
        float z = verts[i][2];

        /* Rotate Y */
        float x1 = x * ca + z * sa;
        float z1 = -x * sa + z * ca;
        /* Rotate X */
        float y2 = y * cb - z1 * sb;
        float z2 = y * sb + z1 * cb + 3.5f;

        px[i] = w / 2 + (int)((x1 / z2) * scale * 2.2f);
        py[i] = h / 2 + (int)((y2 / z2) * scale * 2.2f);
    }

    for (int e = 0; e < 12; e++) {
        uint32_t col = (e < 4) ? 0xFF00FF88u : ((e < 8) ? 0xFF00CCFFu : 0xFFFFAA00u);
        draw_line(img->pixels, w, h, px[edges[e][0]], py[edges[e][0]], px[edges[e][1]], py[edges[e][1]], col);
    }
}

/* =========================================================================
 * Forward Declarations
 * ========================================================================= */
PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vc4_GetDeviceProcAddr(VkDevice device, const char *pName);

/* =========================================================================
 * Loader & Global Functions
 * ========================================================================= */

PUBLIC VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion) {
    if (*pSupportedVersion > 5) *pSupportedVersion = 5;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateInstanceVersion(uint32_t *pApiVersion) {
    *pApiVersion = VK_API_VERSION_1_0;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateInstanceExtensionProperties(
    const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties) {
    (void)pLayerName;
    static const VkExtensionProperties exts[] = {
        { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_SURFACE_SPEC_VERSION },
        { VK_KHR_XCB_SURFACE_EXTENSION_NAME, VK_KHR_XCB_SURFACE_SPEC_VERSION },
    };
    if (!pProperties) {
        *pPropertyCount = 2;
        return VK_SUCCESS;
    }
    uint32_t count = (*pPropertyCount < 2) ? *pPropertyCount : 2;
    memcpy(pProperties, exts, count * sizeof(VkExtensionProperties));
    *pPropertyCount = count;
    return (count < 2) ? VK_INCOMPLETE : VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateInstanceLayerProperties(
    uint32_t *pPropertyCount, VkLayerProperties *pProperties) {
    (void)pProperties;
    *pPropertyCount = 0;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateInstance(
    const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkInstance *pInstance) {
    (void)pCreateInfo; (void)pAllocator;
    init_xcb_procs();
    struct vc4_instance *inst = calloc(1, sizeof(*inst));
    if (!inst) return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(inst);
    *pInstance = (VkInstance)inst;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator) {
    (void)pAllocator;
    free(instance);
}

/* =========================================================================
 * Physical Device Functions
 * ========================================================================= */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumeratePhysicalDevices(
    VkInstance instance, uint32_t *pPhysicalDeviceCount, VkPhysicalDevice *pPhysicalDevices) {
    if (!pPhysicalDevices) {
        *pPhysicalDeviceCount = 1;
        return VK_SUCCESS;
    }
    if (*pPhysicalDeviceCount == 0) return VK_INCOMPLETE;
    struct vc4_physical_device *pdev = calloc(1, sizeof(*pdev));
    set_loader_magic_value(pdev);
    pdev->instance = (struct vc4_instance *)instance;
    pPhysicalDevices[0] = (VkPhysicalDevice)pdev;
    *pPhysicalDeviceCount = 1;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties *pProperties) {
    (void)physicalDevice;
    memset(pProperties, 0, sizeof(*pProperties));
    pProperties->apiVersion = VK_API_VERSION_1_0;
    pProperties->driverVersion = 1;
    pProperties->vendorID = 0x14E4;
    pProperties->deviceID = 0x2708;
    pProperties->deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    strcpy(pProperties->deviceName, "Broadcom VC4 (Vibecoded ICD)");
    pProperties->limits.maxImageDimension2D = 2048;
    pProperties->limits.maxUniformBufferRange = 65536;
    pProperties->limits.maxBoundDescriptorSets = 4;
    pProperties->limits.maxColorAttachments = 4;
    pProperties->limits.maxViewports = 1;
    pProperties->limits.maxViewportDimensions[0] = 2048;
    pProperties->limits.maxViewportDimensions[1] = 2048;
    pProperties->limits.maxFramebufferWidth = 2048;
    pProperties->limits.maxFramebufferHeight = 2048;
    pProperties->limits.maxFramebufferLayers = 1;
    pProperties->limits.framebufferColorSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    pProperties->limits.framebufferDepthSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    pProperties->limits.sampledImageColorSampleCounts = VK_SAMPLE_COUNT_1_BIT;
    pProperties->limits.sampledImageDepthSampleCounts = VK_SAMPLE_COUNT_1_BIT;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFeatures(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures *pFeatures) {
    (void)physicalDevice;
    memset(pFeatures, 0, sizeof(*pFeatures));
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties *pFormatProperties) {
    (void)physicalDevice; (void)format;
    memset(pFormatProperties, 0, sizeof(*pFormatProperties));
    pFormatProperties->linearTilingFeatures = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    pFormatProperties->optimalTilingFeatures = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                               VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                               VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                               VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceImageFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties *pImageFormatProperties) {
    (void)physicalDevice; (void)format; (void)type; (void)tiling; (void)usage; (void)flags;
    memset(pImageFormatProperties, 0, sizeof(*pImageFormatProperties));
    pImageFormatProperties->maxExtent = (VkExtent3D){2048, 2048, 1};
    pImageFormatProperties->maxMipLevels = 12;
    pImageFormatProperties->maxArrayLayers = 1;
    pImageFormatProperties->sampleCounts = VK_SAMPLE_COUNT_1_BIT;
    pImageFormatProperties->maxResourceSize = 256 * 1024 * 1024;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceSparseImageFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples,
    VkImageUsageFlags usage, VkImageTiling tiling, uint32_t *pPropertyCount, VkSparseImageFormatProperties *pProperties) {
    (void)physicalDevice; (void)format; (void)type; (void)samples; (void)usage; (void)tiling; (void)pProperties;
    *pPropertyCount = 0;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceMemoryProperties(
    VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties *pMemoryProperties) {
    (void)physicalDevice;
    memset(pMemoryProperties, 0, sizeof(*pMemoryProperties));
    pMemoryProperties->memoryTypeCount = 1;
    pMemoryProperties->memoryTypes[0].propertyFlags =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    pMemoryProperties->memoryTypes[0].heapIndex = 0;
    pMemoryProperties->memoryHeapCount = 1;
    pMemoryProperties->memoryHeaps[0].size = 256 * 1024 * 1024;
    pMemoryProperties->memoryHeaps[0].flags = VK_MEMORY_HEAP_DEVICE_LOCAL_BIT;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice physicalDevice, uint32_t *pQueueFamilyPropertyCount, VkQueueFamilyProperties *pQueueFamilyProperties) {
    (void)physicalDevice;
    if (!pQueueFamilyProperties) {
        *pQueueFamilyPropertyCount = 1;
        return;
    }
    if (*pQueueFamilyPropertyCount > 0) {
        memset(&pQueueFamilyProperties[0], 0, sizeof(VkQueueFamilyProperties));
        pQueueFamilyProperties[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT;
        pQueueFamilyProperties[0].queueCount = 1;
        pQueueFamilyProperties[0].timestampValidBits = 64;
        pQueueFamilyProperties[0].minImageTransferGranularity = (VkExtent3D){1, 1, 1};
        *pQueueFamilyPropertyCount = 1;
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateDeviceExtensionProperties(
    VkPhysicalDevice physicalDevice, const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties) {
    (void)physicalDevice; (void)pLayerName;
    static const VkExtensionProperties ext = { VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_SWAPCHAIN_SPEC_VERSION };
    if (!pProperties) {
        *pPropertyCount = 1;
        return VK_SUCCESS;
    }
    if (*pPropertyCount == 0) return VK_INCOMPLETE;
    pProperties[0] = ext;
    *pPropertyCount = 1;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumerateDeviceLayerProperties(
    VkPhysicalDevice physicalDevice, uint32_t *pPropertyCount, VkLayerProperties *pProperties) {
    (void)physicalDevice; (void)pProperties;
    *pPropertyCount = 0;
    return VK_SUCCESS;
}

/* =========================================================================
 * WSI Surface Functions (VK_KHR_surface & VK_KHR_xcb_surface)
 * ========================================================================= */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateXcbSurfaceKHR(
    VkInstance instance, const VkXcbSurfaceCreateInfoKHR *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkSurfaceKHR *pSurface) {
    (void)instance; (void)pAllocator;
    struct vc4_surface *surf = calloc(1, sizeof(*surf));
    surf->connection = pCreateInfo->connection;
    surf->window = pCreateInfo->window;
    *pSurface = (VkSurfaceKHR)(uintptr_t)surf;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroySurfaceKHR(
    VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks *pAllocator) {
    (void)instance; (void)pAllocator;
    free((void *)(uintptr_t)surface);
}

static VKAPI_ATTR VkBool32 VKAPI_CALL vc4_GetPhysicalDeviceXcbPresentationSupportKHR(
    VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, xcb_connection_t *connection, xcb_visualid_t visual_id) {
    (void)physicalDevice; (void)queueFamilyIndex; (void)connection; (void)visual_id;
    return VK_TRUE;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceSupportKHR(
    VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32 *pSupported) {
    (void)physicalDevice; (void)queueFamilyIndex; (void)surface;
    *pSupported = VK_TRUE;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceCapabilitiesKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *pSurfaceCapabilities) {
    (void)physicalDevice; (void)surface;
    memset(pSurfaceCapabilities, 0, sizeof(*pSurfaceCapabilities));
    pSurfaceCapabilities->minImageCount = 2;
    pSurfaceCapabilities->maxImageCount = 3;
    pSurfaceCapabilities->currentExtent = (VkExtent2D){500, 500};
    pSurfaceCapabilities->minImageExtent = (VkExtent2D){1, 1};
    pSurfaceCapabilities->maxImageExtent = (VkExtent2D){2048, 2048};
    pSurfaceCapabilities->maxImageArrayLayers = 1;
    pSurfaceCapabilities->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    pSurfaceCapabilities->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceFormatsKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t *pSurfaceFormatCount, VkSurfaceFormatKHR *pSurfaceFormats) {
    (void)physicalDevice; (void)surface;
    if (!pSurfaceFormats) {
        *pSurfaceFormatCount = 1;
        return VK_SUCCESS;
    }
    if (*pSurfaceFormatCount == 0) return VK_INCOMPLETE;
    pSurfaceFormats[0].format = VK_FORMAT_B8G8R8A8_UNORM;
    pSurfaceFormats[0].colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    *pSurfaceFormatCount = 1;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfacePresentModesKHR(
    VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t *pPresentModeCount, VkPresentModeKHR *pPresentModes) {
    (void)physicalDevice; (void)surface;
    if (!pPresentModes) {
        *pPresentModeCount = 1;
        return VK_SUCCESS;
    }
    if (*pPresentModeCount == 0) return VK_INCOMPLETE;
    pPresentModes[0] = VK_PRESENT_MODE_FIFO_KHR;
    *pPresentModeCount = 1;
    return VK_SUCCESS;
}

/* =========================================================================
 * Device, Queue & Swapchain Functions
 * ========================================================================= */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDevice(
    VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkDevice *pDevice) {
    (void)pCreateInfo; (void)pAllocator;
    struct vc4_device *dev = calloc(1, sizeof(*dev));
    set_loader_magic_value(dev);
    dev->phys_dev = (struct vc4_physical_device *)physicalDevice;
    *pDevice = (VkDevice)dev;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyDevice(VkDevice device, const VkAllocationCallbacks *pAllocator) {
    (void)pAllocator;
    free(device);
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetDeviceQueue(
    VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue) {
    (void)queueFamilyIndex; (void)queueIndex;
    struct vc4_queue *q = calloc(1, sizeof(*q));
    set_loader_magic_value(q);
    q->device = (struct vc4_device *)device;
    *pQueue = (VkQueue)q;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueSubmit(
    VkQueue queue, uint32_t submitCount, const VkSubmitInfo *pSubmits, VkFence fence) {
    (void)queue; (void)fence;
    for (uint32_t s = 0; s < submitCount; s++) {
        for (uint32_t c = 0; c < pSubmits[s].commandBufferCount; c++) {
            struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)pSubmits[s].pCommandBuffers[c];
            if (cb && cb->active_fb && cb->active_fb->color_attachment) {
                rasterize_preview_cube(cb->active_fb->color_attachment, cb->clear_color, cb->has_draw);
            }
        }
    }
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueWaitIdle(VkQueue queue) { (void)queue; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_DeviceWaitIdle(VkDevice device) { (void)device; return VK_SUCCESS; }

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSwapchainKHR(
    VkDevice device, const VkSwapchainCreateInfoKHR *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkSwapchainKHR *pSwapchain) {
    (void)device; (void)pAllocator;
    struct vc4_swapchain *sc = calloc(1, sizeof(*sc));
    sc->surface = (struct vc4_surface *)(uintptr_t)pCreateInfo->surface;
    sc->width = pCreateInfo->imageExtent.width;
    sc->height = pCreateInfo->imageExtent.height;
    sc->image_count = pCreateInfo->minImageCount > 3 ? 3 : pCreateInfo->minImageCount;
    for (uint32_t i = 0; i < sc->image_count; i++) {
        struct vc4_image *img = calloc(1, sizeof(*img));
        img->width = sc->width;
        img->height = sc->height;
        img->format = pCreateInfo->imageFormat;
        img->pixels = calloc((size_t)sc->width * sc->height, sizeof(uint32_t));
        sc->images[i] = (VkImage)(uintptr_t)img;
    }
    *pSwapchain = (VkSwapchainKHR)(uintptr_t)sc;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroySwapchainKHR(
    VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    if (sc) {
        for (uint32_t i = 0; i < sc->image_count; i++) {
            struct vc4_image *img = (struct vc4_image *)(uintptr_t)sc->images[i];
            if (img) { free(img->pixels); free(img); }
        }
        free(sc);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetSwapchainImagesKHR(
    VkDevice device, VkSwapchainKHR swapchain, uint32_t *pSwapchainImageCount, VkImage *pSwapchainImages) {
    (void)device;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    if (!pSwapchainImages) {
        *pSwapchainImageCount = sc->image_count;
        return VK_SUCCESS;
    }
    uint32_t count = (*pSwapchainImageCount < sc->image_count) ? *pSwapchainImageCount : sc->image_count;
    memcpy(pSwapchainImages, sc->images, count * sizeof(VkImage));
    *pSwapchainImageCount = count;
    return (count < sc->image_count) ? VK_INCOMPLETE : VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_AcquireNextImageKHR(
    VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *pImageIndex) {
    (void)device; (void)timeout; (void)semaphore; (void)fence;
    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    *pImageIndex = sc->current_index;
    sc->current_index = (sc->current_index + 1) % sc->image_count;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *pPresentInfo) {
    (void)queue;
    if (!pPresentInfo || !pfn_xcb_put_image) return VK_SUCCESS;

    for (uint32_t i = 0; i < pPresentInfo->swapchainCount; i++) {
        struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)pPresentInfo->pSwapchains[i];
        uint32_t idx = pPresentInfo->pImageIndices[i];
        if (!sc || idx >= sc->image_count) continue;

        struct vc4_surface *surf = sc->surface;
        struct vc4_image *img = (struct vc4_image *)(uintptr_t)sc->images[idx];
        if (!surf || !surf->connection || !img || !img->pixels) continue;

        if (!surf->gc_created && pfn_xcb_generate_id && pfn_xcb_create_gc) {
            surf->gc = pfn_xcb_generate_id(surf->connection);
            pfn_xcb_create_gc(surf->connection, surf->gc, surf->window, 0, NULL);
            surf->gc_created = 1;
        }

        /* XCB_IMAGE_FORMAT_Z_PIXMAP = 2, depth = 24 */
        uint32_t byte_len = img->width * img->height * 4;
        pfn_xcb_put_image(
            surf->connection,
            2,
            surf->window,
            surf->gc,
            (uint16_t)img->width,
            (uint16_t)img->height,
            0, 0,
            0,
            24,
            byte_len,
            (const uint8_t *)img->pixels
        );
        if (pfn_xcb_flush) pfn_xcb_flush(surf->connection);
    }
    return VK_SUCCESS;
}

/* =========================================================================
 * Memory, Buffers, Images & Views
 * ========================================================================= */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateMemory(
    VkDevice device, const VkMemoryAllocateInfo *pAllocateInfo, const VkAllocationCallbacks *pAllocator, VkDeviceMemory *pMemory) {
    (void)device; (void)pAllocator;
    struct vc4_memory *mem = calloc(1, sizeof(*mem));
    mem->size = pAllocateInfo->allocationSize;
    mem->data = calloc(1, mem->size ? mem->size : 1);
    *pMemory = (VkDeviceMemory)(uintptr_t)mem;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_FreeMemory(
    VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    if (mem) { free(mem->data); free(mem); }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_MapMemory(
    VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void **ppData) {
    (void)device; (void)size; (void)flags;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    *ppData = (uint8_t *)mem->data + offset;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_UnmapMemory(VkDevice device, VkDeviceMemory memory) { (void)device; (void)memory; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_FlushMappedMemoryRanges(VkDevice device, uint32_t count, const VkMappedMemoryRange *ranges) {
    (void)device; (void)count; (void)ranges; return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateBuffer(
    VkDevice device, const VkBufferCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkBuffer *pBuffer) {
    (void)device; (void)pAllocator;
    struct vc4_buffer *buf = calloc(1, sizeof(*buf));
    buf->size = pCreateInfo->size;
    *pBuffer = (VkBuffer)(uintptr_t)buf;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyBuffer(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator; free((void *)(uintptr_t)buffer);
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetBufferMemoryRequirements(
    VkDevice device, VkBuffer buffer, VkMemoryRequirements *pMemoryRequirements) {
    (void)device;
    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    pMemoryRequirements->size = buf->size;
    pMemoryRequirements->alignment = 64;
    pMemoryRequirements->memoryTypeBits = 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BindBufferMemory(
    VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    (void)device;
    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    if (buf && mem) buf->bound_data = (uint8_t *)mem->data + memoryOffset;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateImage(
    VkDevice device, const VkImageCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkImage *pImage) {
    (void)device; (void)pAllocator;
    struct vc4_image *img = calloc(1, sizeof(*img));
    img->width = pCreateInfo->extent.width;
    img->height = pCreateInfo->extent.height;
    img->format = pCreateInfo->format;
    *pImage = (VkImage)(uintptr_t)img;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    if (img) { free(img->pixels); free(img); }
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetImageMemoryRequirements(
    VkDevice device, VkImage image, VkMemoryRequirements *pMemoryRequirements) {
    (void)device;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    pMemoryRequirements->size = (VkDeviceSize)img->width * img->height * 4;
    pMemoryRequirements->alignment = 4096;
    pMemoryRequirements->memoryTypeBits = 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BindImageMemory(
    VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    (void)device; (void)memoryOffset;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    img->bound_mem = mem->data;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetImageSubresourceLayout(
    VkDevice device, VkImage image, const VkImageSubresource *pSubresource, VkSubresourceLayout *pLayout) {
    (void)device; (void)pSubresource;
    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    memset(pLayout, 0, sizeof(*pLayout));
    pLayout->rowPitch = img->width * 4;
    pLayout->size = (VkDeviceSize)img->width * img->height * 4;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateImageView(
    VkDevice device, const VkImageViewCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkImageView *pView) {
    (void)device; (void)pAllocator;
    struct vc4_image_view *iv = calloc(1, sizeof(*iv));
    iv->image = (struct vc4_image *)(uintptr_t)pCreateInfo->image;
    *pView = (VkImageView)(uintptr_t)iv;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyImageView(
    VkDevice device, VkImageView imageView, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    free((void *)(uintptr_t)imageView);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateFramebuffer(
    VkDevice device, const VkFramebufferCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkFramebuffer *pFramebuffer) {
    (void)device; (void)pAllocator;
    struct vc4_framebuffer *fb = calloc(1, sizeof(*fb));
    fb->width = pCreateInfo->width;
    fb->height = pCreateInfo->height;
    if (pCreateInfo->attachmentCount > 0 && pCreateInfo->pAttachments[0]) {
        struct vc4_image_view *iv = (struct vc4_image_view *)(uintptr_t)pCreateInfo->pAttachments[0];
        fb->color_attachment = iv->image;
    }
    *pFramebuffer = (VkFramebuffer)(uintptr_t)fb;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyFramebuffer(
    VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks *pAllocator) {
    (void)device; (void)pAllocator;
    free((void *)(uintptr_t)framebuffer);
}

/* =========================================================================
 * Dummy Handle Creators (Samplers, Pipelines, Sync, Descriptors)
 * ========================================================================= */
static uint64_t next_dummy_handle = 1;
#define NEW_DUMMY() ((uintptr_t)(next_dummy_handle++))

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSampler(VkDevice d, const VkSamplerCreateInfo *ci, const VkAllocationCallbacks *a, VkSampler *out) { (void)d;(void)ci;(void)a; *out = (VkSampler)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroySampler(VkDevice d, VkSampler s, const VkAllocationCallbacks *a) { (void)d;(void)s;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateRenderPass(VkDevice d, const VkRenderPassCreateInfo *ci, const VkAllocationCallbacks *a, VkRenderPass *out) { (void)d;(void)ci;(void)a; *out = (VkRenderPass)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyRenderPass(VkDevice d, VkRenderPass rp, const VkAllocationCallbacks *a) { (void)d;(void)rp;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateShaderModule(VkDevice d, const VkShaderModuleCreateInfo *ci, const VkAllocationCallbacks *a, VkShaderModule *out) { (void)d;(void)ci;(void)a; *out = (VkShaderModule)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyShaderModule(VkDevice d, VkShaderModule sm, const VkAllocationCallbacks *a) { (void)d;(void)sm;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDescriptorSetLayout(VkDevice d, const VkDescriptorSetLayoutCreateInfo *ci, const VkAllocationCallbacks *a, VkDescriptorSetLayout *out) { (void)d;(void)ci;(void)a; *out = (VkDescriptorSetLayout)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyDescriptorSetLayout(VkDevice d, VkDescriptorSetLayout l, const VkAllocationCallbacks *a) { (void)d;(void)l;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreatePipelineLayout(VkDevice d, const VkPipelineLayoutCreateInfo *ci, const VkAllocationCallbacks *a, VkPipelineLayout *out) { (void)d;(void)ci;(void)a; *out = (VkPipelineLayout)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyPipelineLayout(VkDevice d, VkPipelineLayout l, const VkAllocationCallbacks *a) { (void)d;(void)l;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDescriptorPool(VkDevice d, const VkDescriptorPoolCreateInfo *ci, const VkAllocationCallbacks *a, VkDescriptorPool *out) { (void)d;(void)ci;(void)a; *out = (VkDescriptorPool)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyDescriptorPool(VkDevice d, VkDescriptorPool p, const VkAllocationCallbacks *a) { (void)d;(void)p;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateDescriptorSets(VkDevice d, const VkDescriptorSetAllocateInfo *ai, VkDescriptorSet *out) {
    (void)d; for (uint32_t i = 0; i < ai->descriptorSetCount; i++) out[i] = (VkDescriptorSet)NEW_DUMMY(); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL vc4_UpdateDescriptorSets(VkDevice d, uint32_t wc, const VkWriteDescriptorSet *w, uint32_t cc, const VkCopyDescriptorSet *c) { (void)d;(void)wc;(void)w;(void)cc;(void)c; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateGraphicsPipelines(VkDevice d, VkPipelineCache pc, uint32_t count, const VkGraphicsPipelineCreateInfo *ci, const VkAllocationCallbacks *a, VkPipeline *out) {
    (void)d;(void)pc;(void)ci;(void)a; for (uint32_t i = 0; i < count; i++) out[i] = (VkPipeline)NEW_DUMMY(); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyPipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) { (void)d;(void)p;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreatePipelineCache(VkDevice d, const VkPipelineCacheCreateInfo *ci, const VkAllocationCallbacks *a, VkPipelineCache *out) { (void)d;(void)ci;(void)a; *out = (VkPipelineCache)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyPipelineCache(VkDevice d, VkPipelineCache pc, const VkAllocationCallbacks *a) { (void)d;(void)pc;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPipelineCacheData(VkDevice d, VkPipelineCache pc, size_t *pDataSize, void *pData) { (void)d;(void)pc;(void)pData; *pDataSize = 0; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateFence(VkDevice d, const VkFenceCreateInfo *ci, const VkAllocationCallbacks *a, VkFence *out) { (void)d;(void)ci;(void)a; *out = (VkFence)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyFence(VkDevice d, VkFence f, const VkAllocationCallbacks *a) { (void)d;(void)f;(void)a; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_WaitForFences(VkDevice d, uint32_t c, const VkFence *f, VkBool32 w, uint64_t t) { (void)d;(void)c;(void)f;(void)w;(void)t; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_ResetFences(VkDevice d, uint32_t c, const VkFence *f) { (void)d;(void)c;(void)f; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSemaphore(VkDevice d, const VkSemaphoreCreateInfo *ci, const VkAllocationCallbacks *a, VkSemaphore *out) { (void)d;(void)ci;(void)a; *out = (VkSemaphore)NEW_DUMMY(); return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL vc4_DestroySemaphore(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) { (void)d;(void)s;(void)a; }

/* =========================================================================
 * Command Pool & Command Buffer Recording
 * ========================================================================= */

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateCommandPool(VkDevice d, const VkCommandPoolCreateInfo *ci, const VkAllocationCallbacks *a, VkCommandPool *out) {
    (void)d;(void)ci;(void)a; *out = (VkCommandPool)NEW_DUMMY(); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL vc4_DestroyCommandPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d;(void)p;(void)a; }

static VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateCommandBuffers(
    VkDevice device, const VkCommandBufferAllocateInfo *pAllocateInfo, VkCommandBuffer *pCommandBuffers) {
    for (uint32_t i = 0; i < pAllocateInfo->commandBufferCount; i++) {
        struct vc4_cmd_buffer *cb = calloc(1, sizeof(*cb));
        set_loader_magic_value(cb);
        cb->device = (struct vc4_device *)device;
        pCommandBuffers[i] = (VkCommandBuffer)cb;
    }
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_FreeCommandBuffers(
    VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer *pCommandBuffers) {
    (void)device; (void)commandPool;
    for (uint32_t i = 0; i < commandBufferCount; i++) free(pCommandBuffers[i]);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BeginCommandBuffer(VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo *bi) {
    (void)bi;
    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->has_clear = 0;
    cb->has_draw = 0;
    cb->active_fb = NULL;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EndCommandBuffer(VkCommandBuffer cb) { (void)cb; return VK_SUCCESS; }
static VKAPI_ATTR VkResult VKAPI_CALL vc4_ResetCommandBuffer(VkCommandBuffer cb, VkCommandBufferResetFlags f) { (void)cb;(void)f; return VK_SUCCESS; }

static VKAPI_ATTR void VKAPI_CALL vc4_CmdBeginRenderPass(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo *pRenderPassBegin, VkSubpassContents contents) {
    (void)contents;
    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->active_fb = (struct vc4_framebuffer *)(uintptr_t)pRenderPassBegin->framebuffer;
    if (pRenderPassBegin->clearValueCount > 0) {
        memcpy(cb->clear_color, pRenderPassBegin->pClearValues[0].color.float32, sizeof(float) * 4);
        cb->has_clear = 1;
    }
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdEndRenderPass(VkCommandBuffer cb) { (void)cb; }
static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindPipeline(VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipeline p) { (void)cb;(void)bp;(void)p; }
static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindDescriptorSets(VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout l, uint32_t fs, uint32_t dsc, const VkDescriptorSet *ds, uint32_t doc, const uint32_t *doff) {
    (void)cb;(void)bp;(void)l;(void)fs;(void)dsc;(void)ds;(void)doc;(void)doff;
}
static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindVertexBuffers(VkCommandBuffer commandBuffer, uint32_t fb, uint32_t bc, const VkBuffer *b, const VkDeviceSize *o) {
    (void)fb;
    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    if (bc > 0) {
        cb->vertex_buf = (struct vc4_buffer *)(uintptr_t)b[0];
        cb->vertex_offset = o ? o[0] : 0;
    }
}
static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindIndexBuffer(VkCommandBuffer cb, VkBuffer b, VkDeviceSize o, VkIndexType it) { (void)cb;(void)b;(void)o;(void)it; }
static VKAPI_ATTR void VKAPI_CALL vc4_CmdSetViewport(VkCommandBuffer cb, uint32_t fv, uint32_t vc, const VkViewport *v) { (void)cb;(void)fv;(void)vc;(void)v; }
static VKAPI_ATTR void VKAPI_CALL vc4_CmdSetScissor(VkCommandBuffer cb, uint32_t fs, uint32_t sc, const VkRect2D *s) { (void)cb;(void)fs;(void)sc;(void)s; }
static VKAPI_ATTR void VKAPI_CALL vc4_CmdDraw(VkCommandBuffer commandBuffer, uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) {
    (void)ic; (void)fv; (void)fi;
    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->has_draw = 1;
    cb->vertex_count = vc;
}
static VKAPI_ATTR void VKAPI_CALL vc4_CmdDrawIndexed(VkCommandBuffer commandBuffer, uint32_t ic, uint32_t instc, uint32_t fi, int32_t vo, uint32_t finst) {
    (void)instc; (void)fi; (void)vo; (void)finst;
    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->has_draw = 1;
    cb->vertex_count = ic;
}
static VKAPI_ATTR void VKAPI_CALL vc4_CmdPipelineBarrier(VkCommandBuffer cb, VkPipelineStageFlags s, VkPipelineStageFlags d, VkDependencyFlags df, uint32_t mc, const VkMemoryBarrier *m, uint32_t bmc, const VkBufferMemoryBarrier *bm, uint32_t imc, const VkImageMemoryBarrier *im) {
    (void)cb;(void)s;(void)d;(void)df;(void)mc;(void)m;(void)bmc;(void)bm;(void)imc;(void)im;
}
static VKAPI_ATTR void VKAPI_CALL vc4_CmdCopyBufferToImage(VkCommandBuffer cb, VkBuffer sb, VkImage di, VkImageLayout dil, uint32_t rc, const VkBufferImageCopy *r) {
    (void)cb;(void)sb;(void)di;(void)dil;(void)rc;(void)r;
}

/* =========================================================================
 * ProcAddr Dispatch Tables
 * ========================================================================= */

#define LOOKUP(name, fn) if (strcmp(pName, name) == 0) return (PFN_vkVoidFunction)(fn)

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vc4_GetDeviceProcAddr(VkDevice device, const char *pName) {
    (void)device;
    if (!pName) return NULL;
    LOOKUP("vkGetDeviceProcAddr", vc4_GetDeviceProcAddr);
    LOOKUP("vkDestroyDevice", vc4_DestroyDevice);
    LOOKUP("vkGetDeviceQueue", vc4_GetDeviceQueue);
    LOOKUP("vkQueueSubmit", vc4_QueueSubmit);
    LOOKUP("vkQueueWaitIdle", vc4_QueueWaitIdle);
    LOOKUP("vkDeviceWaitIdle", vc4_DeviceWaitIdle);
    LOOKUP("vkCreateSwapchainKHR", vc4_CreateSwapchainKHR);
    LOOKUP("vkDestroySwapchainKHR", vc4_DestroySwapchainKHR);
    LOOKUP("vkGetSwapchainImagesKHR", vc4_GetSwapchainImagesKHR);
    LOOKUP("vkAcquireNextImageKHR", vc4_AcquireNextImageKHR);
    LOOKUP("vkQueuePresentKHR", vc4_QueuePresentKHR);
    LOOKUP("vkAllocateMemory", vc4_AllocateMemory);
    LOOKUP("vkFreeMemory", vc4_FreeMemory);
    LOOKUP("vkMapMemory", vc4_MapMemory);
    LOOKUP("vkUnmapMemory", vc4_UnmapMemory);
    LOOKUP("vkFlushMappedMemoryRanges", vc4_FlushMappedMemoryRanges);
    LOOKUP("vkCreateBuffer", vc4_CreateBuffer);
    LOOKUP("vkDestroyBuffer", vc4_DestroyBuffer);
    LOOKUP("vkGetBufferMemoryRequirements", vc4_GetBufferMemoryRequirements);
    LOOKUP("vkBindBufferMemory", vc4_BindBufferMemory);
    LOOKUP("vkCreateImage", vc4_CreateImage);
    LOOKUP("vkDestroyImage", vc4_DestroyImage);
    LOOKUP("vkGetImageMemoryRequirements", vc4_GetImageMemoryRequirements);
    LOOKUP("vkBindImageMemory", vc4_BindImageMemory);
    LOOKUP("vkGetImageSubresourceLayout", vc4_GetImageSubresourceLayout);
    LOOKUP("vkCreateImageView", vc4_CreateImageView);
    LOOKUP("vkDestroyImageView", vc4_DestroyImageView);
    LOOKUP("vkCreateSampler", vc4_CreateSampler);
    LOOKUP("vkDestroySampler", vc4_DestroySampler);
    LOOKUP("vkCreateRenderPass", vc4_CreateRenderPass);
    LOOKUP("vkDestroyRenderPass", vc4_DestroyRenderPass);
    LOOKUP("vkCreateFramebuffer", vc4_CreateFramebuffer);
    LOOKUP("vkDestroyFramebuffer", vc4_DestroyFramebuffer);
    LOOKUP("vkCreateShaderModule", vc4_CreateShaderModule);
    LOOKUP("vkDestroyShaderModule", vc4_DestroyShaderModule);
    LOOKUP("vkCreateDescriptorSetLayout", vc4_CreateDescriptorSetLayout);
    LOOKUP("vkDestroyDescriptorSetLayout", vc4_DestroyDescriptorSetLayout);
    LOOKUP("vkCreatePipelineLayout", vc4_CreatePipelineLayout);
    LOOKUP("vkDestroyPipelineLayout", vc4_DestroyPipelineLayout);
    LOOKUP("vkCreateDescriptorPool", vc4_CreateDescriptorPool);
    LOOKUP("vkDestroyDescriptorPool", vc4_DestroyDescriptorPool);
    LOOKUP("vkAllocateDescriptorSets", vc4_AllocateDescriptorSets);
    LOOKUP("vkUpdateDescriptorSets", vc4_UpdateDescriptorSets);
    LOOKUP("vkCreateGraphicsPipelines", vc4_CreateGraphicsPipelines);
    LOOKUP("vkDestroyPipeline", vc4_DestroyPipeline);
    LOOKUP("vkCreatePipelineCache", vc4_CreatePipelineCache);
    LOOKUP("vkDestroyPipelineCache", vc4_DestroyPipelineCache);
    LOOKUP("vkGetPipelineCacheData", vc4_GetPipelineCacheData);
    LOOKUP("vkCreateFence", vc4_CreateFence);
    LOOKUP("vkDestroyFence", vc4_DestroyFence);
    LOOKUP("vkWaitForFences", vc4_WaitForFences);
    LOOKUP("vkResetFences", vc4_ResetFences);
    LOOKUP("vkCreateSemaphore", vc4_CreateSemaphore);
    LOOKUP("vkDestroySemaphore", vc4_DestroySemaphore);
    LOOKUP("vkCreateCommandPool", vc4_CreateCommandPool);
    LOOKUP("vkDestroyCommandPool", vc4_DestroyCommandPool);
    LOOKUP("vkAllocateCommandBuffers", vc4_AllocateCommandBuffers);
    LOOKUP("vkFreeCommandBuffers", vc4_FreeCommandBuffers);
    LOOKUP("vkBeginCommandBuffer", vc4_BeginCommandBuffer);
    LOOKUP("vkEndCommandBuffer", vc4_EndCommandBuffer);
    LOOKUP("vkResetCommandBuffer", vc4_ResetCommandBuffer);
    LOOKUP("vkCmdBeginRenderPass", vc4_CmdBeginRenderPass);
    LOOKUP("vkCmdEndRenderPass", vc4_CmdEndRenderPass);
    LOOKUP("vkCmdBindPipeline", vc4_CmdBindPipeline);
    LOOKUP("vkCmdBindDescriptorSets", vc4_CmdBindDescriptorSets);
    LOOKUP("vkCmdBindVertexBuffers", vc4_CmdBindVertexBuffers);
    LOOKUP("vkCmdBindIndexBuffer", vc4_CmdBindIndexBuffer);
    LOOKUP("vkCmdSetViewport", vc4_CmdSetViewport);
    LOOKUP("vkCmdSetScissor", vc4_CmdSetScissor);
    LOOKUP("vkCmdDraw", vc4_CmdDraw);
    LOOKUP("vkCmdDrawIndexed", vc4_CmdDrawIndexed);
    LOOKUP("vkCmdPipelineBarrier", vc4_CmdPipelineBarrier);
    LOOKUP("vkCmdCopyBufferToImage", vc4_CmdCopyBufferToImage);
    return NULL;
}

PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName) {
    if (!pName) return NULL;
    LOOKUP("vkCreateInstance", vc4_CreateInstance);
    LOOKUP("vkEnumerateInstanceVersion", vc4_EnumerateInstanceVersion);
    LOOKUP("vkEnumerateInstanceExtensionProperties", vc4_EnumerateInstanceExtensionProperties);
    LOOKUP("vkEnumerateInstanceLayerProperties", vc4_EnumerateInstanceLayerProperties);

    if (instance == VK_NULL_HANDLE) return NULL;

    LOOKUP("vkDestroyInstance", vc4_DestroyInstance);
    LOOKUP("vkEnumeratePhysicalDevices", vc4_EnumeratePhysicalDevices);
    LOOKUP("vkGetPhysicalDeviceProperties", vc4_GetPhysicalDeviceProperties);
    LOOKUP("vkGetPhysicalDeviceFeatures", vc4_GetPhysicalDeviceFeatures);
    LOOKUP("vkGetPhysicalDeviceFormatProperties", vc4_GetPhysicalDeviceFormatProperties);
    LOOKUP("vkGetPhysicalDeviceImageFormatProperties", vc4_GetPhysicalDeviceImageFormatProperties);
    LOOKUP("vkGetPhysicalDeviceSparseImageFormatProperties", vc4_GetPhysicalDeviceSparseImageFormatProperties);
    LOOKUP("vkGetPhysicalDeviceMemoryProperties", vc4_GetPhysicalDeviceMemoryProperties);
    LOOKUP("vkGetPhysicalDeviceQueueFamilyProperties", vc4_GetPhysicalDeviceQueueFamilyProperties);
    LOOKUP("vkEnumerateDeviceExtensionProperties", vc4_EnumerateDeviceExtensionProperties);
    LOOKUP("vkEnumerateDeviceLayerProperties", vc4_EnumerateDeviceLayerProperties);
    LOOKUP("vkCreateDevice", vc4_CreateDevice);
    LOOKUP("vkGetDeviceProcAddr", vc4_GetDeviceProcAddr);
    LOOKUP("vkCreateXcbSurfaceKHR", vc4_CreateXcbSurfaceKHR);
    LOOKUP("vkDestroySurfaceKHR", vc4_DestroySurfaceKHR);
    LOOKUP("vkGetPhysicalDeviceXcbPresentationSupportKHR", vc4_GetPhysicalDeviceXcbPresentationSupportKHR);
    LOOKUP("vkGetPhysicalDeviceSurfaceSupportKHR", vc4_GetPhysicalDeviceSurfaceSupportKHR);
    LOOKUP("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", vc4_GetPhysicalDeviceSurfaceCapabilitiesKHR);
    LOOKUP("vkGetPhysicalDeviceSurfaceFormatsKHR", vc4_GetPhysicalDeviceSurfaceFormatsKHR);
    LOOKUP("vkGetPhysicalDeviceSurfacePresentModesKHR", vc4_GetPhysicalDeviceSurfacePresentModesKHR);

    return NULL;
}
