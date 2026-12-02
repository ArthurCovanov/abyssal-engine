/**
 * @file    vulkan_renderer.h
 * @brief   Vulkan backend state (struct renderer) behind rendering/renderer.h.
 *
 * @details Declares @c VulkanDatas (instance, device, swapchain, pipeline
 *          objects) and the helper types used while building them, and
 *          defines @c struct renderer. Only vulkan_renderer.c and the engine
 *          memory layout (through renderer_state_size) depend on it. No
 *          platform (window toolkit / Android) type.
 *
 * @par Français
 *          État du backend Vulkan (struct renderer) derrière
 *          rendering/renderer.h. Aucun type de plateforme.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_GRAPHIC_ENGINE_H_
#define _INC_ABYSSAL_GRAPHIC_ENGINE_H_

#include "core/return_codes.h"

#include <vulkan/vulkan.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vulkan_utils.h"

#include "rendering/gpu/gpu_selection.h"
#include "rendering/renderer.h"
#include "rendering/sync/submit_serials.h"
#include "rendering/vulkan/vulkan_graphics_pipeline.h"
#include "rendering/vulkan/vulkan_gpu_memory.h"
#include "rendering/vulkan/vulkan_rendering.h"

/**
 * @brief   Dynamic array of C strings (count + owned pointers).
 *
 * @par Français
 *          Tableau dynamique de chaînes C (compteur + pointeurs possédés).
 */
typedef struct
{
	int count; /**< Number of strings / Nombre de chaînes. */
	char** strings; /**< Owned string pointers / Pointeurs de chaînes possédés. */
} StringArray;

/**
 * @brief   Array of VkDeviceQueueCreateInfo used to create the logical device.
 *
 * @par Français
 *          Tableau de VkDeviceQueueCreateInfo pour créer le périphérique
 *          logique.
 */
typedef struct
{
	uint32_t count; /**< Number of queue create infos / Nombre d'infos de files. */
	VkDeviceQueueCreateInfo* deviceQueueCreateInfos; /**< Queue create infos / Infos de création des files. */

} DeviceQueueCreateInfoArray;

/**
 * @brief   Indices of the graphics and presentation queue families.
 *
 * @par Français
 *          Indices des familles de files graphique et de présentation.
 *
 * @note    Incomplete families are often marked as (uint32_t)-1.
 */
typedef struct
{
	uint32_t graphicsFamily; /**< Graphics queue family index / Indice famille graphique. */
	uint32_t presentationFamily; /**< Presentation queue family index / Indice famille présentation. */
} QueueFamilyIndices;

/**
 * @brief   Full Vulkan runtime state for the graphic engine.
 *
 * @details Holds instance/device/swapchain/pipeline objects and the string
 *          lists (extensions, layers) needed to build them. Populated along
 *          the vulkan-tutorial-style init path in vulkan_renderer.c.
 *
 * @par Français
 *          État Vulkan complet du moteur graphique. Contient instance,
 *          périphérique, swapchain, pipeline et listes de chaînes
 *          (extensions, couches). Rempli par la séquence d'init dans
 *          vulkan_renderer.c.
 */
/** Frames in flight (device-level fences + acquire semaphores). */
#define ABYSSAL_MAX_FRAMES_IN_FLIGHT RENDERER_FRAMES_IN_FLIGHT

/**
 * @brief   Backend state of one registered graphics pipeline: its
 *          description (copy owned by the engine) and its Vulkan objects.
 *          Storage owned by the engine (central state or pool slot), linked
 *          into the renderer registration list (no allocation).
 *
 * @par Français
 *          État backend d'un pipeline enregistré : description et objets
 *          Vulkan ; stockage possédé par le moteur, chaîné sans allocation.
 */
struct renderer_pipeline
{
	const abyssal_engine_graphics_pipeline_desc* desc; /**< Registered description, not owned; NULL = not registered. */
	vulkan_graphics_pipeline gpu;                      /**< Built objects (VK_NULL_HANDLE = not built). */
	int build_failure;     /**< Step code of a failed build made with a swapchain (0 = none): it is
	                            skipped until it is removed. */
	uint8_t failure_reported; /**< build_failure already returned by renderer_take_pipeline_failure. */
	uint64_t tag;                     /**< Identifier returned by renderer_take_pipeline_failure (handle id). */
	renderer_set_layout* set_layouts[ABYSSAL_ENGINE_MAX_DESCRIPTOR_SETS]; /**< Cached set layouts of desc->layout
	                                     (engine cache, API v13; NULL entries = none given: owned set layouts). */
	struct renderer_pipeline* previous; /**< Registration list links. */
	struct renderer_pipeline* next;
};

