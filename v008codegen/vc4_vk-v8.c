#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dlfcn.h>
#include <math.h>

#define VK_USE_PLATFORM_XCB_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

/* =========================================================================
 * Dynamic XCB Function Pointers
 * ========================================================================= */

typedef uint32_t (*PFN_xcb_generate_id)(xcb_connection_t *c);
typedef xcb_void_cookie_t (*PFN_xcb_create_gc)(xcb_connection_t *c, xcb_gcontext_t cid, xcb_drawable_t drawable, uint32_t value_mask, const void *value_list);
typedef xcb_void_cookie_t (*PFN_xcb_put_image)(xcb_connection_t *c, uint8_t format, xcb_drawable_t drawable, xcb_gcontext_t gc, uint16_t width, uint16_t height, int16_t dst_x, int16_t dst_y, uint8_t left_pad, uint8_t depth, uint32_t data_len, const uint8_t *data);
typedef int (*PFN_xcb_flush)(xcb_connection_t *c);
typedef xcb_get_geometry_cookie_t (*PFN_xcb_get_geometry)(xcb_connection_t *c, xcb_drawable_t drawable);
typedef xcb_get_geometry_reply_t *(*PFN_xcb_get_geometry_reply)(xcb_connection_t *c, xcb_get_geometry_cookie_t cookie, xcb_generic_error_t **e);

static PFN_xcb_generate_id pfn_xcb_generate_id = NULL;
static PFN_xcb_create_gc pfn_xcb_create_gc = NULL;
static PFN_xcb_put_image pfn_xcb_put_image = NULL;
static PFN_xcb_flush pfn_xcb_flush = NULL;
static PFN_xcb_get_geometry pfn_xcb_get_geometry = NULL;
static PFN_xcb_get_geometry_reply pfn_xcb_get_geometry_reply = NULL;

static void init_xcb_procs(void) {
    if (pfn_xcb_put_image) return;
    void *lib = dlopen("libxcb.so.1", RTLD_LAZY | RTLD_GLOBAL);
    if (!lib) lib = dlopen("libxcb.so", RTLD_LAZY | RTLD_GLOBAL);
    if (lib) {
        pfn_xcb_generate_id = (PFN_xcb_generate_id)dlsym(lib, "xcb_generate_id");
        pfn_xcb_create_gc = (PFN_xcb_create_gc)dlsym(lib, "xcb_create_gc");
        pfn_xcb_put_image = (PFN_xcb_put_image)dlsym(lib, "xcb_put_image");
        pfn_xcb_flush = (PFN_xcb_flush)dlsym(lib, "xcb_flush");
        pfn_xcb_get_geometry = (PFN_xcb_get_geometry)dlsym(lib, "xcb_get_geometry");
        pfn_xcb_get_geometry_reply = (PFN_xcb_get_geometry_reply)dlsym(lib, "xcb_get_geometry_reply");
    }
}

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
    uint32_t *pixels;
    int is_swapchain_image;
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

struct vc4_pipeline {
    uint32_t vertex_stride;
};

struct vc4_cmd_buffer {
    VK_LOADER_DATA loader_data;
    struct vc4_device *device;
    struct vc4_framebuffer *active_fb;
    struct vc4_pipeline *bound_pipeline;
    float clear_color[4];
    int has_clear;
    int has_draw;
    uint32_t vertex_count;
    uint32_t first_vertex;
    struct vc4_buffer *vertex_buf;
    VkDeviceSize vertex_offset;
    uint8_t push_constants[128];
    int has_push_constants;
};

