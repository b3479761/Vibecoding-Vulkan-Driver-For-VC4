#include "vc4_submit.h"
#include <vulkan/vulkan.h>

struct v7_ctx { int fd; uint32_t vs, fs; struct vc4_bo fb_bo, vbo; };
static int v7_boot(struct v7_ctx *c) { c->fd = vc4_open_drm(); c->vs = vc4_shader_bo_alloc(c->fd, vc4_passthrough_vs_qpu, sizeof(vc4_passthrough_vs_qpu)); c->fs = vc4_shader_bo_alloc(c->fd, vc4_solid_fs_qpu, sizeof(vc4_solid_fs_qpu)); return c->fd >= 0; }
static int v7_draw(struct v7_ctx *c, uint32_t n, uint32_t w, uint32_t h, const float *rgba) { return vc4_hw_submit_frame(c->fd, c->fb_bo.handle, c->vs, c->fs, c->vbo.handle, n, w, h, rgba, n > 0); }

===
WIP
===

How to Wire Part 3 into Your Existing vc4_vk-v6.c

Take your existing vc4_vk-v6.c and update these four areas to link against the two headers you already saved:
• Headers & Device State: Include "vc4_submit.h" at the top of the file, store int drm_fd; uint32_t vs_bo; uint32_t fs_bo; inside your device struct, and initialize them in vc4_CreateDevice using vc4_open_drm() and vc4_shader_bo_alloc().
• GEM-Backed Memory (vc4_AllocateMemory / vc4_FreeMemory): Replace host calloc()/free() with vc4_bo_alloc() and vc4_bo_free() so every VkDeviceMemory holds a real struct vc4_bo handle.
• Swapchain & Buffer Handles: Allocate each swapchain image's pixel storage via vc4_bo_alloc() so img carries a valid GEM handle (and mapped pixels pointer for xcb_put_image), and record bo_handle on your buffer struct during vc4_BindBufferMemory.
• Queue Submission (vc4_QueueSubmit): Call vc4_hw_submit_frame() using the framebuffer attachment's BO handle, your shader BO handles, and the bound vertex buffer handle; fall back to rasterize_preview_cube() if drm_fd < 0 or the ioctl returns an error.
Reply "next" for Part 4 of 4 (the compact 6-line QueueSubmit + GCC compile command to build and test vc4_vk-v7.so).
