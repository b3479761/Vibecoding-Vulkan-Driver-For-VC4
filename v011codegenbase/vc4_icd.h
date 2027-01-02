/* ============================================================================
 * File Metadata & Build / Driver Controls
 * ============================================================================
 * File: vc4_icd.h
 * Version: 1.4.0-extended
 * Standard: Vulkan 1.0 / 1.1 ICD Interface (Khronos vk_icd.h ABI v5+)
 * Target SoC: Broadcom BCM2835 / BCM2836 / BCM2837 / BCM2710 (VideoCore IV V3D 2.1)
 * Kernel ABI: Linux DRM/KMS vc4 driver (drivers/gpu/drm/vc4)
 * License: MIT / Mesa-compatible Permissive Open Source License
 * Description: Core header defining hardware limits, Linux DRM IOCTLs,
 *              Hardware Control List (CL) opcodes, dispatchable/non-dispatchable
 *              ICD objects, extended file metadata, runtime controls, QPU shader
 *              compiler interfaces, WSI swapchain/surface structures, inline CL
 *              packet emitters, performance counters, and driver prototypes.
 * ============================================================================ */

#ifndef VC4_ICD_H
#define VC4_ICD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * File Metadata & ICD Manifest Identification Macros
 * ============================================================================ */
#define VC4_ICD_FILE_NAME                "vc4_icd.h"
#define VC4_ICD_DRIVER_NAME              "Broadcom VideoCore IV Vulkan ICD"
#define VC4_ICD_DRIVER_SHORT_NAME        "vc4-vk"
#define VC4_ICD_VENDOR_ID                0x14E4  /* Broadcom Inc. PCI/USB Vendor ID */
#define VC4_ICD_DEVICE_ID_BCM2835        0x2835  /* VideoCore IV (RPi 1 / Zero / Zero W) */
#define VC4_ICD_DEVICE_ID_BCM2836        0x2836  /* VideoCore IV (RPi 2) */
#define VC4_ICD_DEVICE_ID_BCM2837        0x2837  /* VideoCore IV (RPi 3 / 3B+ / CM3) */
#define VC4_ICD_VERSION_MAJOR            1
#define VC4_ICD_VERSION_MINOR            4
#define VC4_ICD_VERSION_PATCH            0
#define VC4_ICD_DRIVER_VERSION           VK_MAKE_VERSION(VC4_ICD_VERSION_MAJOR, VC4_ICD_VERSION_MINOR, VC4_ICD_VERSION_PATCH)
#define VC4_ICD_SUPPORTED_API_VERSION    VK_API_VERSION_1_0
#define VC4_ICD_LOADER_INTERFACE_VER     5
#define VC4_ICD_MANIFEST_FORMAT_VER      "1.0.0"
#define VC4_ICD_STRUCT_ABI_MAGIC         0x56433449U /* 'VC4I' */
#define VC4_ICD_STRUCT_ABI_VERSION       0x00010400U

/* Build & Compiler Metadata Macros */
#ifndef VC4_BUILD_GIT_HASH
#define VC4_BUILD_GIT_HASH               "unknown-rev"
#endif
#ifndef VC4_BUILD_TIMESTAMP
#define VC4_BUILD_TIMESTAMP              __DATE__ " " __TIME__
#endif
#ifndef VC4_BUILD_TYPE
#define VC4_BUILD_TYPE                   "Release"
#endif

/* ============================================================================
 * Driver Runtime Controls, Debug Flags & Feature Toggles
 * ============================================================================ */
#define VC4_CTRL_FLAG_NONE               0x00000000U
#define VC4_CTRL_FLAG_ENABLE_VALIDATION  (1U << 0)  /* Enable internal ICD parameter checks */
#define VC4_CTRL_FLAG_DUMP_BIN_CL        (1U << 1)  /* Dump Binning Control List packets */
#define VC4_CTRL_FLAG_DUMP_RENDER_CL     (1U << 2)  /* Dump Rendering Control List packets */
#define VC4_CTRL_FLAG_DUMP_QPU_SHADERS   (1U << 3)  /* Disassemble/dump compiled QPU shaders */
#define VC4_CTRL_FLAG_FORCE_LINEAR_TILING (1U << 4) /* Disable T-tiling and force raster linear */
#define VC4_CTRL_FLAG_FORCE_USERLAND_SIM (1U << 5)  /* Bypass DRM ioctls with software simulation */
#define VC4_CTRL_FLAG_ENABLE_PERFMON     (1U << 6)  /* Attach hardware performance counters */
#define VC4_CTRL_FLAG_SYNC_ON_SUBMIT     (1U << 7)  /* Force synchronous wait after every submit */
#define VC4_CTRL_FLAG_DISABLE_EARLY_Z    (1U << 8)  /* Disable hardware early-Z depth testing */
#define VC4_CTRL_FLAG_TRACE_IOCTLS       (1U << 9)  /* Log all DRM_IOCTL_VC4_* calls & return codes */
#define VC4_CTRL_FLAG_DUMP_SPIRV_IR      (1U << 10) /* Dump incoming SPIR-V / NIR intermediate IR */
#define VC4_CTRL_FLAG_DISABLE_TMU_CACHE  (1U << 11) /* Force Texture Memory Unit cache flushes */
#define VC4_CTRL_FLAG_FORCE_MSAA_4X      (1U << 12) /* Override render passes to 4x MSAA tile mode */
#define VC4_CTRL_FLAG_BO_POISON_ON_FREE  (1U << 13) /* Fill freed BO mappings with 0xDEADBEEF */
#define VC4_CTRL_FLAG_STRICT_FENCE_CHECK (1U << 14) /* Validate sequence numbers on every wait */
#define VC4_CTRL_FLAG_EMIT_SYNC_MARKERS  (1U << 15) /* Insert NOP semaphore markers in CL streams */

/* File & Driver Control Operations (for vc4_driver_control) */
enum vc4_control_op {
    VC4_CTRL_OP_GET_METADATA         = 0,
    VC4_CTRL_OP_SET_FLAGS            = 1,
    VC4_CTRL_OP_CLEAR_FLAGS          = 2,
    VC4_CTRL_OP_GET_STATS            = 3,
    VC4_CTRL_OP_RESET_STATS          = 4,
    VC4_CTRL_OP_FLUSH_ALL_QUEUES     = 5,
    VC4_CTRL_OP_DUMP_HANG_STATE      = 6,
    VC4_CTRL_OP_SET_LOG_LEVEL        = 7,
    VC4_CTRL_OP_SET_LOG_STREAM       = 8,
    VC4_CTRL_OP_SET_TIMEOUT_NS       = 9,
    VC4_CTRL_OP_RELOAD_ENV_CONTROLS  = 10,
    VC4_CTRL_OP_VALIDATE_ABI         = 11,
    VC4_CTRL_OP_GET_HW_CAPS          = 12,
    VC4_CTRL_OP_TOGGLE_PERFMON       = 13,
};

