#ifndef VC4_SUBMIT_H
#define VC4_SUBMIT_H

#include "vc4_hw.h"

/* =========================================================================
 * GL Shader State Record (Matches Broadcom VC4 Hardware Layout)
 * ========================================================================= */

struct __attribute__((packed)) vc4_shader_state_rec {
    uint8_t  flag_bits[2];
    uint8_t  fs_num_uniforms;
    uint8_t  fs_num_varyings;
    uint32_t fs_code_addr;      /* Relocated by kernel using bo_handles */
    uint32_t fs_uniform_addr;   /* Offset in uniforms stream */

    uint16_t vs_num_uniforms;
    uint8_t  vs_attr_array_select;
    uint8_t  vs_total_attr_size;
    uint32_t vs_code_addr;
    uint32_t vs_uniform_addr;

    uint16_t cs_num_uniforms;
    uint8_t  cs_attr_array_select;
    uint8_t  cs_total_attr_size;
    uint32_t cs_code_addr;
    uint32_t cs_uniform_addr;

    /* Vertex Attribute 0 (Position: 4x float32 = 16 bytes) */
    uint32_t attr0_base_addr;   /* Offset into vertex BO */
    uint8_t  attr0_num_bytes;   /* 16 - 1 = 15 */
    uint8_t  attr0_stride;      /* 16 bytes */
    uint8_t  attr0_vs_vpm_offset;
    uint8_t  attr0_cs_vpm_offset;
};

/* =========================================================================
 * Hardware Frame Submission (BCL + RCL + Shader State -> DRM_IOCTL_VC4_SUBMIT_CL)
 * ========================================================================= */

