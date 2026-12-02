// Peanuts Native for Linux: Android's AHardwareBuffer API, which Linux does not have. The host's GL interop (vka_gl.c) asks for one to share a GL texture with
// NVN; here allocating one always fails, so the GL texture is simply not shared (the host logs it once) and nothing else changes.
#pragma once
#include <stdint.h>
#include <errno.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AHardwareBuffer AHardwareBuffer;
typedef struct AHardwareBuffer_Desc { uint32_t width, height, layers, format; uint64_t usage; uint32_t stride, rfu0; uint64_t rfu1; } AHardwareBuffer_Desc;
enum {
    AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM = 1, AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM = 2, AHARDWAREBUFFER_FORMAT_R8G8B8_UNORM = 3, AHARDWAREBUFFER_FORMAT_R5G6B5_UNORM = 4,
    AHARDWAREBUFFER_FORMAT_R16G16B16A16_FLOAT = 0x16, AHARDWAREBUFFER_FORMAT_R10G10B10A2_UNORM = 0x2b, AHARDWAREBUFFER_FORMAT_BLOB = 0x21,
};
#define AHARDWAREBUFFER_USAGE_CPU_READ_NEVER 0ull
#define AHARDWAREBUFFER_USAGE_CPU_READ_RARELY 2ull
#define AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN 3ull
#define AHARDWAREBUFFER_USAGE_CPU_WRITE_NEVER 0ull
#define AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY (2ull << 4)
#define AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN (3ull << 4)
#define AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE (1ull << 8)
#define AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER (1ull << 9)
#define AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER
#define AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER (1ull << 24)
static inline int AHardwareBuffer_allocate(const AHardwareBuffer_Desc *d, AHardwareBuffer **out) { (void)d; if (out) *out = 0; return -ENOSYS; }
static inline void AHardwareBuffer_acquire(AHardwareBuffer *b) { (void)b; }
static inline void AHardwareBuffer_release(AHardwareBuffer *b) { (void)b; }
static inline void AHardwareBuffer_describe(const AHardwareBuffer *b, AHardwareBuffer_Desc *d) { (void)b; if (d) *d = (AHardwareBuffer_Desc){0}; }
#ifdef __cplusplus
}
#endif