enum vc4_log_level {
    VC4_LOG_NONE  = 0,
    VC4_LOG_ERROR = 1,
    VC4_LOG_WARN  = 2,
    VC4_LOG_INFO  = 3,
    VC4_LOG_DEBUG = 4,
    VC4_LOG_TRACE = 5,
};

enum vc4_log_category {
    VC4_LOG_CAT_GENERAL   = (1U << 0),
    VC4_LOG_CAT_IOCTL     = (1U << 1),
    VC4_LOG_CAT_CL_EMIT   = (1U << 2),
    VC4_LOG_CAT_SHADER    = (1U << 3),
    VC4_LOG_CAT_MEMORY    = (1U << 4),
    VC4_LOG_CAT_WSI       = (1U << 5),
    VC4_LOG_CAT_SYNC      = (1U << 6),
    VC4_LOG_CAT_PERFMON   = (1U << 7),
    VC4_LOG_CAT_ALL       = 0xFFFFFFFFU,
};

struct vc4_file_metadata {
    const char *file_name;
    const char *driver_name;
    const char *driver_short_name;
    const char *manifest_version;
    const char *git_revision;
    const char *build_type;
    const char *build_date;
    const char *build_time;
    uint32_t    vendor_id;
    uint32_t    device_id;
    uint32_t    driver_version;
    uint32_t    vulkan_api_version;
    uint32_t    icd_interface_version;
    uint32_t    abi_magic;
    uint32_t    struct_abi_checksum;
    size_t      header_struct_footprint;
};

struct vc4_driver_telemetry {
    uint64_t total_bo_allocated;
    uint64_t total_bo_freed;
    uint64_t active_bo_count;
    uint64_t active_bo_bytes;
    uint64_t peak_bo_bytes;
    uint64_t cl_submissions;
    uint64_t bin_cl_bytes_emitted;
    uint64_t render_cl_bytes_emitted;
    uint64_t draw_calls_recorded;
    uint64_t indexed_draw_calls;
    uint64_t pipeline_binds;
    uint64_t shader_compilations;
    uint64_t ioctl_calls;
    uint64_t ioctl_errors;
    uint64_t fence_waits;
    uint64_t gpu_hang_recoveries;
};

struct vc4_driver_controls {
    uint32_t                    active_flags;
    enum vc4_log_level          log_level;
    uint32_t                    log_category_mask;
    uint64_t                    default_timeout_ns;
    uint32_t                    max_cl_dump_bytes;
    uint32_t                    max_bo_allocation_mb;
    uint32_t                    active_perfmon_id;
    uint32_t                    bo_poison_pattern;
    bool                        strict_abi_check;
    bool                        colorize_logs;
    char                        hang_dump_dir[128];
    FILE                       *log_stream;
    struct vc4_driver_telemetry telemetry;
};

/* ============================================================================
 * Hardware & Implementation Limits
 * ============================================================================ */
#define VC4_MAX_BO_HANDLES               64
#define VC4_CL_BUFFER_SIZE               (32 * 1024)
#define VC4_SHADER_REC_BUFFER_SIZE       (8 * 1024)
#define VC4_UNIFORM_BUFFER_SIZE          (16 * 1024)
#define VC4_MAX_VERTEX_ATTRIBS           8
#define VC4_MAX_COLOR_ATTACHMENTS        1
#define VC4_MAX_DESCRIPTOR_SETS          4
#define VC4_MAX_PUSH_CONSTANTS_SIZE      128
#define VC4_MAX_TEXTURE_UNITS            8
#define VC4_MAX_VIEWPORTS                1
#define VC4_MAX_SCISSORS                 1
#define VC4_MAX_MIP_LEVELS               12
#define VC4_MAX_ARRAY_LAYERS             1
#define VC4_MAX_SWAPCHAIN_IMAGES         3
#define VC4_TILE_WIDTH                   64
#define VC4_TILE_HEIGHT                  64
#define VC4_MSAA_TILE_WIDTH              32
#define VC4_MSAA_TILE_HEIGHT             32
#define VC4_BIN_TILE_ALLOC_BLOCK_SIZE    256
#define VC4_QPU_INST_SIZE                8    /* 64-bit QPU instructions */
#define VC4_QPU_MAX_INSTRUCTIONS         2048
#define VC4_MAX_PERFMON_COUNTERS         16
#define VC4_DEFAULT_WAIT_TIMEOUT_NS      5000000000ULL /* 5 seconds */

/* ============================================================================
 * Linux DRM / Broadcom VC4 IOCTL Definitions & Flags
 * ============================================================================ */
#define VC4_DRM_IOCTL_BASE               'd'
#define VC4_COMMAND_BASE                 0x40

#define DRM_VC4_SUBMIT_CL                0x00
#define DRM_VC4_WAIT_SEQNO               0x01
#define DRM_VC4_WAIT_BO                  0x02
#define DRM_VC4_CREATE_BO                0x03
#define DRM_VC4_MMAP_BO                  0x04
#define DRM_VC4_CREATE_SHADER_BO         0x05
#define DRM_VC4_GET_HANG_STATE           0x06
#define DRM_VC4_GET_PARAM                0x07
#define DRM_VC4_LABEL_BO                 0x08
#define DRM_VC4_SET_TILING               0x09
#define DRM_VC4_GET_TILING               0x0a
#define DRM_VC4_PERFMON_CREATE           0x0b
#define DRM_VC4_PERFMON_DESTROY          0x0c
#define DRM_VC4_PERFMON_GET_VALUES       0x0d
#define DRM_VC4_GEM_MADVISE              0x0e

/* Submit CL Flags */
#define VC4_SUBMIT_CL_USE_CLEAR_COLOR            (1 << 0)
#define VC4_SUBMIT_CL_FIXED_RCL_ORDER            (1 << 1)
#define VC4_SUBMIT_CL_RCL_ORDER_INCREASING_X     (1 << 2)
#define VC4_SUBMIT_CL_RCL_ORDER_INCREASING_Y     (1 << 3)

/* GEM Madvise Flags */
#define VC4_MADV_WILLNEED                0
#define VC4_MADV_DONTNEED                1
#define __VC4_MADV_PURGED                2

/* DRM VC4 Get Param IDs */
#define DRM_VC4_PARAM_V3D_IDENT0                 0
#define DRM_VC4_PARAM_V3D_IDENT1                 1
#define DRM_VC4_PARAM_V3D_IDENT2                 2
#define DRM_VC4_PARAM_SUPPORTS_BRANCHES          3
#define DRM_VC4_PARAM_SUPPORTS_ETC1              4
#define DRM_VC4_PARAM_SUPPORTS_THREADED_FS       5
#define DRM_VC4_PARAM_SUPPORTS_FIXED_RCL_ORDER   6
#define DRM_VC4_PARAM_SUPPORTS_MADVISE           7
#define DRM_VC4_PARAM_SUPPORTS_PERFMON           8

