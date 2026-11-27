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
#include "rendering/vulkan/vulkan_pipeline_layout.h"
#include "rendering/vulkan/vulkan_pipeline_state.h"
#include "rendering/vulkan/vulkan_vertex_input.h"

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
#define ABYSSAL_MAX_FRAMES_IN_FLIGHT 2

/** Engine push constants (bytes [0, 8), pushed only when the app layout has a
 *  VERTEX range covering them): interpolated angle + drawable aspect. */
typedef struct
{
	float angle;
	float aspect;
} RendererPushConstants;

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
	const abyssal_engine_shader_desc* shaders; /**< App shader set in the engine block, not owned / jeu de shaders de l'application dans le bloc moteur, non détenu. */
	uint32_t shaderCount;             /**< Number of descriptions in shaders. */
	const abyssal_engine_pipeline_layout_desc* pipelineLayoutDesc; /**< App pipeline layout in the engine block, not owned / layout de l'application dans le bloc moteur. */
	VkShaderStageFlags enginePushStages; /**< Stages named by the engine push of RendererPushConstants; 0 = no push. */
	const abyssal_engine_vertex_input_desc* vertexInputDesc; /**< App vertex input in the engine block, not owned / entrées vertex de l'application dans le bloc moteur. */
	const abyssal_engine_pipeline_state_desc* pipelineStateDesc; /**< App pipeline states in the engine block, not owned / états du pipeline de l'application dans le bloc moteur. */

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
	VkImage* swapChainImages; /**< Swapchain image handles / Handles des images swapchain. */
	VkFormat swapChainImageFormat; /**< Chosen swapchain image format / Format d'image choisi. */
	VkExtent2D swapChainExtent; /**< Swapchain pixel extent / Étendue en pixels. */
	uint32_t swapChainImageViewsCount; /**< Number of image views / Nombre de vues d'image. */
	VkImageView* swapChainImageViews; /**< Per-image views / Vues par image. */
	uint32_t swapChainFramebuffersCount; /**< Number of framebuffers / Nombre de framebuffers. */
	VkFramebuffer* swapChainFramebuffers; /**< Per-image framebuffers / Framebuffers par image. */

	VkRenderPass renderPass; /**< Main render pass (recreated if swapchain format changes). */
	VkFormat renderPassFormat; /**< Format used to build renderPass/pipeline (VK_FORMAT_UNDEFINED if none). */
	vulkan_pipeline_layout pipelineLayout; /**< App-described set layouts + pipeline layout (device level) / Layout du pipeline décrit par l'application. */
	VkPipeline graphicsPipeline; /**< Graphics pipeline object / Objet pipeline graphique. */

	VkCommandPool commandPool; /**< Command pool (RESET_COMMAND_BUFFER) / Pool de commandes. */
	uint32_t commandBuffersCount; /**< Primary command buffers (one per swapchain image). */
	VkCommandBuffer* commandBuffers; /**< Primary command buffers / Tampons de commandes primaires. */

	/* Device-level frames-in-flight sync */
	VkSemaphore imageAvailableSemaphores[ABYSSAL_MAX_FRAMES_IN_FLIGHT]; /**< Acquire signal per in-flight frame. */
	VkFence inFlightFences[ABYSSAL_MAX_FRAMES_IN_FLIGHT]; /**< CPU wait per in-flight frame. */
	uint32_t currentFrame; /**< Round-robin index into the frames-in-flight slots. */

	/* Swapchain-level present-complete signal (one per image; avoids semaphore reuse). */
	VkSemaphore* renderFinishedSemaphores; /**< Signal before present, indexed by swapchain image. */
	uint32_t renderFinishedSemaphoresCount; /**< Length of renderFinishedSemaphores. */
	VkFence* imagesInFlight; /**< Fence currently using each swapchain image (non-owning). */
} VulkanDatas;


/**
 * @brief   Vulkan backend state behind rendering/renderer.h.
 *
 * @details Lives in the engine memory block (renderer_state_size). desc is
 *          the copy of renderer_desc given at setup; the flags track which
 *          object groups exist so every lifecycle entry point is idempotent.
 *
 * @par Français
 *          État du backend Vulkan derrière rendering/renderer.h, situé dans
 *          le bloc mémoire du moteur.
 */
struct renderer
{
	VulkanDatas vk;          /**< Existing Vulkan state / État Vulkan existant. */
	renderer_desc desc;      /**< Outside inputs / Entrées extérieures. */
	uint8_t instanceReady;   /**< VkInstance (+ debug report) alive. */
	uint8_t deviceReady;     /**< Physical/logical device, pool, sync objects alive. */
	uint8_t swapchainReady;  /**< Surface + swapchain-level objects alive. */
};

#endif /* _INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