typedef struct
{
	StringArray createInfoExtensions; /**< Instance extension names / Noms d'extensions d'instance. */
	StringArray validationLayers; /**< Validation layer names / Noms des couches de validation. */
	StringArray deviceExtensions; /**< Device extension names / Noms d'extensions de périphérique. */

	VkInstance instance; /**< Vulkan instance handle / Handle d'instance Vulkan. */
	VkApplicationInfo applicationInfo; /**< Application info for instance create / Infos application. */
	VkInstanceCreateInfo instanceCreateInfo; /**< Instance create info / Infos de création d'instance. */

	VkDebugReportCallbackCreateInfoEXT debugReportCallbackCreateInfo; /**< Debug report create info / Infos callback debug. */
	VkDebugReportCallbackEXT* debugReportCallback; /**< Owned debug callback handle / Handle callback debug. */

	uint32_t physicalDevicesCount; /**< Enumerated GPU count / Nombre de GPU énumérés. */
	VkPhysicalDevice *physicalDevices; /**< Enumerated physical devices / Périphériques physiques. */
	uint32_t pickedPhysicalDevice; /**< Index of chosen GPU / Indice du GPU choisi. */
	GpuSelection gpuSelection; /**< Requested GPU (config/CLI) / GPU demandé (config/CLI). */
	bool enableValidationLayers; /**< settings.debug and the layer is installed / settings.debug et couche installée. */
	bool syncValidation; /**< settings.debug = ABYSSAL_ENGINE_DEBUG_SYNC and the layer has VK_EXT_validation_features / validation de synchronisation active. */
	VkValidationFeaturesEXT validationFeatures; /**< Chained to instanceCreateInfo when syncValidation / chaîné au create info d'instance. */
	bool syncShaderAccesses; /**< + the layer's shader-access heuristic (VK_EXT_layer_settings) / + heuristique des accès shader. */
	VkLayerSettingsCreateInfoEXT layerSettings; /**< Chained to validationFeatures when syncShaderAccesses / chaîné à validationFeatures. */
	renderer_pipeline* pipelines;     /**< First registered pipeline (intrusive list) / premier pipeline enregistré. */
	uint8_t pipelineFailurePending;   /**< A pipeline has a build_failure not reported yet / échec non signalé. */

	/*VkAndroidSurfaceCreateInfoKHR surfaceCreateInfo;*/
	VkSurfaceKHR surface; /**< Window surface (KHR), created by the host callback / Surface créée par le callback de l'hôte. */
	VkExtent2D drawableExtent; /**< Drawable size of the last surface event (swap extent fallback) / Taille du drawable. */

	QueueFamilyIndices queueFamilyIndices; /**< Selected queue families / Familles de files choisies. */
	DeviceQueueCreateInfoArray deviceQueueCreateInfoArray; /**< Queue create infos for device / Infos files pour le device. */
	VkDeviceCreateInfo deviceCreateInfo; /**< Logical device create info / Infos création device logique. */
	float queuePriority; /**< Stable priority storage for device queue create infos. */
	uint32_t concurrentQueueFamilyIndices[2]; /**< Graphics + present families for concurrent swapchain sharing. */

	VkDevice logicalDevice; /**< Logical device handle / Handle du périphérique logique. */
	VkQueue graphicsQueue; /**< Graphics queue handle / Handle de la file graphique. */
	VkQueue presentationQueue; /**< Presentation queue handle / Handle de la file de présentation. */

	VkSwapchainCreateInfoKHR swapchainCreateInfo; /**< Swapchain create parameters / Paramètres de la swapchain. */
	VkSwapchainKHR swapChain; /**< Swapchain handle / Handle de la swapchain. */
	uint32_t swapChainImagesCount; /**< Number of swapchain images / Nombre d'images swapchain. */
	uint64_t swapChainEstimateBytes; /**< GPU bytes counted for the swapchain images (forced infrastructure
	                                      SWAPCHAIN, estimated: width x height x texel size x images). */
	VkImage* swapChainImages; /**< Swapchain image handles / Handles des images swapchain. */
	VkFormat swapChainImageFormat; /**< Chosen swapchain image format / Format d'image choisi. */
	VkExtent2D swapChainExtent; /**< Swapchain pixel extent / Étendue en pixels. */
	uint32_t swapChainImageViewsCount; /**< Number of image views / Nombre de vues d'image. */
	VkImageView* swapChainImageViews; /**< Per-image views / Vues par image. */
	uint32_t swapChainFramebuffersCount; /**< Number of framebuffers / Nombre de framebuffers. */
	VkFramebuffer* swapChainFramebuffers; /**< Per-image framebuffers / Framebuffers par image. */

	VkRenderPass renderPass; /**< Main render pass (recreated if swapchain format changes). */
	VkFormat renderPassFormat; /**< Format used to build renderPass/pipelines (VK_FORMAT_UNDEFINED if none). */

	VkCommandPool commandPool; /**< Command pool (RESET_COMMAND_BUFFER) / Pool de commandes. */

	/* Device-level frame slots (frames in flight): command buffer, acquire semaphore, fence.
	   Allocated once with the device, freed with it: no per-swapchain command buffer. */
	VkCommandBuffer frameSlotCommandBuffers[ABYSSAL_MAX_FRAMES_IN_FLIGHT]; /**< Primary command buffer per frame slot. */
	VkSemaphore imageAvailableSemaphores[ABYSSAL_MAX_FRAMES_IN_FLIGHT]; /**< Acquire signal per in-flight frame. */
	VkFence inFlightFences[ABYSSAL_MAX_FRAMES_IN_FLIGHT]; /**< CPU wait per in-flight frame. */
	uint32_t currentFrame; /**< Round-robin index into the frames-in-flight slots. */
	submit_serials submitSerials; /**< Serial of every successful submit (per slot, completed): reset with the device. */

	/* GPU memory (DESIGN-0003 S4): the engine allocator of this device, created after vkCreateDevice,
	   destroyed before vkDestroyDevice. Metadata through the engine host allocator. */
	vulkan_gpu_memory gpuMemory;  /**< Allocator + Vulkan backend (device == VK_NULL_HANDLE: none). */
	engine_memory* engineMemory;  /**< Engine host allocator + accounting (renderer_desc.memory). */
	const engine_tuning* tuning;  /**< Engine tunables (renderer_desc.tuning). */
	VkDeviceSize bufferCopyAlignment; /**< Stride alignment of DYNAMIC copies (uniform / storage offset limits). */
	VkPhysicalDeviceFeatures enabledFeatures; /**< Features enabled at vkCreateDevice (samplerAnisotropy when supported, API v13). */
	renderer_device_caps deviceCaps; /**< Backend-neutral capabilities of the device (filled with it, API v13). */
	uint32_t failDescriptorPools;     /**< TEST ONLY: next descriptor pool creations fail (renderer_test_fail_descriptor_pools). */
	uint8_t uploadRecording;      /**< renderer_upload_begin .. renderer_upload_submit. */
	uint64_t deviceIdleWaits; /**< vkDeviceWaitIdle calls (renderer_idle_count). */
	/* Frame overlap measurement (white box, read by the GPU tests; no allocation, one fence poll per frame submit) */
	uint64_t frameSubmits;        /**< Successful frame submits (renderer_frame_end). */
	uint64_t overlappedSubmits;   /**< Frame submits issued while the submit of another slot was still running on the GPU. */
	uint64_t imageWaitsBlocked;   /**< Swapchain image waits that found the awaited submit still running (CPU blocked). */

	/* Frame-path error policy (Mission 0005, docs/design/frame-error-policy.md) */
	uint8_t deviceLost;           /**< Sticky LOST state (DEVICE_LOST, or renderer_lost_failures consecutive frame
	                                   failures): every later frame call returns GRAPHICS_DEVICE_LOST_EXCEPTION at once. */
	uint8_t deviceAbandoned;      /**< LOST renderer whose device did not become idle within the bound at teardown:
	                                   no Vulkan destroy / free / wait call is made on it any more (its objects, the
	                                   device and the instance are left to the driver: process exit); host memory is
	                                   still released (docs/design/frame-error-policy.md, Mission 0007). */
	VkPipelineCache pipelineCache; /**< One per device, given to every vkCreateGraphicsPipelines; VK_NULL_HANDLE when its
	                                   creation failed (pipelines are then built without cache). In memory only (no
	                                   persistence: the engine does no file IO). */
	uint32_t pipelineCacheFailures; /**< vkCreatePipelineCache failures (each degraded to no cache, one stderr line). */
	uint8_t lostIdleConfirmed;    /**< LOST renderer whose device became idle within the bound at teardown: it is
	                                   torn down normally. */
	uint8_t slotReady;            /**< The fence of currentFrame is confirmed signalled (device creation or a
	                                   VK_SUCCESS wait): only then may its command buffer be reset and recorded. */
	uint32_t consecutiveFailures; /**< Frame failures since the last successful present. */
	uint32_t acquireTimeouts;     /**< Consecutive acquires without an image (VK_TIMEOUT / VK_NOT_READY); reset by
	                                   an acquired image; renderer_lost_acquire_timeouts of them make the renderer LOST. */
	VkFence releaseFence;         /**< Signalled by the empty batch that releases an acquired, unsubmitted image
	                                   (created unsignalled with the device sync objects). */
	uint8_t releasePending;       /**< releaseFence is pending: part of every bounded idle wait. */
	uint8_t swapchainRetry;       /**< A frame-path swapchain recreation failed: the next acquire retries it
	                                   (each failure counted, so a permanent failure ends in LOST). */
	uint32_t testFaults[16];      /**< TEST ONLY (ABYSSAL_TEST_HOOKS builds): remaining injections per
	                                   renderer_test_fault point (renderer_test_inject_fault). */

	/* Frame being recorded (renderer_frame_acquire .. renderer_frame_end) */
	uint8_t frameAcquired;        /**< An image is acquired and its command buffer is recording. */
	uint8_t frameRecreateAfterPresent; /**< Acquire returned SUBOPTIMAL: recreate after present. */
	uint8_t framePassOpen;        /**< A render pass is open in frameCommandBuffer. */
	uint8_t frameSwapchainWritten; /**< A pass of this frame wrote the acquired image (now in the present layout). */
	vulkan_rendering_open_pass frameOpenPass; /**< Targets of the open application pass (API v14). */
	vulkan_rendering_cache passCache; /**< Render passes + framebuffers of application passes and pipeline
	                                       compatibility (device level, rendering/vulkan/vulkan_rendering.c). */
	uint32_t frameImageIndex;     /**< Acquired swapchain image. */
	VkCommandBuffer frameCommandBuffer; /**< Command buffer of the frame slot (recording). */

	/* Swapchain-level present-complete signal (one per image; avoids semaphore reuse). */
	VkSemaphore* renderFinishedSemaphores; /**< Signal before present, indexed by swapchain image. */
	uint32_t renderFinishedSemaphoresCount; /**< Length of renderFinishedSemaphores. */
	uint64_t* imageSubmitSerials; /**< Per swapchain image: serial of the last submit that rendered to it (0 = never used;
	                                   allocated zeroed with each swapchain, so a new swapchain starts with "never used"). */
} VulkanDatas;

