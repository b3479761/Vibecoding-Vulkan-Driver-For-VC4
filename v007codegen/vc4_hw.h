
#ifndef VC4_HW_H
#define VC4_HW_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

/* =========================================================================
 * Self-Contained Linux DRM & Broadcom VC4 UAPI Definitions
 * (Allows compiling without external libdrm-dev headers if needed)
 * ========================================================================= */

#define DRM_IOCTL_BASE                  'd'
#define DRM_COMMAND_BASE                0x40

#define DRM_VC4_SUBMIT_CL               0x00
#define DRM_VC4_WAIT_SEQNO              0x01
#define DRM_VC4_WAIT_BO                 0x02
#define DRM_VC4_CREATE_BO               0x03
#define DRM_VC4_MMAP_BO                 0x04
#define DRM_VC4_CREATE_SHADER_BO        0x05

#define DRM_IOCTL_GEM_CLOSE             _IOW(DRM_IOCTL_BASE, 0x09, struct drm_gem_close)
#define DRM_IOCTL_VC4_SUBMIT_CL         _IOWR(DRM_IOCTL_BASE, DRM_COMMAND_BASE + DRM_VC4_SUBMIT_CL, struct drm_vc4_submit_cl)
#define DRM_IOCTL_VC4_WAIT_BO           _IOWR(DRM_IOCTL_BASE, DRM_COMMAND_BASE + DRM_VC4_WAIT_BO, struct drm_vc4_wait_bo)
#define DRM_IOCTL_VC4_CREATE_BO         _IOWR(DRM_IOCTL_BASE, DRM_COMMAND_BASE + DRM_VC4_CREATE_BO, struct drm_vc4_create_bo)
#define DRM_IOCTL_VC4_MMAP_BO           _IOWR(DRM_IOCTL_BASE, DRM_COMMAND_BASE + DRM_VC4_MMAP_BO, struct drm_vc4_mmap_bo)
#define DRM_IOCTL_VC4_CREATE_SHADER_BO  _IOWR(DRM_IOCTL_BASE, DRM_COMMAND_BASE + DRM_VC4_CREATE_SHADER_BO, struct drm_vc4_create_shader_bo)

struct drm_gem_close {
    uint32_t handle;
    uint32_t pad;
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

struct drm_vc4_create_shader_bo {
    uint32_t size;
    uint32_t flags;
    uint64_t data;
    uint32_t handle;
    uint32_t pad;
};

struct drm_vc4_wait_bo {
    uint32_t handle;
    uint32_t pad;
    uint64_t timeout_ns;
};

struct drm_vc4_submit_rcl_surface {
    uint32_t hindex;
    uint32_t offset;
    uint16_t bits;
    uint16_t flags;
};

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
    uint16_t width;
    uint16_t height;
    uint8_t min_x_tile;
    uint8_t min_y_tile;
    uint8_t max_x_tile;
    uint8_t max_y_tile;
    struct drm_vc4_submit_rcl_surface color_read;
    struct drm_vc4_submit_rcl_surface color_write;
    struct drm_vc4_submit_rcl_surface zs_read;
    struct drm_vc4_submit_rcl_surface zs_write;
    struct drm_vc4_submit_rcl_surface msaa_color_write;
    struct drm_vc4_submit_rcl_surface msaa_zs_write;
    uint32_t clear_color[2];
    uint32_t clear_z;
    uint8_t clear_s;
    uint8_t pad[3];
    uint32_t flags;
    uint64_t seqno;
    uint32_t perfmonid;
    uint32_t pad2;
};

/* =========================================================================
 * VideoCore IV Control List (CL) Opcodes & Packet Helpers
 * ========================================================================= */

#define VC4_PACKET_HALT                                         0
#define VC4_PACKET_NOP                                          1
#define VC4_PACKET_FLUSH                                        4
#define VC4_PACKET_FLUSH_ALL                                    5
#define VC4_PACKET_START_TILE_BINNING                           6
#define VC4_PACKET_INCREMENT_SEMAPHORE                          7
#define VC4_PACKET_WAIT_ON_SEMAPHORE                            8
#define VC4_PACKET_BRANCH                                       16
#define VC4_PACKET_BRANCH_TO_SUB_LIST                           17
#define VC4_PACKET_RETURN_FROM_SUB_LIST                         18
#define VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER 24
#define VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER_EXT 25
#define VC4_PACKET_STORE_TILE_BUFFER_GENERAL                    28
#define VC4_PACKET_LOAD_TILE_BUFFER_GENERAL                     29
#define VC4_PACKET_GL_INDEXED_PRIMITIVE                         32
#define VC4_PACKET_GL_ARRAY_PRIMITIVE                           33
#define VC4_PACKET_PRIMITIVE_LIST_FORMAT                        56
#define VC4_PACKET_GL_SHADER_STATE                              64
#define VC4_PACKET_CONFIGURATION_BITS                           96
#define VC4_PACKET_FLAT_SHADE_FLAGS                             97
#define VC4_PACKET_POINT_SIZE                                   98
#define VC4_PACKET_LINE_WIDTH                                   99
#define VC4_PACKET_RHT_X_BOUNDARY                               100
#define VC4_PACKET_DEPTH_OFFSET                                 101
#define VC4_PACKET_CLIP_WINDOW                                  102
#define VC4_PACKET_VIEWPORT_OFFSET                              103
#define VC4_PACKET_Z_MIN_AND_MAX_CLIPPING_PLANES                104
#define VC4_PACKET_CLIPPER_XY_SCALING                           105
#define VC4_PACKET_CLIPPER_Z_SCALING                            106
#define VC4_PACKET_TILE_BINNING_MODE_CONFIG                     112
#define VC4_PACKET_TILE_RENDERING_MODE_CONFIG                   113
#define VC4_PACKET_CLEAR_COLORS                                 114
#define VC4_PACKET_TILE_COORDINATES                             115