/* Tiling Formats */
#define DRM_FORMAT_MOD_LINEAR                    0
#define DRM_FORMAT_MOD_BROADCOM_VC4_T_TILED      1

/* V3D Hardware Performance Counter Event IDs */
enum vc4_perfmon_event {
    VC4_PERFCNT_FEP_VALID_PRIMS_NO_RENDER        = 0,
    VC4_PERFCNT_FEP_VALID_PRIMS_RENDER           = 1,
    VC4_PERFCNT_FEP_CLIPPED_QUADS                = 2,
    VC4_PERFCNT_FEP_VALID_QUADS                  = 3,
    VC4_PERFCNT_TLB_QUADS_NOT_PASSING_STENCIL    = 4,
    VC4_PERFCNT_TLB_QUADS_NOT_PASSING_Z_AND_ST   = 5,
    VC4_PERFCNT_TLB_QUADS_PASSING_Z_AND_ST       = 6,
    VC4_PERFCNT_TLB_QUADS_ZERO_COVERAGE          = 7,
    VC4_PERFCNT_TLB_QUADS_NON_ZERO_COVERAGE      = 8,
    VC4_PERFCNT_TLB_QUADS_WRITTEN_TO_COLOR_BUF   = 9,
    VC4_PERFCNT_PTB_PRIMS_VIEWPORT_DISCARDED     = 10,
    VC4_PERFCNT_PTB_PRIMS_NEEDS_CLIPPING         = 11,
    VC4_PERFCNT_PSE_PRIMS_REVERSED               = 12,
    VC4_PERFCNT_QPU_TOTAL_IDLE_CYCLES            = 13,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_VERTEX_SHD  = 14,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_FRAG_SHD    = 15,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_EXEC_VALID  = 16,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_WAITING_TMU = 17,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_WAITING_SB  = 18,
    VC4_PERFCNT_QPU_TOTAL_CLK_CYCLES_WAITING_VPM = 19,
    VC4_PERFCNT_QPU_TOTAL_INST_CACHE_HITS        = 20,
    VC4_PERFCNT_QPU_TOTAL_INST_CACHE_MISSES      = 21,
    VC4_PERFCNT_QPU_TOTAL_UNIFORM_CACHE_HITS     = 22,
    VC4_PERFCNT_QPU_TOTAL_UNIFORM_CACHE_MISSES   = 23,
    VC4_PERFCNT_TMU_TOTAL_TEXT_QUADS_PROCESSED   = 24,
    VC4_PERFCNT_TMU_TOTAL_TEXT_CACHE_MISSES      = 25,
    VC4_PERFCNT_VPM_TOTAL_CLK_CYCLES_VDW_STALLED = 26,
    VC4_PERFCNT_VPM_TOTAL_CLK_CYCLES_VCD_STALLED = 27,
    VC4_PERFCNT_L2C_TOTAL_L2_CACHE_HITS          = 28,
    VC4_PERFCNT_L2C_TOTAL_L2_CACHE_MISSES        = 29,
};

/* VC4 Hardware Control List (CL) Packet Opcodes */
enum vc4_cl_opcode {
    VC4_PACKET_HALT                          = 0,
    VC4_PACKET_NOP                           = 1,
    VC4_PACKET_FLUSH                         = 4,
    VC4_PACKET_FLUSH_ALL                     = 5,
    VC4_PACKET_START_TILE_BINNING            = 6,
    VC4_PACKET_INCREMENT_SEMAPHORE           = 7,
    VC4_PACKET_WAIT_ON_SEMAPHORE             = 8,
    VC4_PACKET_BRANCH                        = 16,
    VC4_PACKET_BRANCH_TO_SUB_LIST            = 17,
    VC4_PACKET_RETURN_FROM_SUB_LIST          = 18,
    VC4_PACKET_STORE_MS_TILE_BUFFER          = 24,
    VC4_PACKET_STORE_MS_TILE_BUFFER_AND_EOF  = 25,
    VC4_PACKET_STORE_FULL_RES_TILE_BUFFER    = 26,
    VC4_PACKET_LOAD_FULL_RES_TILE_BUFFER     = 27,
    VC4_PACKET_STORE_TILE_BUFFER_GENERAL     = 28,
    VC4_PACKET_LOAD_TILE_BUFFER_GENERAL      = 29,
    VC4_PACKET_GL_INDEXED_PRIMITIVE          = 32,
    VC4_PACKET_GL_ARRAY_PRIMITIVE            = 33,
    VC4_PACKET_COMPRESSED_PRIMITIVE          = 48,
    VC4_PACKET_CLIPPED_COMPRESSED_PRIMITIVE  = 49,
    VC4_PACKET_PRIMITIVE_LIST_FORMAT         = 56,
    VC4_PACKET_GL_SHADER_STATE               = 64,
    VC4_PACKET_NV_SHADER_STATE               = 65,
    VC4_PACKET_VG_SHADER_STATE               = 66,
    VC4_PACKET_VG_INLINE_SHADER_RECORD       = 67,
    VC4_PACKET_CONFIGURATION_BITS            = 96,
    VC4_PACKET_FLAT_SHADE_FLAGS              = 97,
    VC4_PACKET_POINT_SIZE                    = 98,
    VC4_PACKET_LINE_WIDTH                    = 99,
    VC4_PACKET_RHT_X_BOUNDARY                = 100,
    VC4_PACKET_DEPTH_OFFSET                  = 101,
    VC4_PACKET_CLIP_WINDOW                   = 102,
    VC4_PACKET_VIEWPORT_OFFSET               = 103,
    VC4_PACKET_Z_MIN_AND_MAX_CLAMPING_VALUES = 104,
    VC4_PACKET_CLIPPER_XY_SCALING            = 105,
    VC4_PACKET_CLIPPER_Z_SCALING             = 106,
    VC4_PACKET_TILE_BINNING_MODE_CONFIG      = 112,
    VC4_PACKET_TILE_RENDERING_MODE_CONFIG    = 113,
    VC4_PACKET_CLEAR_COLORS                  = 114,
    VC4_PACKET_TILE_COORDINATES              = 115,
};

/* VC4 Hardware Primitive Mode Encodings (used in GL Array/Indexed Packets) */
enum vc4_hw_primitive_mode {
    VC4_HW_PRIM_POINTS         = 0,
    VC4_HW_PRIM_LINES          = 1,
    VC4_HW_PRIM_LINE_LOOP      = 2,
    VC4_HW_PRIM_LINE_STRIP     = 3,
    VC4_HW_PRIM_TRIANGLES      = 4,
    VC4_HW_PRIM_TRIANGLE_STRIP = 5,
    VC4_HW_PRIM_TRIANGLE_FAN   = 6,
};