/**
 * @brief   Device to destroy Vulkan objects with: VK_NULL_HANDLE without a device or when the device is
 *          abandoned (LOST renderer not idle at teardown). Every destroy path skips its Vulkan calls on
 *          VK_NULL_HANDLE and still releases its host memory.
 * @par Français
 *          Device à utiliser pour détruire : VK_NULL_HANDLE sans device ou device abandonné (seule la
 *          mémoire hôte est libérée).
 */
static inline VkDevice vulkan_destroy_device(const VulkanDatas* vulkanDatas)
{
	return vulkanDatas->deviceAbandoned ? VK_NULL_HANDLE : vulkanDatas->logicalDevice;
}


/**
 * @brief   Vulkan backend state behind rendering/renderer.h.
 *
 * @details Lives in the engine central state (renderer_state_size). desc is
 *          the copy of renderer_desc given at setup; the flags track which
 *          object groups exist so every lifecycle entry point is idempotent.
 *
 * @par Français
 *          État du backend Vulkan derrière rendering/renderer.h, situé dans
 *          l'état central du moteur.
 */
struct renderer
{
	VulkanDatas vk;          /**< Existing Vulkan state / État Vulkan existant. */
	renderer_desc desc;      /**< Outside inputs / Entrées extérieures. */
	uint8_t instanceReady;   /**< VkInstance (+ debug report) alive. */
	uint8_t deviceReady;     /**< Physical/logical device, pool, sync objects alive. */
	uint8_t swapchainReady;  /**< Surface + swapchain-level objects alive. */
};