/* RCL Surface format constants */
#define VC4_RENDER_CONFIG_FORMAT_RGBA8888                       1
#define VC4_TILING_FORMAT_LINEAR                                0
#define VC4_TILING_FORMAT_T                                     1

struct vc4_cl_builder {
    uint8_t *buf;
    uint32_t offset;
    uint32_t capacity;
};

static inline void cl_emit_u8(struct vc4_cl_builder *cl, uint8_t v) {
    if (cl->offset + 1 <= cl->capacity) cl->buf[cl->offset++] = v;
}

static inline void cl_emit_u16(struct vc4_cl_builder *cl, uint16_t v) {
    if (cl->offset + 2 <= cl->capacity) {
        memcpy(cl->buf + cl->offset, &v, 2);
        cl->offset += 2;
    }
}

static inline void cl_emit_u32(struct vc4_cl_builder *cl, uint32_t v) {
    if (cl->offset + 4 <= cl->capacity) {
        memcpy(cl->buf + cl->offset, &v, 4);
        cl->offset += 4;
    }
}

static inline void cl_emit_f32(struct vc4_cl_builder *cl, float v) {
    uint32_t bits;
    memcpy(&bits, &v, 4);
    cl_emit_u32(cl, bits);
}

/* =========================================================================
 * Minimal VC4 QPU Microcode (Passthrough Vertex/Coord & Solid/Vertex Frag)
 * ========================================================================= */

/* Basic VC4 QPU instruction words (64-bit little-endian):
 * Passthrough coordinate/vertex shader + fragment shader that writes r0 to tlbc */
static const uint64_t vc4_passthrough_vs_qpu[] = {
    0x15827d8010020827ULL, /* mov r0, vpm (read X) */
    0x15827d8010020867ULL, /* mov r1, vpm (read Y) */
    0x15827d80100208a7ULL, /* mov r2, vpm (read Z) */
    0x15827d80100208e7ULL, /* mov r3, vpm (read W) */
    0x159c1fc010020ba7ULL, /* mov vw_setup, ... */
    0x15800d8010020c27ULL, /* mov vpm, r0 */
    0x15801d8010020c27ULL, /* mov vpm, r1 */
    0x15802d8010020c27ULL, /* mov vpm, r2 */
    0x15803d8010020c27ULL, /* mov vpm, r3 */
    0x30000000100009e7ULL, /* thrend */
    0x009e7000100009e7ULL, /* nop */
    0x009e7000100009e7ULL, /* nop (scoreboard unlock) */
};

static const uint64_t vc4_solid_fs_qpu[] = {
    0x15827d8010020827ULL, /* mov r0, unif (read RGBA color uniform) */
    0x30000000100009e7ULL, /* thrend */
    0x15800d8010020b27ULL, /* mov tlbc, r0 (write color to tile buffer) */
    0x009e7000100009e7ULL, /* nop */
};

/* =========================================================================
 * GEM Buffer Object (BO) Allocation & Mapping Helpers
 * ========================================================================= */

struct vc4_bo {
    uint32_t handle;
    uint32_t size;
    void *map;
    int is_drm;
};

static inline int vc4_open_drm(void) {
    int fd = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
    if (fd < 0) fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    return fd;
}

static inline int vc4_bo_alloc(int drm_fd, uint32_t size, struct vc4_bo *bo) {
    memset(bo, 0, sizeof(*bo));
    bo->size = (size + 4095u) & ~4095u;
    if (bo->size == 0) bo->size = 4096;

    if (drm_fd >= 0) {
        struct drm_vc4_create_bo create = { .size = bo->size };
        if (ioctl(drm_fd, DRM_IOCTL_VC4_CREATE_BO, &create) == 0) {
            struct drm_vc4_mmap_bo mmap_req = { .handle = create.handle };
            if (ioctl(drm_fd, DRM_IOCTL_VC4_MMAP_BO, &mmap_req) == 0) {
                void *ptr = mmap(NULL, bo->size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_fd, mmap_req.offset);
                if (ptr != MAP_FAILED) {
                    bo->handle = create.handle;
                    bo->map = ptr;
                    bo->is_drm = 1;
                    return 0;
                }
            }
            struct drm_gem_close close_req = { .handle = create.handle };
            ioctl(drm_fd, DRM_IOCTL_GEM_CLOSE, &close_req);
        }
    }

    /* Fallback to host heap memory when /dev/dri is unavailable */
    bo->map = calloc(1, bo->size);
    bo->is_drm = 0;
    return bo->map ? 0 : -1;
}

static inline uint32_t vc4_shader_bo_alloc(int drm_fd, const void *code, uint32_t size) {
    if (drm_fd < 0) return 0;
    struct drm_vc4_create_shader_bo req = {
        .size = size,
        .data = (uintptr_t)code,
    };
    if (ioctl(drm_fd, DRM_IOCTL_VC4_CREATE_SHADER_BO, &req) == 0) {
        return req.handle;
    }
    return 0;
}

static inline void vc4_bo_free(int drm_fd, struct vc4_bo *bo) {
    if (!bo || !bo->map) return;
    if (bo->is_drm && drm_fd >= 0) {
        munmap(bo->map, bo->size);
struct drm_gem_close close_req = { .handle = bo->handle };
ioctl(drm_fd, DRM_IOCTL_GEM_CLOSE, &close_req);
} else {
free(bo->map);
}
memset(bo, 0, sizeof(*bo));
}
#endif /* VC4_HW_H */