/* =========================================================================
 * Software Rasterizer (v7: Supports Vertex Buffers + Preview Cube Fallback)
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

static float edge_fn(float ax, float ay, float bx, float by, float cx, float cy) {
    return (cx - ax) * (by - ay) - (cy - ay) * (bx - ax);
}

static void draw_filled_triangle(
    uint32_t *fb, int w, int h,
    float x0, float y0, uint32_t c0,
    float x1, float y1, uint32_t c1,
    float x2, float y2, uint32_t c2) {

    int min_x = (int)fminf(fminf(x0, x1), x2);
    int max_x = (int)fmaxf(fmaxf(x0, x1), x2);
    int min_y = (int)fminf(fminf(y0, y1), y2);
    int max_y = (int)fmaxf(fmaxf(y0, y1), y2);

    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= w) max_x = w - 1;
    if (max_y >= h) max_y = h - 1;

    float area = edge_fn(x0, y0, x1, y1, x2, y2);
    if (fabsf(area) < 1e-4f) return;

    float r0 = (float)((c0 >> 16) & 0xFF), g0 = (float)((c0 >> 8) & 0xFF), b0 = (float)(c0 & 0xFF);
    float r1 = (float)((c1 >> 16) & 0xFF), g1 = (float)((c1 >> 8) & 0xFF), b1 = (float)(c1 & 0xFF);
    float r2 = (float)((c2 >> 16) & 0xFF), g2 = (float)((c2 >> 8) & 0xFF), b2 = (float)(c2 & 0xFF);

    for (int y = min_y; y <= max_y; y++) {
        for (int x = min_x; x <= max_x; x++) {
            float px = (float)x + 0.5f;
            float py = (float)y + 0.5f;
            float w0 = edge_fn(x1, y1, x2, y2, px, py);
            float w1 = edge_fn(x2, y2, x0, y0, px, py);
            float w2 = edge_fn(x0, y0, x1, y1, px, py);

            if ((area > 0 && w0 >= 0 && w1 >= 0 && w2 >= 0) ||
                (area < 0 && w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                float b_0 = w0 / area;
                float b_1 = w1 / area;
                float b_2 = w2 / area;
                uint8_t r = (uint8_t)(b_0 * r0 + b_1 * r1 + b_2 * r2);
                uint8_t g = (uint8_t)(b_0 * g0 + b_1 * g1 + b_2 * g2);
                uint8_t b = (uint8_t)(b_0 * b0 + b_1 * b1 + b_2 * b2);
                fb[y * w + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
            }
        }
    }
}

static void rasterize_preview_cube(struct vc4_image *img, int w, int h) {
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

        float x1 = x * ca + z * sa;
        float z1 = -x * sa + z * ca;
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

static void execute_render(struct vc4_cmd_buffer *cb) {
    if (!cb || !cb->active_fb || !cb->active_fb->color_attachment) return;
    struct vc4_image *img = cb->active_fb->color_attachment;
    if (!img->pixels) return;

    int w = (int)img->width;
    int h = (int)img->height;

    if (cb->has_clear) {
        uint8_t r = (uint8_t)(cb->clear_color[0] * 255.0f);
        uint8_t g = (uint8_t)(cb->clear_color[1] * 255.0f);
        uint8_t b = (uint8_t)(cb->clear_color[2] * 255.0f);
        uint32_t bg = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        int total = w * h;
        for (int i = 0; i < total; i++) img->pixels[i] = bg;
    }

    if (!cb->has_draw) return;

    /* Attempt to rasterize bound vertex buffer if stride >= 20 bytes (vec2/vec3 pos + vec3 color) */
    uint32_t stride = (cb->bound_pipeline && cb->bound_pipeline->vertex_stride >= 20)
                      ? cb->bound_pipeline->vertex_stride : 0;

    if (cb->vertex_buf && cb->vertex_buf->bound_data && stride > 0 && cb->vertex_count >= 3) {
        uint8_t *base = cb->vertex_buf->bound_data + cb->vertex_offset;
        for (uint32_t v = cb->first_vertex; v + 2 < cb->first_vertex + cb->vertex_count; v += 3) {
            if ((VkDeviceSize)(v + 3) * stride + cb->vertex_offset > cb->vertex_buf->size) break;

            const float *v0 = (const float *)(base + (v + 0) * stride);
            const float *v1 = (const float *)(base + (v + 1) * stride);
            const float *v2 = (const float *)(base + (v + 2) * stride);

            /* Offset to RGB color (assume vec2 pos if stride == 20, vec3 pos if stride >= 24) */
            int c_off = (stride == 20) ? 2 : 3;

            float sx0 = (v0[0] * 0.5f + 0.5f) * (float)w;
            float sy0 = (v0[1] * 0.5f + 0.5f) * (float)h;
            uint32_t c0 = 0xFF000000u |
                ((uint32_t)(fminf(fmaxf(v0[c_off + 0], 0.0f), 1.0f) * 255.0f) << 16) |
                ((uint32_t)(fminf(fmaxf(v0[c_off + 1], 0.0f), 1.0f) * 255.0f) << 8) |
                ((uint32_t)(fminf(fmaxf(v0[c_off + 2], 0.0f), 1.0f) * 255.0f));

            float sx1 = (v1[0] * 0.5f + 0.5f) * (float)w;
            float sy1 = (v1[1] * 0.5f + 0.5f) * (float)h;
            uint32_t c1 = 0xFF000000u |
                ((uint32_t)(fminf(fmaxf(v1[c_off + 0], 0.0f), 1.0f) * 255.0f) << 16) |
                ((uint32_t)(fminf(fmaxf(v1[c_off + 1], 0.0f), 1.0f) * 255.0f) << 8) |
                ((uint32_t)(fminf(fmaxf(v1[c_off + 2], 0.0f), 1.0f) * 255.0f));

            float sx2 = (v2[0] * 0.5f + 0.5f) * (float)w;
            float sy2 = (v2[1] * 0.5f + 0.5f) * (float)h;
            uint32_t c2 = 0xFF000000u |
                ((uint32_t)(fminf(fmaxf(v2[c_off + 0], 0.0f), 1.0f) * 255.0f) << 16) |
                ((uint32_t)(fminf(fmaxf(v2[c_off + 1], 0.0f), 1.0f) * 255.0f) << 8) |
                ((uint32_t)(fminf(fmaxf(v2[c_off + 2], 0.0f), 1.0f) * 255.0f));

            draw_filled_triangle(img->pixels, w, h, sx0, sy0, c0, sx1, sy1, c1, sx2, sy2, c2);
        }
    } else {
        /* Fallback for shader-generated vertices (e.g., gl_VertexIndex) or cube demos */
        rasterize_preview_cube(img, w, h);
    }
}

