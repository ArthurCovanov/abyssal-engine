/**
 * @file    vulkan_version.h
 * @brief   INTERNAL: Vulkan version negotiation and device extension check
 *          (pure: Vulkan headers only, no loader call).
 *
 * @details Design DESIGN-0003 A.7: the engine requires Vulkan 1.1.
 *            instance: apiVersion = min(loader version, VULKAN_VERSION_MAX);
 *                      a loader below VULKAN_VERSION_MIN (or without
 *                      vkEnumerateInstanceVersion, i.e. 1.0) is refused;
 *            device:   effective version = min(instance apiVersion,
 *                      VkPhysicalDeviceProperties.apiVersion); a device whose
 *                      effective version is below VULKAN_VERSION_MIN is not
 *                      suitable.
 *          VULKAN_VERSION_MAX is the highest version the engine has a code
 *          path for (1.1 today); it is raised only by the step that adds an
 *          optional higher-version path. Versions are compared on
 *          major.minor (the patch number never matters); a non-zero variant
 *          (not the Vulkan API) is never supported.
 *          Device extensions: only the required ones are enabled; the check
 *          below tells which required one is missing (none enabled "just in
 *          case"). Tested without GPU by tst/031_test_vulkan_version.c.
 *
 * @par Français
 *          Négociation de version Vulkan (socle 1.1) et vérification des
 *          extensions device requises, sans appel au loader.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_VULKAN_VERSION_H_
#define _INC_VULKAN_VERSION_H_

#include <stdint.h>

#include <vulkan/vulkan.h>

/** Lowest Vulkan version the engine runs on. / Version minimale. */
#define VULKAN_VERSION_MIN VK_API_VERSION_1_1

/** Highest Vulkan version the engine has a code path for (instance apiVersion cap). */
#define VULKAN_VERSION_MAX VK_API_VERSION_1_1

/**
 * @brief   apiVersion to request for the instance.
 *
 * @par Français
 *          apiVersion à demander pour l'instance.
 *
 * @param[in] loader_version  vkEnumerateInstanceVersion result (VK_API_VERSION_1_0
 *                            when the loader does not export it).
 * @return  min(loader_version, VULKAN_VERSION_MAX) on major.minor, or 0 when
 *          the loader is below VULKAN_VERSION_MIN (or not the Vulkan variant).
 */
uint32_t vulkan_version_instance_request(uint32_t loader_version);

/**
 * @brief   Effective version of a device: min(instance, device) on major.minor
 *          (0 when either is not the Vulkan variant).
 *
 * @par Français
 *          Version effective d'un device.
 */
uint32_t vulkan_version_effective(uint32_t instance_version, uint32_t device_version);

/** 1 when an effective version reaches VULKAN_VERSION_MIN. */
int vulkan_version_supported(uint32_t effective_version);

/**
 * @brief   First required extension the device does not expose.
 *
 * @par Français
 *          Première extension requise absente du device.
 *
 * @return  Index in required of the first missing name, or -1 when all are
 *          available (extra available extensions are ignored, never enabled).
 */
int vulkan_extensions_missing(const char* const* required, uint32_t required_count,
                              const VkExtensionProperties* available, uint32_t available_count);

#endif /* _INC_VULKAN_VERSION_H_ */