/* VC4 Hardware Index Type Encodings */
enum vc4_hw_index_type {
    VC4_HW_INDEX_8BIT  = 0,
    VC4_HW_INDEX_16BIT = 1,
};

/* VC4 Hardware Texture Data Format Encodings */
enum vc4_hw_tex_format {
    VC4_HW_TEX_RGBA8888    = 0,
    VC4_HW_TEX_RGBX8888    = 1,
    VC4_HW_TEX_RGBA4444    = 2,
    VC4_HW_TEX_RGBA5551    = 3,
    VC4_HW_TEX_RGB565      = 4,
    VC4_HW_TEX_LUMINANCE   = 5,
    VC4_HW_TEX_ALPHA       = 6,
    VC4_HW_TEX_LUMALPHA    = 7,
    VC4_HW_TEX_ETC1        = 8,
    VC4_HW_TEX_S16F        = 9,
    VC4_HW_TEX_S8          = 10,
    VC4_HW_TEX_S16         = 11,
    VC4_HW_TEX_BW1         = 12,
    VC4_HW_TEX_A4          = 13,
    VC4_HW_TEX_A1          = 14,
    VC4_HW_TEX_RGBA64      = 15,
};

/* VC4 Hardware Configuration Bits Bitfields (3 bytes / 24 bits) */
#define VC4_CFG_BITS0_ENABLE_FWD_FACE        (1U << 0)
#define VC4_CFG_BITS0_ENABLE_REV_FACE        (1U << 1)
#define VC4_CFG_BITS0_CLOCKWISE_PRIMS        (1U << 2)
#define VC4_CFG_BITS0_ENABLE_DEPTH_OFFSET    (1U << 3)
#define VC4_CFG_BITS0_ANTIALIASED_POINTS     (1U << 4)
#define VC4_CFG_BITS0_COVERAGE_READ_TYPE     (1U << 5)
#define VC4_CFG_BITS0_RASTERISER_OVERSAMPLE  (3U << 6)

#define VC4_CFG_BITS1_DEPTH_TEST_FUNC_SHIFT  4
#define VC4_CFG_BITS1_DEPTH_TEST_FUNC_MASK   (0x7U << 4)
#define VC4_CFG_BITS1_Z_UPDATES_ENABLE       (1U << 7)

#define VC4_CFG_BITS2_EARLY_Z_ENABLE         (1U << 0)
#define VC4_CFG_BITS2_EARLY_Z_UPDATES_ENABLE (1U << 1)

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
    uint32_t width;
    uint32_t height;
    uint32_t min_x_tile;
    uint32_t min_y_tile;
    uint32_t max_x_tile;
    uint32_t max_y_tile;
    struct {
        uint32_t handle;
        uint32_t read_write_flag;
        uint32_t pad;
    } color_read, color_write, zs_read, zs_write, msaa_color_write, msaa_zs_write;
    uint32_t clear_color[2];
    uint32_t clear_z;
    uint8_t  clear_s;
    uint8_t  pad[3];
    uint32_t flags;
    uint64_t seqno;
    uint32_t perfmonid;
};

struct drm_vc4_wait_seqno {
    uint64_t seqno;
    uint64_t timeout_ns;
};