/**
 * @brief   TEST ONLY: fault points of the frame path (renderer_test_inject_fault).
 *
 * @details Each point replaces one Vulkan call by an error result: the call
 *          itself is skipped, so the Vulkan objects are left exactly as a real
 *          failure of that call would leave them (SWAPCHAIN_IMAGES: the
 *          swapchain is really created, only the image enumeration fails).
 *          Several points can be armed together. Compiled only in
 *          ABYSSAL_TEST_HOOKS builds (test targets): production builds have no
 *          injector and no fault check. Used by tst/059_test_vulkan_faults.c to
 *          exercise the error policy on a real device.
 * @par Français
 *          TEST : points d'injection de fautes du chemin de frame.
 */
typedef enum renderer_test_fault
{
	RENDERER_FAULT_NONE = 0,
	RENDERER_FAULT_FENCE_TIMEOUT,      /**< vkWaitForFences of renderer_frame_wait -> VK_TIMEOUT. */
	RENDERER_FAULT_ACQUIRE_TIMEOUT,    /**< vkAcquireNextImageKHR -> VK_TIMEOUT. */
	RENDERER_FAULT_BEGIN,              /**< vkBeginCommandBuffer (after a successful acquire) -> OUT_OF_HOST_MEMORY. */
	RENDERER_FAULT_END,                /**< vkEndCommandBuffer -> OUT_OF_HOST_MEMORY. */
	RENDERER_FAULT_SUBMIT,             /**< vkQueueSubmit of the frame -> OUT_OF_DEVICE_MEMORY. */
	RENDERER_FAULT_SUBMIT_DEVICE_LOST, /**< vkQueueSubmit of the frame -> DEVICE_LOST. */
	RENDERER_FAULT_PRESENT,            /**< vkQueuePresentKHR not called -> OUT_OF_HOST_MEMORY (request not queued:
	                                        image still acquired, render-finished semaphore left signalled). */
	RENDERER_FAULT_IDLE_DEVICE_LOST,   /**< vkDeviceWaitIdle -> DEVICE_LOST. */
	RENDERER_FAULT_IMAGE_FENCE_TIMEOUT, /**< Post-acquire wait for the image's last submit -> VK_TIMEOUT (forced
	                                        even when the image has no pending submit). */
	RENDERER_FAULT_IDLE_TIMEOUT,       /**< Bounded fence wait of every device idle -> VK_TIMEOUT (hung GPU). */
	RENDERER_FAULT_SWAPCHAIN_CREATE,   /**< vkCreateSwapchainKHR -> OUT_OF_DEVICE_MEMORY. */
	RENDERER_FAULT_SWAPCHAIN_IMAGES,   /**< Swapchain image enumeration (after a real create) -> OUT_OF_HOST_MEMORY. */
	RENDERER_FAULT_PIPELINE_CACHE,     /**< vkCreatePipelineCache of the device -> OUT_OF_HOST_MEMORY (degrades to no cache). */
	RENDERER_FAULT_COUNT
} renderer_test_fault;

#ifdef ABYSSAL_TEST_HOOKS
/** TEST ONLY: the next count calls at point fail (count 0 or RENDERER_FAULT_NONE: disarm; NONE disarms every
    point). Test builds only. / TEST : les count prochains appels au point échouent. */
void renderer_test_inject_fault(renderer* r, renderer_test_fault point, uint32_t count);
#endif

_Static_assert(RENDERER_FAULT_COUNT <= 16, "VulkanDatas.testFaults holds every fault point");

#endif /* _INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
