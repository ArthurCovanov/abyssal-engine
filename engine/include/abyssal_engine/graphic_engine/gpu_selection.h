/**
 * @file    gpu_selection.h
 * @brief   Pure helpers to identify and select a physical GPU.
 *
 * @details Declares the GPU request (@c GpuSelection) filled from the
 *          configuration and command line, a minimal device description
 *          (@c GpuDescription) and pure functions that parse a
 *          "VVVV:DDDD" identity, compute the instance rank of a device and
 *          find the requested device in a list. No Vulkan call is made here
 *          so the functions can be unit-tested without a GPU. The rules are
 *          those of docs/engine-contract.md.
 *
 * @par Français
 *          Fonctions pures pour identifier et choisir un GPU physique.
 *          Déclare la demande de GPU (@c GpuSelection) issue de la
 *          configuration et de la ligne de commande, une description
 *          minimale de périphérique (@c GpuDescription) et des fonctions
 *          pures qui analysent une identité "VVVV:DDDD", calculent le rang
 *          d'instance d'un périphérique et retrouvent le périphérique demandé.
 *          Aucun appel Vulkan : testable sans GPU. Règles décrites dans
 *          docs/engine-contract.md.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_GPU_SELECTION_H_
#define _INC_GPU_SELECTION_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   GPU requested by the configuration / command line.
 *
 * @par Français
 *          GPU demandé par la configuration / la ligne de commande.
 */
typedef struct
{
	int hasId;          /**< Non-zero when vendorID/deviceID are set. / Non nul si vendorID/deviceID sont renseignés. */
	uint32_t vendorID;  /**< Requested vendor id. / Identifiant fabricant demandé. */
	uint32_t deviceID;  /**< Requested device id. / Identifiant périphérique demandé. */
	uint32_t instance;  /**< Rank among devices sharing the id. / Rang parmi les périphériques de même id. */
	const char* name;   /**< Requested name (not owned, may be NULL). / Nom demandé (non détenu, peut être NULL). */
} GpuSelection;

/**
 * @brief   Minimal description of an enumerated physical device.
 *
 * @par Français
 *          Description minimale d'un périphérique physique énuméré.
 */
typedef struct
{
	uint32_t vendorID;  /**< VkPhysicalDeviceProperties::vendorID. / Identifiant fabricant. */
	uint32_t deviceID;  /**< VkPhysicalDeviceProperties::deviceID. / Identifiant périphérique. */
	const char* name;   /**< Device name (not owned). / Nom du périphérique (non détenu). */
} GpuDescription;

/**
 * @brief   Parse a "VVVV:DDDD" hexadecimal GPU identity.
 *
 * @par Français
 *          Analyse une identité GPU hexadécimale "VVVV:DDDD".
 *
 * @param[in]  text      Text to parse (1 to 8 hex digits on each side).
 * @param[out] vendorID  Receives the vendor id on success.
 * @param[out] deviceID  Receives the device id on success.
 * @return  1 on success, 0 if the text is NULL or malformed (outputs untouched).
 */
int gpuSelectionParseId(const char* text, uint32_t* vendorID, uint32_t* deviceID);

/**
 * @brief   Tell whether a selection requests a specific device.
 *
 * @par Français
 *          Indique si une sélection demande un périphérique précis.
 *
 * @param[in] selection  Selection to test (may be NULL).
 * @return  1 if an id or a non-empty name is set, 0 otherwise.
 */
int gpuSelectionIsRequested(const GpuSelection* selection);

/**
 * @brief   Rank of a device among the devices that share its vendor:device id.
 *
 * @par Français
 *          Rang d'un périphérique parmi ceux qui partagent son id
 *          fabricant:périphérique.
 *
 * @param[in] devices  Device list in enumeration order.
 * @param[in] count    Number of devices.
 * @param[in] index    Index of the device (must be < count).
 * @return  0-based instance rank (0 if index is out of range).
 */
uint32_t gpuSelectionInstanceOf(const GpuDescription* devices, uint32_t count, uint32_t index);

/**
 * @brief   Find the requested device in a list.
 *
 * @par Français
 *          Retrouve le périphérique demandé dans une liste.
 *
 * @param[in] devices    Device list in enumeration order.
 * @param[in] count      Number of devices.
 * @param[in] selection  Request: id + instance first, else first exact name.
 * @return  Index of the requested device, or -1 if nothing is requested or
 *          the requested device is absent.
 */
int gpuSelectionFind(const GpuDescription* devices, uint32_t count, const GpuSelection* selection);

#ifdef __cplusplus
}
#endif

#endif /* _INC_GPU_SELECTION_H_ */