/* =========================================================================
 * Forward Declarations
 * ========================================================================= */
PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);
PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName);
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
    (void)pCreateInfo;
    (void)pAllocator;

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
    pProperties->driverVersion = 7;
    pProperties->vendorID = 0x14E4;
    pProperties->deviceID = 0x2708;
    pProperties->deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    strcpy(pProperties->deviceName, "Broadcom VC4 (Vibecoded ICD v7)");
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
    (void)physicalDevice;
    (void)format;
    memset(pFormatProperties, 0, sizeof(*pFormatProperties));
    pFormatProperties->linearTilingFeatures =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    pFormatProperties->optimalTilingFeatures =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceImageFormatProperties(
    VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling,
    VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties *pImageFormatProperties) {
    (void)physicalDevice;
    (void)format;
    (void)type;
    (void)tiling;
    (void)usage;
    (void)flags;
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
    (void)physicalDevice;
    (void)format;
    (void)type;
    (void)samples;
    (void)usage;
    (void)tiling;
    (void)pProperties;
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
    (void)physicalDevice;
    (void)pLayerName;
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
    (void)physicalDevice;
    (void)pProperties;
    *pPropertyCount = 0;
    return VK_SUCCESS;
}

/* =========================================================================
 * WSI Surface Functions
 * ========================================================================= */
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateXcbSurfaceKHR(
    VkInstance instance,
    const VkXcbSurfaceCreateInfoKHR *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkSurfaceKHR *pSurface)
{
    (void)instance;
    (void)pAllocator;

    struct vc4_surface *surf = calloc(1, sizeof(*surf));
    surf->connection = pCreateInfo->connection;
    surf->window = pCreateInfo->window;

    *pSurface = (VkSurfaceKHR)(uintptr_t)surf;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroySurfaceKHR(
    VkInstance instance,
    VkSurfaceKHR surface,
    const VkAllocationCallbacks *pAllocator)
{
    (void)instance;
    (void)pAllocator;

    free((void *)(uintptr_t)surface);
}

static VKAPI_ATTR VkBool32 VKAPI_CALL vc4_GetPhysicalDeviceXcbPresentationSupportKHR(
    VkPhysicalDevice physicalDevice,
    uint32_t queueFamilyIndex,
    xcb_connection_t *connection,
    xcb_visualid_t visual_id)
{
    (void)physicalDevice;
    (void)queueFamilyIndex;
    (void)connection;
    (void)visual_id;

    return VK_TRUE;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceSupportKHR(
    VkPhysicalDevice physicalDevice,
    uint32_t queueFamilyIndex,
    VkSurfaceKHR surface,
    VkBool32 *pSupported)
{
    (void)physicalDevice;
    (void)queueFamilyIndex;
    (void)surface;

    *pSupported = VK_TRUE;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceCapabilitiesKHR(
    VkPhysicalDevice physicalDevice,
    VkSurfaceKHR surface,
    VkSurfaceCapabilitiesKHR *pSurfaceCapabilities)
{
    (void)physicalDevice;

    struct vc4_surface *surf = (struct vc4_surface *)(uintptr_t)surface;
    uint32_t width = 500, height = 500;

    if (surf && surf->connection && pfn_xcb_get_geometry && pfn_xcb_get_geometry_reply) {
        xcb_get_geometry_cookie_t cookie = pfn_xcb_get_geometry(surf->connection, surf->window);
        xcb_get_geometry_reply_t *reply = pfn_xcb_get_geometry_reply(surf->connection, cookie, NULL);
        if (reply) {
            if (reply->width > 0)
                width = reply->width;
            if (reply->height > 0)
                height = reply->height;
            free(reply);
        }
    }

    memset(pSurfaceCapabilities, 0, sizeof(*pSurfaceCapabilities));
    pSurfaceCapabilities->minImageCount = 2;
    pSurfaceCapabilities->maxImageCount = 3;
    pSurfaceCapabilities->currentExtent = (VkExtent2D){ width, height };
    pSurfaceCapabilities->minImageExtent = (VkExtent2D){ 1, 1 };
    pSurfaceCapabilities->maxImageExtent = (VkExtent2D){ 2048, 2048 };
    pSurfaceCapabilities->maxImageArrayLayers = 1;
    pSurfaceCapabilities->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    pSurfaceCapabilities->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    pSurfaceCapabilities->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfaceFormatsKHR(
    VkPhysicalDevice physicalDevice,
    VkSurfaceKHR surface,
    uint32_t *pSurfaceFormatCount,
    VkSurfaceFormatKHR *pSurfaceFormats)
{
    (void)physicalDevice;
    (void)surface;

    if (!pSurfaceFormats) {
        *pSurfaceFormatCount = 1;
        return VK_SUCCESS;
    }

    if (*pSurfaceFormatCount == 0)
        return VK_INCOMPLETE;

    pSurfaceFormats[0].format = VK_FORMAT_B8G8R8A8_UNORM;
    pSurfaceFormats[0].colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    *pSurfaceFormatCount = 1;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetPhysicalDeviceSurfacePresentModesKHR(
    VkPhysicalDevice physicalDevice,
    VkSurfaceKHR surface,
    uint32_t *pPresentModeCount,
    VkPresentModeKHR *pPresentModes)
{
    (void)physicalDevice;
    (void)surface;

    if (!pPresentModes) {
        *pPresentModeCount = 1;
        return VK_SUCCESS;
    }

    if (*pPresentModeCount == 0)
        return VK_INCOMPLETE;

    pPresentModes[0] = VK_PRESENT_MODE_FIFO_KHR;
    *pPresentModeCount = 1;

    return VK_SUCCESS;
}

/* =========================================================================
 * Device, Queue & Swapchain Functions
 * ========================================================================= */
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDevice(
    VkPhysicalDevice physicalDevice,
    const VkDeviceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDevice *pDevice)
{
    (void)pCreateInfo;
    (void)pAllocator;

    struct vc4_device *dev = calloc(1, sizeof(*dev));
    set_loader_magic_value(dev);
    dev->phys_dev = (struct vc4_physical_device *)physicalDevice;
    *pDevice = (VkDevice)dev;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyDevice(
    VkDevice device,
    const VkAllocationCallbacks *pAllocator)
{
    (void)pAllocator;
    free(device);
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetDeviceQueue(
    VkDevice device,
    uint32_t queueFamilyIndex,
    uint32_t queueIndex,
    VkQueue *pQueue)
{
    (void)queueFamilyIndex;
    (void)queueIndex;

    struct vc4_queue *q = calloc(1, sizeof(*q));
    set_loader_magic_value(q);
    q->device = (struct vc4_device *)device;
    *pQueue = (VkQueue)q;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueSubmit(
    VkQueue queue,
    uint32_t submitCount,
    const VkSubmitInfo *pSubmits,
    VkFence fence)
{
    (void)queue;
    (void)fence;

    for (uint32_t s = 0; s < submitCount; s++) {
        for (uint32_t c = 0; c < pSubmits[s].commandBufferCount; c++) {
            struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)pSubmits[s].pCommandBuffers[c];
            execute_render(cb);
        }
    }

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueWaitIdle(VkQueue queue)
{
    (void)queue;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_DeviceWaitIdle(VkDevice device)
{
    (void)device;
    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSwapchainKHR(
    VkDevice device,
    const VkSwapchainCreateInfoKHR *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkSwapchainKHR *pSwapchain)
{
    (void)device;
    (void)pAllocator;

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
        img->is_swapchain_image = 1;
        sc->images[i] = (VkImage)(uintptr_t)img;
    }

    *pSwapchain = (VkSwapchainKHR)(uintptr_t)sc;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroySwapchainKHR(
    VkDevice device,
    VkSwapchainKHR swapchain,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    if (sc) {
        for (uint32_t i = 0; i < sc->image_count; i++) {
            struct vc4_image *img = (struct vc4_image *)(uintptr_t)sc->images[i];
            if (img) {
                free(img->pixels);
                free(img);
            }
        }
        free(sc);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_GetSwapchainImagesKHR(
    VkDevice device,
    VkSwapchainKHR swapchain,
    uint32_t *pSwapchainImageCount,
    VkImage *pSwapchainImages)
{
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
    VkDevice device,
    VkSwapchainKHR swapchain,
    uint64_t timeout,
    VkSemaphore semaphore,
    VkFence fence,
    uint32_t *pImageIndex)
{
    (void)device;
    (void)timeout;
    (void)semaphore;
    (void)fence;

    struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)swapchain;
    *pImageIndex = sc->current_index;
    sc->current_index = (sc->current_index + 1) % sc->image_count;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_QueuePresentKHR(
    VkQueue queue,
    const VkPresentInfoKHR *pPresentInfo)
{
    (void)queue;

    if (!pPresentInfo || !pfn_xcb_put_image) {
        return VK_SUCCESS;
    }

    for (uint32_t i = 0; i < pPresentInfo->swapchainCount; i++) {
        struct vc4_swapchain *sc = (struct vc4_swapchain *)(uintptr_t)pPresentInfo->pSwapchains[i];
        uint32_t idx = pPresentInfo->pImageIndices[i];
        if (!sc || idx >= sc->image_count) {
            continue;
        }

        struct vc4_surface *surf = sc->surface;
        struct vc4_image *img = (struct vc4_image *)(uintptr_t)sc->images[idx];
        if (!surf || !surf->connection || !img || !img->pixels) {
            continue;
        }

        if (!surf->gc_created && pfn_xcb_generate_id && pfn_xcb_create_gc) {
            surf->gc = pfn_xcb_generate_id(surf->connection);
            pfn_xcb_create_gc(surf->connection, surf->gc, surf->window, 0, NULL);
            surf->gc_created = 1;
        }

        uint32_t byte_len = img->width * img->height * 4;
        pfn_xcb_put_image(
            surf->connection,
            2, /* XCB_IMAGE_FORMAT_Z_PIXMAP */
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

        if (pfn_xcb_flush) {
            pfn_xcb_flush(surf->connection);
        }
    }

    return VK_SUCCESS;
}

/* =========================================================================
 * Memory, Buffers, Images & Views
 * ========================================================================= */
static VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateMemory(
    VkDevice device,
    const VkMemoryAllocateInfo *pAllocateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkDeviceMemory *pMemory)
{
    (void)device;
    (void)pAllocator;

    struct vc4_memory *mem = calloc(1, sizeof(*mem));
    mem->size = pAllocateInfo->allocationSize;
    mem->data = calloc(1, mem->size ? mem->size : 1);
    *pMemory = (VkDeviceMemory)(uintptr_t)mem;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_FreeMemory(
    VkDevice device,
    VkDeviceMemory memory,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    if (mem) {
        free(mem->data);
        free(mem);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_MapMemory(
    VkDevice device,
    VkDeviceMemory memory,
    VkDeviceSize offset,
    VkDeviceSize size,
    VkMemoryMapFlags flags,
    void **ppData)
{
    (void)device;
    (void)size;
    (void)flags;

    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    *ppData = (uint8_t *)mem->data + offset;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_UnmapMemory(
    VkDevice device,
    VkDeviceMemory memory)
{
    (void)device;
    (void)memory;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_FlushMappedMemoryRanges(
    VkDevice device,
    uint32_t count,
    const VkMappedMemoryRange *ranges)
{
    (void)device;
    (void)count;
    (void)ranges;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateBuffer(
    VkDevice device,
    const VkBufferCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkBuffer *pBuffer)
{
    (void)device;
    (void)pAllocator;

    struct vc4_buffer *buf = calloc(1, sizeof(*buf));
    buf->size = pCreateInfo->size;
    *pBuffer = (VkBuffer)(uintptr_t)buf;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyBuffer(
    VkDevice device,
    VkBuffer buffer,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)buffer);
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetBufferMemoryRequirements(
    VkDevice device,
    VkBuffer buffer,
    VkMemoryRequirements *pMemoryRequirements)
{
    (void)device;

    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    pMemoryRequirements->size = buf->size;
    pMemoryRequirements->alignment = 64;
    pMemoryRequirements->memoryTypeBits = 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BindBufferMemory(
    VkDevice device,
    VkBuffer buffer,
    VkDeviceMemory memory,
    VkDeviceSize memoryOffset)
{
    (void)device;

    struct vc4_buffer *buf = (struct vc4_buffer *)(uintptr_t)buffer;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    if (buf && mem) {
        buf->bound_data = (uint8_t *)mem->data + memoryOffset;
    }

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateImage(
    VkDevice device,
    const VkImageCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkImage *pImage)
{
    (void)device;
    (void)pAllocator;

    struct vc4_image *img = calloc(1, sizeof(*img));
    img->width = pCreateInfo->extent.width;
    img->height = pCreateInfo->extent.height;
    img->format = pCreateInfo->format;
    *pImage = (VkImage)(uintptr_t)img;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyImage(
    VkDevice device,
    VkImage image,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    if (img && !img->is_swapchain_image) {
        free(img->pixels);
        free(img);
    }
}

static VKAPI_ATTR void VKAPI_CALL vc4_GetImageMemoryRequirements(
    VkDevice device,
    VkImage image,
    VkMemoryRequirements *pMemoryRequirements)
{
    (void)device;

    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    pMemoryRequirements->size = (VkDeviceSize)img->width * img->height * 4;
    pMemoryRequirements->alignment = 4096;
    pMemoryRequirements->memoryTypeBits = 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BindImageMemory(
    VkDevice device,
    VkImage image,
    VkDeviceMemory memory,
    VkDeviceSize memoryOffset)
{
    (void)device;
    (void)memoryOffset;

    struct vc4_image *img = (struct vc4_image *)(uintptr_t)image;
    struct vc4_memory *mem = (struct vc4_memory *)(uintptr_t)memory;
    img->bound_mem = mem->data;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateImageView(
    VkDevice device,
    const VkImageViewCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkImageView *pView)
{
    (void)device;
    (void)pAllocator;

    struct vc4_image_view *view = calloc(1, sizeof(*view));
    view->image = (struct vc4_image *)(uintptr_t)pCreateInfo->image;
    *pView = (VkImageView)(uintptr_t)view;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyImageView(
    VkDevice device,
    VkImageView imageView,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)imageView);
}

/* =========================================================================
 * RenderPass, Framebuffer, Shaders, Pipelines & Synchronization
 * ========================================================================= */
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateRenderPass(
    VkDevice device,
    const VkRenderPassCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkRenderPass *pRenderPass)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pRenderPass = (VkRenderPass)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyRenderPass(
    VkDevice device,
    VkRenderPass renderPass,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)renderPass);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateFramebuffer(
    VkDevice device,
    const VkFramebufferCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkFramebuffer *pFramebuffer)
{
    (void)device;
    (void)pAllocator;

    struct vc4_framebuffer *fb = calloc(1, sizeof(*fb));
    fb->width = pCreateInfo->width;
    fb->height = pCreateInfo->height;

    if (pCreateInfo->attachmentCount > 0 && pCreateInfo->pAttachments) {
        struct vc4_image_view *view = (struct vc4_image_view *)(uintptr_t)pCreateInfo->pAttachments[0];
        if (view) {
            fb->color_attachment = view->image;
        }
    }

    *pFramebuffer = (VkFramebuffer)(uintptr_t)fb;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyFramebuffer(
    VkDevice device,
    VkFramebuffer framebuffer,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)framebuffer);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateShaderModule(
    VkDevice device,
    const VkShaderModuleCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkShaderModule *pShaderModule)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pShaderModule = (VkShaderModule)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyShaderModule(
    VkDevice device,
    VkShaderModule shaderModule,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)shaderModule);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreatePipelineLayout(
    VkDevice device,
    const VkPipelineLayoutCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkPipelineLayout *pPipelineLayout)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pPipelineLayout = (VkPipelineLayout)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyPipelineLayout(
    VkDevice device,
    VkPipelineLayout pipelineLayout,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)pipelineLayout);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateGraphicsPipelines(
    VkDevice device,
    VkPipelineCache pipelineCache,
    uint32_t createInfoCount,
    const VkGraphicsPipelineCreateInfo *pCreateInfos,
    const VkAllocationCallbacks *pAllocator,
    VkPipeline *pPipelines)
{
    (void)device;
    (void)pipelineCache;
    (void)pAllocator;

    for (uint32_t i = 0; i < createInfoCount; i++) {
        struct vc4_pipeline *pipe = calloc(1, sizeof(*pipe));

        if (pCreateInfos[i].pVertexInputState &&
            pCreateInfos[i].pVertexInputState->vertexBindingDescriptionCount > 0 &&
            pCreateInfos[i].pVertexInputState->pVertexBindingDescriptions) {
            pipe->vertex_stride = pCreateInfos[i].pVertexInputState->pVertexBindingDescriptions[0].stride;
        }

        pPipelines[i] = (VkPipeline)(uintptr_t)pipe;
    }

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyPipeline(
    VkDevice device,
    VkPipeline pipeline,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)pipeline);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateSemaphore(
    VkDevice device,
    const VkSemaphoreCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkSemaphore *pSemaphore)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pSemaphore = (VkSemaphore)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroySemaphore(
    VkDevice device,
    VkSemaphore semaphore,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)semaphore);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateFence(
    VkDevice device,
    const VkFenceCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkFence *pFence)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pFence = (VkFence)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyFence(
    VkDevice device,
    VkFence fence,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)fence);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_WaitForFences(
    VkDevice device,
    uint32_t fenceCount,
    const VkFence *pFences,
    VkBool32 waitAll,
    uint64_t timeout)
{
    (void)device;
    (void)fenceCount;
    (void)pFences;
    (void)waitAll;
    (void)timeout;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_ResetFences(
    VkDevice device,
    uint32_t fenceCount,
    const VkFence *pFences)
{
    (void)device;
    (void)fenceCount;
    (void)pFences;

    return VK_SUCCESS;
}

/* =========================================================================
 * Command Pools & Command Buffers
 * ========================================================================= */
static VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateCommandPool(
    VkDevice device,
    const VkCommandPoolCreateInfo *pCreateInfo,
    const VkAllocationCallbacks *pAllocator,
    VkCommandPool *pCommandPool)
{
    (void)device;
    (void)pCreateInfo;
    (void)pAllocator;

    *pCommandPool = (VkCommandPool)(uintptr_t)calloc(1, 8);
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_DestroyCommandPool(
    VkDevice device,
    VkCommandPool commandPool,
    const VkAllocationCallbacks *pAllocator)
{
    (void)device;
    (void)pAllocator;

    free((void *)(uintptr_t)commandPool);
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_ResetCommandPool(
    VkDevice device,
    VkCommandPool commandPool,
    VkCommandPoolResetFlags flags)
{
    (void)device;
    (void)commandPool;
    (void)flags;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_AllocateCommandBuffers(
    VkDevice device,
    const VkCommandBufferAllocateInfo *pAllocateInfo,
    VkCommandBuffer *pCommandBuffers)
{
    for (uint32_t i = 0; i < pAllocateInfo->commandBufferCount; i++) {
        struct vc4_cmd_buffer *cb = calloc(1, sizeof(*cb));
        set_loader_magic_value(cb);
        cb->device = (struct vc4_device *)device;
        pCommandBuffers[i] = (VkCommandBuffer)cb;
    }

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_FreeCommandBuffers(
    VkDevice device,
    VkCommandPool commandPool,
    uint32_t commandBufferCount,
    const VkCommandBuffer *pCommandBuffers)
{
    (void)device;
    (void)commandPool;

    for (uint32_t i = 0; i < commandBufferCount; i++) {
        free(pCommandBuffers[i]);
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_BeginCommandBuffer(
    VkCommandBuffer commandBuffer,
    const VkCommandBufferBeginInfo *pBeginInfo)
{
    (void)pBeginInfo;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->active_fb = NULL;
    cb->has_clear = 0;
    cb->has_draw = 0;
    cb->vertex_count = 0;
    cb->first_vertex = 0;
    cb->vertex_buf = NULL;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_EndCommandBuffer(
    VkCommandBuffer commandBuffer)
{
    (void)commandBuffer;

    return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL vc4_ResetCommandBuffer(
    VkCommandBuffer commandBuffer,
    VkCommandBufferResetFlags flags)
{
    (void)flags;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->active_fb = NULL;
    cb->has_clear = 0;
    cb->has_draw = 0;

    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdBeginRenderPass(
    VkCommandBuffer commandBuffer,
    const VkRenderPassBeginInfo *pRenderPassBegin,
    VkSubpassContents contents)
{
    (void)contents;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->active_fb = (struct vc4_framebuffer *)(uintptr_t)pRenderPassBegin->framebuffer;

    if (pRenderPassBegin->clearValueCount > 0 && pRenderPassBegin->pClearValues) {
        memcpy(cb->clear_color, pRenderPassBegin->pClearValues[0].color.float32, sizeof(float) * 4);
        cb->has_clear = 1;
    }
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdEndRenderPass(
    VkCommandBuffer commandBuffer)
{
    (void)commandBuffer;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindPipeline(
    VkCommandBuffer commandBuffer,
    VkPipelineBindPoint pipelineBindPoint,
    VkPipeline pipeline)
{
    (void)pipelineBindPoint;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->bound_pipeline = (struct vc4_pipeline *)(uintptr_t)pipeline;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdSetViewport(
    VkCommandBuffer commandBuffer,
    uint32_t firstViewport,
    uint32_t viewportCount,
    const VkViewport *pViewports)
{
    (void)commandBuffer;
    (void)firstViewport;
    (void)viewportCount;
    (void)pViewports;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdSetScissor(
    VkCommandBuffer commandBuffer,
    uint32_t firstScissor,
    uint32_t scissorCount,
    const VkRect2D *pScissors)
{
    (void)commandBuffer;
    (void)firstScissor;
    (void)scissorCount;
    (void)pScissors;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdBindVertexBuffers(
    VkCommandBuffer commandBuffer,
    uint32_t firstBinding,
    uint32_t bindingCount,
    const VkBuffer *pBuffers,
    const VkDeviceSize *pOffsets)
{
    (void)firstBinding;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    if (bindingCount > 0 && pBuffers) {
        cb->vertex_buf = (struct vc4_buffer *)(uintptr_t)pBuffers[0];
        cb->vertex_offset = pOffsets ? pOffsets[0] : 0;
    }
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdPushConstants(
    VkCommandBuffer commandBuffer,
    VkPipelineLayout layout,
    VkShaderStageFlags stageFlags,
    uint32_t offset,
    uint32_t size,
    const void *pValues)
{
    (void)layout;
    (void)stageFlags;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    if (offset + size <= sizeof(cb->push_constants) && pValues) {
        memcpy(cb->push_constants + offset, pValues, size);
        cb->has_push_constants = 1;
    }
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdDraw(
    VkCommandBuffer commandBuffer,
    uint32_t vertexCount,
    uint32_t instanceCount,
    uint32_t firstVertex,
    uint32_t firstInstance)
{
    (void)instanceCount;
    (void)firstInstance;

    struct vc4_cmd_buffer *cb = (struct vc4_cmd_buffer *)commandBuffer;
    cb->has_draw = 1;
    cb->vertex_count = vertexCount;
    cb->first_vertex = firstVertex;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdPipelineBarrier(
    VkCommandBuffer commandBuffer,
    VkPipelineStageFlags srcStageMask,
    VkPipelineStageFlags dstStageMask,
    VkDependencyFlags dependencyFlags,
    uint32_t memoryBarrierCount,
    const VkMemoryBarrier *pMemoryBarriers,
    uint32_t bufferMemoryBarrierCount,
    const VkBufferMemoryBarrier *pBufferMemoryBarriers,
    uint32_t imageMemoryBarrierCount,
    const VkImageMemoryBarrier *pImageMemoryBarriers)
{
    (void)commandBuffer;
    (void)srcStageMask;
    (void)dstStageMask;
    (void)dependencyFlags;
    (void)memoryBarrierCount;
    (void)pMemoryBarriers;
    (void)bufferMemoryBarrierCount;
    (void)pBufferMemoryBarriers;
    (void)imageMemoryBarrierCount;
    (void)pImageMemoryBarriers;
}

static VKAPI_ATTR void VKAPI_CALL vc4_CmdCopyBuffer(
    VkCommandBuffer commandBuffer,
    VkBuffer srcBuffer,
    VkBuffer dstBuffer,
    uint32_t regionCount,
    const VkBufferCopy *pRegions)
{
    (void)commandBuffer;

    struct vc4_buffer *src = (struct vc4_buffer *)(uintptr_t)srcBuffer;
    struct vc4_buffer *dst = (struct vc4_buffer *)(uintptr_t)dstBuffer;

    if (!src || !dst || !src->bound_data || !dst->bound_data) {
        return;
    }

    for (uint32_t i = 0; i < regionCount; i++) {
        memcpy(dst->bound_data + pRegions[i].dstOffset,
               src->bound_data + pRegions[i].srcOffset,
               (size_t)pRegions[i].size);
    }
}

/* =========================================================================
 * ProcAddr Dispatch Tables
 * ========================================================================= */
#define LOOKUP(name) if (strcmp(pName, "vk" #name) == 0) return (PFN_vkVoidFunction)vc4_##name

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vc4_GetDeviceProcAddr(VkDevice device, const char *pName) {
    (void)device;
    if (!pName) return NULL;

    LOOKUP(GetDeviceProcAddr);
    LOOKUP(DestroyDevice);
    LOOKUP(GetDeviceQueue);
    LOOKUP(QueueSubmit);
    LOOKUP(QueueWaitIdle);
    LOOKUP(DeviceWaitIdle);
    LOOKUP(AllocateMemory);
    LOOKUP(FreeMemory);
    LOOKUP(MapMemory);
    LOOKUP(UnmapMemory);
    LOOKUP(FlushMappedMemoryRanges);
    LOOKUP(CreateBuffer);
    LOOKUP(DestroyBuffer);
    LOOKUP(GetBufferMemoryRequirements);
    LOOKUP(BindBufferMemory);
    LOOKUP(CreateImage);
    LOOKUP(DestroyImage);
    LOOKUP(GetImageMemoryRequirements);
    LOOKUP(BindImageMemory);
    LOOKUP(CreateImageView);
    LOOKUP(DestroyImageView);
    LOOKUP(CreateRenderPass);
    LOOKUP(DestroyRenderPass);
    LOOKUP(CreateFramebuffer);
    LOOKUP(DestroyFramebuffer);
    LOOKUP(CreateShaderModule);
    LOOKUP(DestroyShaderModule);
    LOOKUP(CreatePipelineLayout);
    LOOKUP(DestroyPipelineLayout);
    LOOKUP(CreateGraphicsPipelines);
    LOOKUP(DestroyPipeline);
    LOOKUP(CreateSemaphore);
    LOOKUP(DestroySemaphore);
    LOOKUP(CreateFence);
    LOOKUP(DestroyFence);
    LOOKUP(WaitForFences);
    LOOKUP(ResetFences);
    LOOKUP(CreateCommandPool);
    LOOKUP(DestroyCommandPool);
    LOOKUP(ResetCommandPool);
    LOOKUP(AllocateCommandBuffers);
    LOOKUP(FreeCommandBuffers);
    LOOKUP(BeginCommandBuffer);
    LOOKUP(EndCommandBuffer);
    LOOKUP(ResetCommandBuffer);
    LOOKUP(CmdBeginRenderPass);
    LOOKUP(CmdEndRenderPass);
    LOOKUP(CmdBindPipeline);
    LOOKUP(CmdSetViewport);
    LOOKUP(CmdSetScissor);
    LOOKUP(CmdBindVertexBuffers);
    LOOKUP(CmdPushConstants);
    LOOKUP(CmdDraw);
    LOOKUP(CmdPipelineBarrier);
    LOOKUP(CmdCopyBuffer);
    LOOKUP(CreateSwapchainKHR);
    LOOKUP(DestroySwapchainKHR);
    LOOKUP(GetSwapchainImagesKHR);
    LOOKUP(AcquireNextImageKHR);
    LOOKUP(QueuePresentKHR);

    return NULL;
}

PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName) {
    (void)instance;
    if (!pName) return NULL;

    LOOKUP(GetPhysicalDeviceProperties);
    LOOKUP(GetPhysicalDeviceFeatures);
    LOOKUP(GetPhysicalDeviceFormatProperties);
    LOOKUP(GetPhysicalDeviceImageFormatProperties);
    LOOKUP(GetPhysicalDeviceSparseImageFormatProperties);
    LOOKUP(GetPhysicalDeviceMemoryProperties);
    LOOKUP(GetPhysicalDeviceQueueFamilyProperties);
    LOOKUP(EnumerateDeviceExtensionProperties);
    LOOKUP(EnumerateDeviceLayerProperties);
    LOOKUP(CreateDevice);
    LOOKUP(GetPhysicalDeviceXcbPresentationSupportKHR);
    LOOKUP(GetPhysicalDeviceSurfaceSupportKHR);
    LOOKUP(GetPhysicalDeviceSurfaceCapabilitiesKHR);
    LOOKUP(GetPhysicalDeviceSurfaceFormatsKHR);
    LOOKUP(GetPhysicalDeviceSurfacePresentModesKHR);

    return NULL;
}

PUBLIC VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName) {
    if (!pName) return NULL;

if (strcmp(pName, "vkGetInstanceProcAddr") == 0) {
    return (PFN_vkVoidFunction)vk_icdGetInstanceProcAddr;
}
    LOOKUP(EnumerateInstanceVersion);
    LOOKUP(EnumerateInstanceExtensionProperties);
    LOOKUP(EnumerateInstanceLayerProperties);
    LOOKUP(CreateInstance);
    LOOKUP(DestroyInstance);
    LOOKUP(EnumeratePhysicalDevices);
    LOOKUP(CreateXcbSurfaceKHR);
    LOOKUP(DestroySurfaceKHR);

    PFN_vkVoidFunction pdev_fn = vk_icdGetPhysicalDeviceProcAddr(instance, pName);
    if (pdev_fn) return pdev_fn;

    return vc4_GetDeviceProcAddr(NULL, pName);
}