struct drm_vc4_wait_bo {
    uint32_t handle;
    uint32_t pad;
    uint64_t timeout_ns;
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

struct drm_vc4_get_hang_state_bo {
    uint32_t handle;
    uint32_t paddr;
    uint32_t size;
    uint32_t pad;
};

struct drm_vc4_get_hang_state {
    uint64_t bo;
    uint32_t bo_count;
    uint32_t start_bin;
    uint32_t start_render;
    uint32_t ct0ca;
    uint32_t ct0ea;
    uint32_t ct1ca;
    uint32_t ct1ea;
    uint32_t ct0cs;
    uint32_t ct1cs;
    uint32_t ct0ra0;
    uint32_t ct1ra0;
    uint32_t bpca;
    uint32_t bpcs;
    uint32_t bpoa;
    uint32_t bpos;
    uint32_t vpmbase;
    uint32_t dbge;
    uint32_t fdbgo;
    uint32_t fdbgb;
    uint32_t fdbgr;
    uint32_t fdbgs;
    uint32_t errstat;
    uint32_t pad[16];
};

struct drm_vc4_get_param {
    uint32_t param;
    uint32_t pad;
    uint64_t value;
};

struct drm_vc4_label_bo {
    uint32_t handle;
    uint32_t len;
    uint64_t name;
};

struct drm_vc4_set_tiling {
    uint32_t handle;
    uint32_t flags;
    uint64_t modifier;
};

struct drm_vc4_get_tiling {
    uint32_t handle;
    uint32_t flags;
    uint64_t modifier;
};

struct drm_vc4_perfmon_create {
    uint32_t id;
    uint32_t ncounters;
    uint8_t  events[VC4_MAX_PERFMON_COUNTERS];
};

struct drm_vc4_perfmon_destroy {
    uint32_t id;
};

struct drm_vc4_perfmon_get_values {
    uint32_t id;
    uint32_t pad;
    uint64_t values_ptr;
};

struct drm_vc4_gem_madvise {
    uint32_t handle;
    uint32_t madv;
    uint32_t retained;
    uint32_t pad;
};

struct drm_gem_close {
    uint32_t handle;
    uint32_t pad;
};

#define DRM_IOCTL_VC4_SUBMIT_CL          _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_SUBMIT_CL, struct drm_vc4_submit_cl)
#define DRM_IOCTL_VC4_WAIT_SEQNO         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_SEQNO, struct drm_vc4_wait_seqno)
#define DRM_IOCTL_VC4_WAIT_BO            _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_WAIT_BO, struct drm_vc4_wait_bo)
#define DRM_IOCTL_VC4_CREATE_BO          _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_BO, struct drm_vc4_create_bo)
#define DRM_IOCTL_VC4_MMAP_BO            _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_MMAP_BO, struct drm_vc4_mmap_bo)
#define DRM_IOCTL_VC4_CREATE_SHADER_BO   _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_CREATE_SHADER_BO, struct drm_vc4_create_shader_bo)
#define DRM_IOCTL_VC4_GET_HANG_STATE     _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_GET_HANG_STATE, struct drm_vc4_get_hang_state)
#define DRM_IOCTL_VC4_GET_PARAM          _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_GET_PARAM, struct drm_vc4_get_param)
#define DRM_IOCTL_VC4_LABEL_BO           _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_LABEL_BO, struct drm_vc4_label_bo)
#define DRM_IOCTL_VC4_SET_TILING         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_SET_TILING, struct drm_vc4_set_tiling)
#define DRM_IOCTL_VC4_GET_TILING         _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_GET_TILING, struct drm_vc4_get_tiling)
#define DRM_IOCTL_VC4_PERFMON_CREATE     _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_PERFMON_CREATE, struct drm_vc4_perfmon_create)
#define DRM_IOCTL_VC4_PERFMON_DESTROY    _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_PERFMON_DESTROY, struct drm_vc4_perfmon_destroy)
#define DRM_IOCTL_VC4_PERFMON_GET_VALUES _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_PERFMON_GET_VALUES, struct drm_vc4_perfmon_get_values)
#define DRM_IOCTL_VC4_GEM_MADVISE        _IOWR(VC4_DRM_IOCTL_BASE, VC4_COMMAND_BASE + DRM_VC4_GEM_MADVISE, struct drm_vc4_gem_madvise)
#define DRM_IOCTL_GEM_CLOSE              _IOW (VC4_DRM_IOCTL_BASE, 0x09, struct drm_gem_close)

/* ============================================================================
 * Dispatchable ICD Objects (Must start with VK_LOADER_DATA)
 * ============================================================================ */
struct vc4_instance {
    VK_LOADER_DATA              loader_data;
    VkAllocationCallbacks       alloc;
    uint32_t                    api_version;
    bool                        debug_report_enabled;
    bool                        debug_utils_enabled;
    bool                        surface_enabled;
    bool                        display_enabled;
    struct vc4_physical_device *phys_dev;
    struct vc4_file_metadata    metadata;
    struct vc4_driver_controls  controls;
};

struct vc4_physical_device {
    VK_LOADER_DATA                   loader_data;
    struct vc4_instance             *instance;
    VkPhysicalDeviceProperties       props;
    VkPhysicalDeviceFeatures         features;
    VkPhysicalDeviceMemoryProperties mem_props;
    VkQueueFamilyProperties          queue_family_props;
    uint64_t                         v3d_ident0;
    uint64_t                         v3d_ident1;
    uint64_t                         v3d_ident2;
    uint32_t                         num_qpus;
    uint32_t                         num_slices;
    uint32_t                         vpm_size_bytes;
    bool                             has_branch_support;
    bool                             has_etc1_support;
    bool                             has_threaded_fs;
    bool                             has_fixed_rcl_order;
    bool                             has_madvise_support;
    bool                             has_perfmon_support;
};

struct vc4_queue {
    VK_LOADER_DATA      loader_data;
    struct vc4_device  *device;
    uint32_t            family_index;
    uint32_t            queue_index;
    uint64_t            last_seqno;
    uint64_t            submitted_batches;
    uint32_t            active_perfmon_id;
};

struct vc4_device {
    VK_LOADER_DATA              loader_data;
    struct vc4_physical_device *phys_dev;
    VkAllocationCallbacks       alloc;
    int                         drm_fd;
    char                        drm_node_path[64];
    bool                        userland_fallback;
    uint32_t                    next_fake_handle;
    struct vc4_queue           *queue;
    struct vc4_driver_controls  controls;
};

/* ============================================================================
 * Non-Dispatchable ICD Objects & Resource Handles
 * ============================================================================ */
struct vc4_device_memory {
    uint32_t     bo_handle;
    VkDeviceSize size;
    uint32_t     mem_type_index;
    uint64_t     mmap_offset;
    void        *mapped_ptr;
    bool         is_shader_bo;
    bool         is_purged;
    char         debug_label[32];
};

struct vc4_buffer {
    VkDeviceSize              size;
    VkBufferUsageFlags        usage;
    struct vc4_device_memory *mem;
    VkDeviceSize              mem_offset;
};

struct vc4_buffer_view {
    struct vc4_buffer *buffer;
    VkFormat           format;
    VkDeviceSize       offset;
    VkDeviceSize       range;
};

struct vc4_image {
    VkExtent3D                extent;
    VkFormat                  format;
    VkImageType               image_type;
    VkImageTiling             tiling;
    VkImageUsageFlags         usage;
    VkImageLayout             current_layout;
    uint32_t                  mip_levels;
    uint32_t                  array_layers;
    VkSampleCountFlagBits     samples;
    struct vc4_device_memory *mem;
    VkDeviceSize              mem_offset;
    uint32_t                  stride;
    bool                      is_t_tiled;
    uint32_t                  kms_fb_id;
};

struct vc4_image_view {
    struct vc4_image        *image;
    VkImageViewType          view_type;
    VkFormat                 format;
    VkComponentMapping       components;
    VkImageSubresourceRange  subresource_range;
};

struct vc4_sampler {
    VkFilter             mag_filter;
    VkFilter             min_filter;
    VkSamplerMipmapMode  mipmap_mode;
    VkSamplerAddressMode address_mode_u;
    VkSamplerAddressMode address_mode_v;
    VkSamplerAddressMode address_mode_w;
    float                mip_lod_bias;
    float                min_lod;
    float                max_lod;
    VkBorderColor        border_color;
    uint32_t             hw_tex_param0; /* Pre-packed VC4 TMU config word 0 */
    uint32_t             hw_tex_param1; /* Pre-packed VC4 TMU config word 1 */
};

struct vc4_shader_module {
    size_t    code_size;
    uint32_t *qpu_code;
    uint32_t  qpu_inst_count;
    uint32_t  num_uniforms;
    uint32_t  num_inputs;
    uint32_t  num_outputs;
    bool      uses_discard;
    bool      uses_texturing;
    uint32_t  spirv_hash;
};

/* ============================================================================
 * Window System Integration (WSI): Surface & Swapchain
 * ============================================================================ */
enum vc4_wsi_platform {
    VC4_WSI_PLATFORM_HEADLESS = 0,
    VC4_WSI_PLATFORM_DRM_KMS  = 1,
    VC4_WSI_PLATFORM_WAYLAND  = 2,
    VC4_WSI_PLATFORM_XCB      = 3,
};

struct vc4_surface {
    enum vc4_wsi_platform platform;
    uint32_t              connector_id;
    uint32_t              crtc_id;
    uint32_t              plane_id;
    uint32_t              width;
    uint32_t              height;
    uint32_t              refresh_mhz;
    void                 *native_display;
    void                 *native_window;
};

struct vc4_swapchain {
    struct vc4_device       *device;
    struct vc4_surface      *surface;
    VkFormat                 format;
    VkColorSpaceKHR          color_space;
    VkPresentModeKHR         present_mode;
    VkExtent2D               extent;
    uint32_t                 image_count;
    uint32_t                 current_image_index;
    struct vc4_image        *images[VC4_MAX_SWAPCHAIN_IMAGES];
    struct vc4_device_memory *image_memories[VC4_MAX_SWAPCHAIN_IMAGES];
    uint32_t                 kms_fb_ids[VC4_MAX_SWAPCHAIN_IMAGES];
    bool                     retired;
};

/* ============================================================================
 * Synchronization Primitives & Query Pools
 * ============================================================================ */
struct vc4_fence {
    uint64_t seqno;
    bool     signaled;
};

struct vc4_semaphore {
    uint64_t seqno;
    bool     signaled;
};

struct vc4_event {
    bool signaled;
};

struct vc4_query_pool {
    VkQueryType query_type;
    uint32_t    query_count;
    uint32_t    perfmon_id;
    uint64_t   *results;
};

/* ============================================================================
 * Render Pass & Framebuffer
 * ============================================================================ */
struct vc4_render_pass {
    uint32_t                attachment_count;
    VkAttachmentDescription attachments[2]; /* Color + Depth/Stencil */
    VkAttachmentLoadOp      color_load_op;
    VkAttachmentStoreOp     color_store_op;
    VkAttachmentLoadOp      depth_load_op;
    VkAttachmentStoreOp     depth_store_op;
};

struct vc4_framebuffer {
    struct vc4_render_pass *render_pass;
    uint32_t                attachment_count;
    struct vc4_image_view  *attachments[2];
    uint32_t                width;
    uint32_t                height;
    uint32_t                layers;
};

/* ============================================================================
 * Descriptors, Push Constants & Pipeline State
 * ============================================================================ */
struct vc4_descriptor_set_layout {
    uint32_t                      binding_count;
    VkDescriptorSetLayoutBinding *bindings;
};

struct vc4_descriptor_pool {
    uint32_t max_sets;
    uint32_t allocated_sets;
};

struct vc4_descriptor_set {
    struct vc4_descriptor_set_layout *layout;
    struct vc4_buffer                *bound_ubo;
    VkDeviceSize                      ubo_offset;
    VkDeviceSize                      ubo_range;
    struct vc4_image_view            *bound_textures[VC4_MAX_TEXTURE_UNITS];
    struct vc4_sampler               *bound_samplers[VC4_MAX_TEXTURE_UNITS];
};

struct vc4_pipeline_layout {
    uint32_t                         set_layout_count;
    struct vc4_descriptor_set_layout *set_layouts[VC4_MAX_DESCRIPTOR_SETS];
    uint32_t                         push_constant_range_count;
    VkPushConstantRange              push_constant_ranges[4];
};

struct vc4_pipeline_cache {
    size_t   data_size;
    void    *data;
    uint32_t entry_count;
};

struct vc4_vertex_attr_desc {
    uint32_t location;
    uint32_t binding;
    VkFormat format;
    uint32_t offset;
    uint32_t stride;
    uint8_t  num_components;
    uint8_t  hw_type;
};

struct vc4_pipeline {
    VkPipelineBindPoint         bind_point;
    struct vc4_pipeline_layout *layout;
    struct vc4_shader_module   *vs_module;
    struct vc4_shader_module   *fs_module;
    struct vc4_device_memory   *shader_bo;
    uint32_t                    vs_code_offset;
    uint32_t                    cs_code_offset; /* Coordinate Shader (binning) */
    uint32_t                    fs_code_offset;
    uint32_t                    vertex_attr_count;
    struct vc4_vertex_attr_desc vertex_attrs[VC4_MAX_VERTEX_ATTRIBS];
    VkPrimitiveTopology         topology;
    enum vc4_hw_primitive_mode  hw_prim_mode;
    VkPolygonMode               polygon_mode;
    VkCullModeFlags             cull_mode;
    VkFrontFace                 front_face;
    bool                        depth_test_enable;
    bool                        depth_write_enable;
    VkCompareOp                 depth_compare_op;
    bool                        depth_bias_enable;
    float                       depth_bias_constant;
    float                       depth_bias_slope;
    float                       line_width;
    bool                        blend_enable;
    VkBlendFactor               src_color_blend_factor;
    VkBlendFactor               dst_color_blend_factor;
    VkBlendOp                   color_blend_op;
    VkBlendFactor               src_alpha_blend_factor;
    VkBlendFactor               dst_alpha_blend_factor;
    VkBlendOp                   alpha_blend_op;
    VkColorComponentFlags       color_write_mask;
    uint8_t                     cfg_bits[3];
    uint32_t                    dynamic_state_mask;
    VkViewport                  default_viewport;
    VkRect2D                    default_scissor;
};

/* ============================================================================
 * Command Pools, Control List Streams & Command Buffers
 * ============================================================================ */
struct vc4_cl_builder {
    uint8_t  *base;
    uint8_t  *cursor;
    uint32_t  capacity;
    uint32_t  bo_handles[VC4_MAX_BO_HANDLES];
    uint32_t  bo_handle_count;
    bool      overflow;
};

struct vc4_command_pool {
    uint32_t                queue_family_index;
    VkCommandPoolCreateFlags flags;
};

enum vc4_cmd_buffer_state {
    VC4_CMD_STATE_INITIAL    = 0,
    VC4_CMD_STATE_RECORDING  = 1,
    VC4_CMD_STATE_EXECUTABLE = 2,
    VC4_CMD_STATE_PENDING    = 3,
    VC4_CMD_STATE_INVALID    = 4,
};

struct vc4_command_buffer {
    VK_LOADER_DATA             loader_data;
    struct vc4_device         *device;
    struct vc4_command_pool   *pool;
    VkCommandBufferLevel       level;
    enum vc4_cmd_buffer_state  state;

