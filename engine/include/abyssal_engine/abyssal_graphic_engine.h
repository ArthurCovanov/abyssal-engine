/**
 * @file    abyssal_graphic_engine.h
 * @brief   Public API for the Abyssal graphic (Vulkan) engine subsystem.
 *
 * @details Declares the graphic-engine vtable (@c AbyssalGraphicEngine), its
 *          companion state (@c AbyssalGraphicDatas / @c VulkanDatas), and the
 *          helper types used while building the Vulkan instance, device,
 *          swapchain and pipeline. The creation entry point is
 *          @c abyssalGraphicEngineCreation.
 *
 * @par Français
 *          API publique du sous-système graphique Abyssal (Vulkan).
 *          Déclare la vtable du moteur graphique (@c AbyssalGraphicEngine),
 *          l'état associé (@c AbyssalGraphicDatas / @c VulkanDatas) et les
 *          types auxiliaires pour l'instance, le périphérique, la swapchain
 *          et le pipeline Vulkan. Point d'entrée :
 *          @c abyssalGraphicEngineCreation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ABYSSAL_GRAPHIC_ENGINE_H_
#define _INC_ABYSSAL_GRAPHIC_ENGINE_H_

#include "abyssal_engine/return_codes.h"

#include <vulkan/vulkan.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vulkan_utils.h"

#include "abyssal_engine/graphic_engine/gpu_selection.h"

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
 *          the vulkan-tutorial-style init path in abyssal_graphic_engine.c.
 *
 * @par Français
 *          État Vulkan complet du moteur graphique. Contient instance,
 *          périphérique, swapchain, pipeline et listes de chaînes
 *          (extensions, couches). Rempli par la séquence d'init dans
 *          abyssal_graphic_engine.c.
 */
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
	const char* shadersDir; /**< Directory of the .spv shaders (NULL = "res/shaders"), not owned / Répertoire des shaders .spv (NULL = "res/shaders"), non détenu. */
	
    /*VkAndroidSurfaceCreateInfoKHR surfaceCreateInfo;*/
	VkSurfaceKHR surface; /**< Window surface (KHR) / Surface de fenêtre (KHR). */

	QueueFamilyIndices queueFamilyIndices; /**< Selected queue families / Familles de files choisies. */
	DeviceQueueCreateInfoArray deviceQueueCreateInfoArray; /**< Queue create infos for device / Infos files pour le device. */
	VkDeviceCreateInfo deviceCreateInfo; /**< Logical device create info / Infos création device logique. */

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

	VkRenderPass renderPass; /**< Main render pass / Passe de rendu principale. */
	VkPipelineLayout pipelineLayout; /**< Graphics pipeline layout / Layout du pipeline. */
	VkPipeline graphicsPipeline; /**< Graphics pipeline object / Objet pipeline graphique. */

	VkCommandPool commandPool; /**< Command pool (graphics family) / Pool de commandes. */
	uint32_t commandBuffersCount; /**< Recorded primary command buffers / Nombre de command buffers. */
	VkCommandBuffer* commandBuffers; /**< Primary command buffers / Tampons de commandes primaires. */

	VkSemaphore imageAvailableSemaphore; /**< Image acquired from swapchain / Image acquise. */
	VkSemaphore renderFinishedSemaphore; /**< Render complete before present / Rendu terminé avant present. */
} VulkanDatas;


#ifdef __cplusplus
extern "C"
{
#endif

#ifdef NEED_L_DEFINITION
	#include "abyssal_engine/window_layer.h"

	#ifdef NDEBUG
	const bool enableValidationLayers = false; /**< Disable validation in release / Désactive la validation en release. */
	#else
	const bool enableValidationLayers = true; /**< Enable Vulkan validation layers in debug / Active les couches en debug. */
	#endif

#else
	typedef struct AbyssalWindowDatas AbyssalWindowDatas; /**< Opaque window datas when NEED_L_DEFINITION is off / Opaque si NEED_L_DEFINITION off. */
#endif
typedef struct AbyssalGraphicDatas AbyssalGraphicDatas; /**< Forward decl of graphic datas / Déclaration anticipée. */

/**
 * @brief   Lifecycle callback type for the graphic engine vtable.
 *
 * @par Français
 *          Type de callback de cycle de vie pour la vtable graphique.
 *
 * @param[in,out] datas  Graphic subsystem state.
 * @return  AbyssalReturnInfo with status code and location.
 */
typedef AbyssalReturnInfo (*GraphicEngineFunction)(AbyssalGraphicDatas* datas);

/**
 * @brief   Graphic engine vtable (preinitialize, initialize, run, shutdown, clean).
 *
 * @par Français
 *          Vtable du moteur graphique (preinitialize, initialize, run,
 *          shutdown, clean).
 */
typedef struct AbyssalGraphicEngine
{
	//GraphicEngineFunction initialize;
	GraphicEngineFunction preinitialize; /**< Early Vulkan setup (instance, debug) / Init Vulkan précoce. */
	GraphicEngineFunction initialize; /**< Device through semaphores setup / Device jusqu'aux sémaphores. */
	GraphicEngineFunction run; /**< Per-frame draw path / Chemin de dessin par frame. */
	GraphicEngineFunction shutdown; /**< Soft stop before clean / Arrêt soft avant clean. */
	//GraphicEngineFunction clean;
	AbyssalReturnInfo (*clean)(AbyssalGraphicDatas* datas); /**< Destroy Vulkan objects / Détruit les objets Vulkan. */
} AbyssalGraphicEngine;

/**
 * @brief   Graphic subsystem state: vtable plus VulkanDatas.
 *
 * @par Français
 *          État du sous-système graphique : vtable plus VulkanDatas.
 */
typedef struct AbyssalGraphicDatas
{
	AbyssalGraphicEngine graphicEngine; /**< Bound function table / Table de fonctions liées. */

	VulkanDatas vulkanDatas; /**< Vulkan handles and create-infos / Handles et create-infos Vulkan. */
} AbyssalGraphicDatas;

/**
 * @brief   Build the graphic engine vtable and store it into @p datas.
 *
 * @par Français
 *          Construit la vtable du moteur graphique et la stocke dans @p datas.
 *
 * @param[in,out] datas  Graphic datas to wire (vtable assigned to datas->graphicEngine).
 * @return  Copy of the filled AbyssalGraphicEngine vtable.
 */
AbyssalGraphicEngine abyssalGraphicEngineCreation(AbyssalGraphicDatas *datas);

#ifdef __cplusplus
}
#endif

#endif /* _INC_ABYSSAL_GRAPHIC_ENGINE_H_ */
