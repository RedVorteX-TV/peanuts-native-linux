// Peanuts Native for Linux: the VK_KHR_android_surface types the replay's tables name (the NDK's header). The surface itself is made by SDL on Linux
// (pnl_window_create_surface), so vkCreateAndroidSurfaceKHR is looked up but never called.
#pragma once
#include <vulkan/vulkan_core.h>
#ifdef __cplusplus
extern "C" {
#endif
#define VK_KHR_android_surface 1
struct ANativeWindow;
#define VK_KHR_ANDROID_SURFACE_SPEC_VERSION 6
#define VK_KHR_ANDROID_SURFACE_EXTENSION_NAME "VK_KHR_android_surface"
typedef VkFlags VkAndroidSurfaceCreateFlagsKHR;
typedef struct VkAndroidSurfaceCreateInfoKHR {
    VkStructureType sType; const void *pNext; VkAndroidSurfaceCreateFlagsKHR flags; struct ANativeWindow *window;
} VkAndroidSurfaceCreateInfoKHR;
typedef VkResult (VKAPI_PTR *PFN_vkCreateAndroidSurfaceKHR)(VkInstance instance, const VkAndroidSurfaceCreateInfoKHR *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkSurfaceKHR *pSurface);

// VK_ANDROID_external_memory_android_hardware_buffer (GL interop, vka_gl.c / vka_tex.c): named so the host compiles; no Linux driver has it, so it is never turned on
#define VK_ANDROID_external_memory_android_hardware_buffer 1
struct AHardwareBuffer;
#define VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_SPEC_VERSION 5
#define VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME "VK_ANDROID_external_memory_android_hardware_buffer"
typedef struct VkAndroidHardwareBufferUsageANDROID { VkStructureType sType; void *pNext; uint64_t androidHardwareBufferUsage; } VkAndroidHardwareBufferUsageANDROID;
typedef struct VkAndroidHardwareBufferPropertiesANDROID { VkStructureType sType; void *pNext; VkDeviceSize allocationSize; uint32_t memoryTypeBits; } VkAndroidHardwareBufferPropertiesANDROID;
typedef struct VkImportAndroidHardwareBufferInfoANDROID { VkStructureType sType; const void *pNext; struct AHardwareBuffer *buffer; } VkImportAndroidHardwareBufferInfoANDROID;
typedef struct VkMemoryGetAndroidHardwareBufferInfoANDROID { VkStructureType sType; const void *pNext; VkDeviceMemory memory; } VkMemoryGetAndroidHardwareBufferInfoANDROID;
typedef VkResult (VKAPI_PTR *PFN_vkGetAndroidHardwareBufferPropertiesANDROID)(VkDevice device, const struct AHardwareBuffer *buffer, VkAndroidHardwareBufferPropertiesANDROID *pProperties);
typedef VkResult (VKAPI_PTR *PFN_vkGetMemoryAndroidHardwareBufferANDROID)(VkDevice device, const VkMemoryGetAndroidHardwareBufferInfoANDROID *pInfo, struct AHardwareBuffer **pBuffer);
#ifdef __cplusplus
}
#endif