    /* Hardware Control List & Shader State Streams */
    struct vc4_cl_builder      bin_cl;
    struct vc4_cl_builder      render_cl;
    struct vc4_cl_builder      shader_rec;
    struct vc4_cl_builder      uniforms;

    uint8_t                    bin_cl_storage[VC4_CL_BUFFER_SIZE];
    uint8_t                    render_cl_storage[VC4_CL_BUFFER_SIZE];
    uint8_t                    shader_rec_storage[VC4_SHADER_REC_BUFFER_SIZE];
    uint8_t                    uniforms_storage[VC4_UNIFORM_BUFFER_SIZE];
    uint32_t                   shader_rec_count;

    /* Active Render Pass & Subpass State */
    struct vc4_render_pass    *active_render_pass;
    struct vc4_framebuffer    *active_framebuffer;
    VkRect2D                   render_area;
    uint32_t                   clear_color[2];
    uint32_t                   clear_z;
    uint8_t                    clear_s;
    bool                       has_clear_color;
    bool                       has_clear_ds;

    /* Bound Pipeline, Descriptors & Vertex/Index Buffers */
    struct vc4_pipeline       *bound_pipeline;
    struct vc4_descriptor_set *bound_descriptor_sets[VC4_MAX_DESCRIPTOR_SETS];
    struct vc4_buffer         *bound_vertex_buffers[VC4_MAX_VERTEX_ATTRIBS];
    VkDeviceSize               bound_vertex_offsets[VC4_MAX_VERTEX_ATTRIBS];
    struct vc4_buffer         *bound_index_buffer;
    VkDeviceSize               bound_index_offset;
    VkIndexType                bound_index_type;
    uint8_t                    push_constants[VC4_MAX_PUSH_CONSTANTS_SIZE];