static inline int vc4_hw_submit_frame(
    int drm_fd,
    uint32_t color_bo_handle,
    uint32_t vs_shader_handle,
    uint32_t fs_shader_handle,
    uint32_t vbo_handle,
    uint32_t vertex_count,
    uint32_t width,
    uint32_t height,
    const float clear_color[4],
    int has_draw)
{
    if (drm_fd < 0 || color_bo_handle == 0) return -1;

    uint8_t bin_buf[512];
    uint8_t render_buf[4096];
    uint32_t uniforms[8];
    struct vc4_shader_state_rec srec;

    struct vc4_cl_builder bcl = { .buf = bin_buf, .offset = 0, .capacity = sizeof(bin_buf) };
    struct vc4_cl_builder rcl = { .buf = render_buf, .offset = 0, .capacity = sizeof(render_buf) };

    uint8_t tiles_x = (uint8_t)((width + 63) / 64);
    uint8_t tiles_y = (uint8_t)((height + 63) / 64);
    if (tiles_x == 0) tiles_x = 1;
    if (tiles_y == 0) tiles_y = 1;

    /* BO Handles Table passed to kernel for relocation:
     * [0] = color render target BO
     * [1] = vertex shader QPU BO
     * [2] = fragment shader QPU BO
     * [3] = vertex buffer BO (optional if has_draw) */
    uint32_t bo_handles[4] = { color_bo_handle, vs_shader_handle, fs_shader_handle, vbo_handle };
    uint32_t bo_count = (has_draw && vbo_handle != 0) ? 4 : 3;

    /* 1. Build Binning Control List (BCL) */
    cl_emit_u8(&bcl, VC4_PACKET_TILE_BINNING_MODE_CONFIG);
    cl_emit_u32(&bcl, 0); /* Tile alloc addr (kernel patches) */
    cl_emit_u32(&bcl, 0); /* Tile alloc size (kernel patches) */
    cl_emit_u32(&bcl, 0); /* Tile state addr (kernel patches) */
    cl_emit_u8(&bcl, tiles_x);
    cl_emit_u8(&bcl, tiles_y);
    cl_emit_u8(&bcl, 0x04); /* Auto-init tile state data array */

    cl_emit_u8(&bcl, VC4_PACKET_START_TILE_BINNING);

    cl_emit_u8(&bcl, VC4_PACKET_CLIP_WINDOW);
    cl_emit_u16(&bcl, 0);
    cl_emit_u16(&bcl, 0);
    cl_emit_u16(&bcl, (uint16_t)width);
    cl_emit_u16(&bcl, (uint16_t)height);

    cl_emit_u8(&bcl, VC4_PACKET_CONFIGURATION_BITS);
    cl_emit_u8(&bcl, 0x03); /* Enable forward & reverse facing primitives */
    cl_emit_u8(&bcl, 0x00);
    cl_emit_u8(&bcl, 0x00);

    cl_emit_u8(&bcl, VC4_PACKET_VIEWPORT_OFFSET);
    cl_emit_u16(&bcl, (uint16_t)(width * 8));  /* Fixed-point 12.4 center X */
    cl_emit_u16(&bcl, (uint16_t)(height * 8)); /* Fixed-point 12.4 center Y */

    cl_emit_u8(&bcl, VC4_PACKET_CLIPPER_XY_SCALING);
    cl_emit_f32(&bcl, (float)(width * 8));
    cl_emit_f32(&bcl, (float)(height * 8));

    cl_emit_u8(&bcl, VC4_PACKET_CLIPPER_Z_SCALING);
    cl_emit_f32(&bcl, 0.5f);
    cl_emit_f32(&bcl, 0.5f);

    memset(&srec, 0, sizeof(srec));
    uint32_t srec_count = 0;
    uint32_t uniforms_bytes = 0;

    if (has_draw && vertex_count > 0 && vs_shader_handle && fs_shader_handle && vbo_handle) {
        /* Pack solid RGBA color uniform (white/cyan highlight) */
        uniforms[0] = 0xFF00FF88u;
        uniforms_bytes = sizeof(uint32_t);

        srec.flag_bits[0] = 0x01; /* Fragment shader uses single thread / standard mode */
        srec.fs_num_uniforms = 1;
        srec.fs_num_varyings = 0;
        srec.fs_code_addr = 0;    /* Relocated from bo_handles[2] */
        srec.fs_uniform_addr = 0;

        srec.vs_num_uniforms = 0;
        srec.vs_attr_array_select = 0x01; /* Attribute 0 active */
        srec.vs_total_attr_size = 16;
        srec.vs_code_addr = 0;    /* Relocated from bo_handles[1] */

        srec.cs_num_uniforms = 0;
        srec.cs_attr_array_select = 0x01;
        srec.cs_total_attr_size = 16;
        srec.cs_code_addr = 0;    /* Relocated from bo_handles[1] */

        srec.attr0_base_addr = 0; /* Relocated from bo_handles[3] */
        srec.attr0_num_bytes = 15;
        srec.attr0_stride = 16;
        srec.attr0_vs_vpm_offset = 0;
        srec.attr0_cs_vpm_offset = 0;

        srec_count = 1;

        cl_emit_u8(&bcl, VC4_PACKET_GL_SHADER_STATE);
        cl_emit_u32(&bcl, 0x01); /* 1 active attribute */

        cl_emit_u8(&bcl, VC4_PACKET_GL_ARRAY_PRIMITIVE);
        cl_emit_u8(&bcl, 4);     /* TRIANGLES mode */
        cl_emit_u32(&bcl, vertex_count);
        cl_emit_u32(&bcl, 0);    /* Start vertex index */
    }

    cl_emit_u8(&bcl, VC4_PACKET_FLUSH_ALL);
    cl_emit_u8(&bcl, VC4_PACKET_HALT);

    /* 2. Build Rendering Control List (RCL) */
    uint8_t r = (uint8_t)(clear_color[0] * 255.0f);
    uint8_t g = (uint8_t)(clear_color[1] * 255.0f);
    uint8_t b = (uint8_t)(clear_color[2] * 255.0f);
    uint8_t a = (uint8_t)(clear_color[3] * 255.0f);
    uint32_t packed_clear = ((uint32_t)a << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;

    cl_emit_u8(&rcl, VC4_PACKET_CLEAR_COLORS);
    cl_emit_u32(&rcl, packed_clear);
    cl_emit_u32(&rcl, packed_clear);
    cl_emit_u32(&rcl, 0x00FFFFFF); /* Clear Z */
    cl_emit_u8(&rcl, 0);           /* Clear Stencil */

    cl_emit_u8(&rcl, VC4_PACKET_TILE_RENDERING_MODE_CONFIG);
    cl_emit_u32(&rcl, 0); /* Memory address (patched by kernel from color_write) */
    cl_emit_u16(&rcl, (uint16_t)width);
    cl_emit_u16(&rcl, (uint16_t)height);
    cl_emit_u16(&rcl, (VC4_RENDER_CONFIG_FORMAT_RGBA8888 << 2) | (VC4_TILING_FORMAT_LINEAR << 6));

    /* Iterate over every 64x64 tile and store resolved color buffer */
    for (uint8_t y = 0; y < tiles_y; y++) {
        for (uint8_t x = 0; x < tiles_x; x++) {
            cl_emit_u8(&rcl, VC4_PACKET_TILE_COORDINATES);
            cl_emit_u8(&rcl, x);
            cl_emit_u8(&rcl, y);

            uint8_t is_last = (x == tiles_x - 1) && (y == tiles_y - 1);
            cl_emit_u8(&rcl, is_last
                ? VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER_EXT
                : VC4_PACKET_STORE_MULTI_SAMPLE_RESOLVED_TILE_COLOR_BUFFER);
        }
    }

    /* 3. Populate & Execute DRM_IOCTL_VC4_SUBMIT_CL */
    struct drm_vc4_submit_cl submit;
    memset(&submit, 0, sizeof(submit));
    submit.bin_cl = (uintptr_t)bin_buf;
    submit.bin_cl_size = bcl.offset;
    submit.render_cl = (uintptr_t)render_buf;
    submit.render_cl_size = rcl.offset;
    submit.shader_rec = srec_count ? (uintptr_t)&srec : 0;
    submit.shader_rec_size = srec_count ? sizeof(srec) : 0;
    submit.shader_rec_count = srec_count;
    submit.uniforms = uniforms_bytes ? (uintptr_t)uniforms : 0;
    submit.uniforms_size = uniforms_bytes;
    submit.bo_handles = (uintptr_t)bo_handles;
    submit.bo_handle_count = bo_count;
    submit.width = (uint16_t)width;
    submit.height = (uint16_t)height;
    submit.min_x_tile = 0;
    submit.min_y_tile = 0;
    submit.max_x_tile = tiles_x - 1;
    submit.max_y_tile = tiles_y - 1;

    submit.color_write.hindex = 0; /* bo_handles[0] = color_bo_handle */
    submit.color_write.offset = 0;
    submit.color_write.bits = (VC4_RENDER_CONFIG_FORMAT_RGBA8888 << 2) | (VC4_TILING_FORMAT_LINEAR << 6);

    submit.clear_color[0] = packed_clear;
    submit.clear_color[1] = packed_clear;
    submit.clear_z = 0x00FFFFFF;

    int ret = ioctl(drm_fd, DRM_IOCTL_VC4_SUBMIT_CL, &submit);
    if (ret == 0) {
        struct drm_vc4_wait_bo wait_req = {
            .handle = color_bo_handle,
            .timeout_ns = 1000000000ULL /* 1 second */
        };
        ioctl(drm_fd, DRM_IOCTL_VC4_WAIT_BO, &wait_req);
    }
    return ret;
}

#endif /* VC4_SUBMIT_H */