    /* Dynamic Viewport / Scissor State */
    VkViewport                 dynamic_viewport;
    VkRect2D                   dynamic_scissor;
    float                      dynamic_line_width;
    float                      dynamic_depth_bias_const;
    float                      dynamic_depth_bias_slope;
};

/* ============================================================================
 * QPU Shader Compiler & SPIR-V Translation Interfaces
 * ============================================================================ */
enum vc4_shader_stage {
    VC4_SHADER_STAGE_VERTEX     = 0,
    VC4_SHADER_STAGE_COORDINATE = 1,
    VC4_SHADER_STAGE_FRAGMENT   = 2,
};

struct vc4_qpu_compile_input {
    enum vc4_shader_stage      stage;
    const uint32_t            *spirv_words;
    size_t                     spirv_word_count;
    const char                *entry_point;
    const VkSpecializationInfo *spec_info;
    uint32_t                   compiler_flags;
    bool                       enable_msaa_4x;
    bool                       force_linear_fb;
};

struct vc4_qpu_compile_output {
    uint32_t *qpu_instructions;
    uint32_t  instruction_count;
    size_t    code_byte_size;
    uint32_t  uniform_slot_count;
    uint32_t  vpm_read_setup;
    uint32_t  vpm_write_setup;
    uint8_t   input_slots_used;
    uint8_t   output_slots_used;
    bool      writes_z;
    bool      uses_discard;
    bool      uses_tmu0;
    bool      uses_tmu1;
    char      error_log[256];
};

/* ============================================================================
 * Inline Control List (CL) Packet Emitters & Helper Utilities
 * ============================================================================ */
static inline void vc4_cl_init(struct vc4_cl_builder *cl, uint8_t *storage, uint32_t capacity)
{
    cl->base = storage;
    cl->cursor = storage;
    cl->capacity = capacity;
    cl->bo_handle_count = 0;
    cl->overflow = false;
}

static inline uint32_t vc4_cl_offset(const struct vc4_cl_builder *cl)
{
    return (uint32_t)(cl->cursor - cl->base);
}

static inline bool vc4_cl_ensure_space(struct vc4_cl_builder *cl, uint32_t bytes)
{
    if (cl->overflow || (vc4_cl_offset(cl) + bytes > cl->capacity)) {
        cl->overflow = true;
        return false;
    }
    return true;
}

static inline void vc4_cl_u8(struct vc4_cl_builder *cl, uint8_t val)
{
    if (vc4_cl_ensure_space(cl, 1)) {
        *cl->cursor++ = val;
    }
}

static inline void vc4_cl_u16(struct vc4_cl_builder *cl, uint16_t val)
{
    if (vc4_cl_ensure_space(cl, 2)) {
        cl->cursor[0] = (uint8_t)(val & 0xFFU);
        cl->cursor[1] = (uint8_t)((val >> 8) & 0xFFU);
        cl->cursor += 2;
    }
}

static inline void vc4_cl_u32(struct vc4_cl_builder *cl, uint32_t val)
{
    if (vc4_cl_ensure_space(cl, 4)) {
        cl->cursor[0] = (uint8_t)(val & 0xFFU);
        cl->cursor[1] = (uint8_t)((val >> 8) & 0xFFU);
        cl->cursor[2] = (uint8_t)((val >> 16) & 0xFFU);
        cl->cursor[3] = (uint8_t)((val >> 24) & 0xFFU);
        cl->cursor += 4;
    }
}

static inline void vc4_cl_f32(struct vc4_cl_builder *cl, float val)
{
    uint32_t bits = 0;
    memcpy(&bits, &val, sizeof(bits));
    vc4_cl_u32(cl, bits);
}

static inline uint32_t vc4_cl_add_bo(struct vc4_cl_builder *cl, uint32_t bo_handle)
{
    uint32_t i;
    if (bo_handle == 0) {
        return UINT32_MAX;
    }
    for (i = 0; i < cl->bo_handle_count; i++) {
        if (cl->bo_handles[i] == bo_handle) {
            return i;
        }
    }
    if (cl->bo_handle_count >= VC4_MAX_BO_HANDLES) {
        cl->overflow = true;
        return UINT32_MAX;
    }
    cl->bo_handles[cl->bo_handle_count] = bo_handle;
    return cl->bo_handle_count++;
}

static inline void vc4_cl_emit_halt(struct vc4_cl_builder *cl)
{
    vc4_cl_u8(cl, VC4_PACKET_HALT);
}

static inline void vc4_cl_emit_nop(struct vc4_cl_builder *cl)
{
    vc4_cl_u8(cl, VC4_PACKET_NOP);
}

static inline void vc4_cl_emit_flush(struct vc4_cl_builder *cl)
{
    vc4_cl_u8(cl, VC4_PACKET_FLUSH);
}

static inline void vc4_cl_emit_flush_all(struct vc4_cl_builder *cl)
{
    vc4_cl_u8(cl, VC4_PACKET_FLUSH_ALL);
}

static inline void vc4_cl_emit_start_tile_binning(struct vc4_cl_builder *cl)
{
    vc4_cl_u8(cl, VC4_PACKET_START_TILE_BINNING);
}

static inline void vc4_cl_emit_clip_window(struct vc4_cl_builder *cl,
                                           uint16_t x, uint16_t y,
                                           uint16_t width, uint16_t height)
{
    vc4_cl_u8(cl, VC4_PACKET_CLIP_WINDOW);
    vc4_cl_u16(cl, x);
    vc4_cl_u16(cl, y);
    vc4_cl_u16(cl, width);
    vc4_cl_u16(cl, height);
}

static inline void vc4_cl_emit_viewport_offset(struct vc4_cl_builder *cl,
                                               int16_t x_subpixel, int16_t y_subpixel)
{
    vc4_cl_u8(cl, VC4_PACKET_VIEWPORT_OFFSET);
    vc4_cl_u16(cl, (uint16_t)x_subpixel);
    vc4_cl_u16(cl, (uint16_t)y_subpixel);
}

static inline void vc4_cl_emit_clipper_xy_scaling(struct vc4_cl_builder *cl,
                                                  float half_width_subpx,
                                                  float half_height_subpx)
{
    vc4_cl_u8(cl, VC4_PACKET_CLIPPER_XY_SCALING);
    vc4_cl_f32(cl, half_width_subpx);
    vc4_cl_f32(cl, half_height_subpx);
}

static inline void vc4_cl_emit_clipper_z_scaling(struct vc4_cl_builder *cl,
                                                 float z_scale, float z_offset)
{
    vc4_cl_u8(cl, VC4_PACKET_CLIPPER_Z_SCALING);
    vc4_cl_f32(cl, z_scale);
    vc4_cl_f32(cl, z_offset);
}

static inline void vc4_cl_emit_z_min_max(struct vc4_cl_builder *cl,
                                         float min_z, float max_z)
{
    vc4_cl_u8(cl, VC4_PACKET_Z_MIN_AND_MAX_CLAMPING_VALUES);
    vc4_cl_f32(cl, min_z);
    vc4_cl_f32(cl, max_z);
}

static inline void vc4_cl_emit_configuration_bits(struct vc4_cl_builder *cl,
                                                  uint8_t b0, uint8_t b1, uint8_t b2)
{
    vc4_cl_u8(cl, VC4_PACKET_CONFIGURATION_BITS);
    vc4_cl_u8(cl, b0);
    vc4_cl_u8(cl, b1);
    vc4_cl_u8(cl, b2);
}

static inline void vc4_cl_emit_point_size(struct vc4_cl_builder *cl, float size)
{
    vc4_cl_u8(cl, VC4_PACKET_POINT_SIZE);
    vc4_cl_f32(cl, size);
}

static inline void vc4_cl_emit_line_width(struct vc4_cl_builder *cl, float width)
{
    vc4_cl_u8(cl, VC4_PACKET_LINE_WIDTH);
    vc4_cl_f32(cl, width);
}

static inline void vc4_cl_emit_depth_offset(struct vc4_cl_builder *cl,
                                            float factor, float units)
{
    vc4_cl_u8(cl, VC4_PACKET_DEPTH_OFFSET);
    vc4_cl_f32(cl, factor);
    vc4_cl_f32(cl, units);
}

static inline void vc4_cl_emit_array_primitive(struct vc4_cl_builder *cl,
                                               enum vc4_hw_primitive_mode mode,
                                               uint32_t vertex_count,
                                               uint32_t first_vertex)
{
    vc4_cl_u8(cl, VC4_PACKET_GL_ARRAY_PRIMITIVE);
    vc4_cl_u8(cl, (uint8_t)mode);
    vc4_cl_u32(cl, vertex_count);
    vc4_cl_u32(cl, first_vertex);
}

static inline void vc4_cl_emit_indexed_primitive(struct vc4_cl_builder *cl,
                                                 enum vc4_hw_primitive_mode mode,
                                                 enum vc4_hw_index_type index_type,
                                                 uint32_t index_count,
                                                 uint32_t ib_offset,
                                                 uint32_t max_index)
{
    uint8_t flags = (uint8_t)((mode & 0x0FU) | ((index_type & 0x01U) << 4));
    vc4_cl_u8(cl, VC4_PACKET_GL_INDEXED_PRIMITIVE);
    vc4_cl_u8(cl, flags);
    vc4_cl_u32(cl, index_count);
    vc4_cl_u32(cl, ib_offset);
    vc4_cl_u32(cl, max_index);
}

static inline void vc4_cl_emit_tile_coordinates(struct vc4_cl_builder *cl,
                                                uint8_t col, uint8_t row)
{
    vc4_cl_u8(cl, VC4_PACKET_TILE_COORDINATES);
    vc4_cl_u8(cl, col);
    vc4_cl_u8(cl, row);
}

/* ============================================================================
 * Internal Driver Control, BO, Compiler & Dispatch Prototypes
 * ============================================================================ */
void     vc4_init_file_metadata(struct vc4_file_metadata *meta);
void     vc4_init_driver_controls(struct vc4_driver_controls *ctrl);
VkResult vc4_driver_control(struct vc4_instance *instance,
                            enum vc4_control_op op,
                            void *param);
void     vc4_log(const struct vc4_driver_controls *ctrl,
                 enum vc4_log_level level,
                 enum vc4_log_category cat,
                 const char *fmt, ...);

/* DRM / GEM Buffer Object Management */
VkResult vc4_bo_alloc(struct vc4_device *dev,
                      VkDeviceSize size,
                      bool is_shader_bo,
                      const char *label,
                      struct vc4_device_memory **out_mem);
void     vc4_bo_free(struct vc4_device *dev, struct vc4_device_memory *mem);
VkResult vc4_bo_map(struct vc4_device *dev, struct vc4_device_memory *mem, void **out_ptr);
void     vc4_bo_unmap(struct vc4_device *dev, struct vc4_device_memory *mem);
VkResult vc4_bo_set_tiling(struct vc4_device *dev, uint32_t handle, uint64_t modifier);
VkResult vc4_bo_wait(struct vc4_device *dev, uint32_t handle, uint64_t timeout_ns);
void     vc4_dump_hang_state(struct vc4_device *dev);

/* QPU Shader Compiler Interface */
VkResult vc4_compile_spirv_to_qpu(const struct vc4_qpu_compile_input *input,
                                  struct vc4_qpu_compile_output *output);
void     vc4_free_qpu_compile_output(struct vc4_qpu_compile_output *output);
void     vc4_disassemble_qpu_stream(FILE *out, const uint32_t *qpu_words, uint32_t inst_count);

/* ICD Loader Entry Points (khronos vk_icd.h ABI) */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char *pName);
VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *pSupportedVersion);

/* Core Vulkan Entry Points */
VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateInstance(const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkInstance *pInstance);
VKAPI_ATTR void VKAPI_CALL vc4_DestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator);
VKAPI_ATTR VkResult VKAPI_CALL vc4_EnumeratePhysicalDevices(VkInstance instance, uint32_t *pPhysicalDeviceCount, VkPhysicalDevice *pPhysicalDevices);
VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties *pProperties);
VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures *pFeatures);
VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties *pMemoryProperties);
VKAPI_ATTR void VKAPI_CALL vc4_GetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t *pQueueFamilyPropertyCount, VkQueueFamilyProperties *pQueueFamilyProperties);
VKAPI_ATTR VkResult VKAPI_CALL vc4_CreateDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkDevice *pDevice);
VKAPI_ATTR void VKAPI_CALL vc4_DestroyDevice(VkDevice device, const VkAllocationCallbacks *pAllocator);
VKAPI_ATTR void VKAPI_CALL vc4_GetDeviceQueue(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue *pQueue);
VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueSubmit(VkQueue queue, uint32_t submitCount, const VkSubmitInfo *pSubmits, VkFence fence);
VKAPI_ATTR VkResult VKAPI_CALL vc4_QueueWaitIdle(VkQueue queue);
VKAPI_ATTR VkResult VKAPI_CALL vc4_DeviceWaitIdle(VkDevice device);

#ifdef __cplusplus
}
#endif

#endif /* VC4_ICD_H */
