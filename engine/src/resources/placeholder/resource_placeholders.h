/**
 * @file    resource_placeholders.h
 * @brief   INTERNAL: per-type placeholder table of the resource manager.
 *
 * @details One placeholder payload per resource type, built by the type's
 *          loader (make_placeholder) when the loader is registered and
 *          returned by resource_get for a FAILED entry. Placeholders are
 *          not slots: they are never in the cache, never evicted by
 *          unload_unused or budget pressure, and are destroyed once at
 *          shutdown by the manager (through the owning loader's destroy).
 *          Fixed-size table embedded in the manager: no allocation here.
 *
 * @par Français
 *          Table des placeholders par type. Un placeholder par type,
 *          construit par le loader à l'enregistrement, rendu par
 *          resource_get pour une entrée FAILED. Jamais dans le cache, jamais
 *          évincé, détruit une fois à l'arrêt. Table fixe, sans allocation.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RESOURCE_PLACEHOLDERS_H_
#define _INC_RESOURCE_PLACEHOLDERS_H_

#include "resources/resource_types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief   One placeholder.
 *
 * @par Français
 *          Un placeholder.
 */
typedef struct resource_placeholder
{
	resource_type type; /**< Owning type. / Type propriétaire. */
	void* payload;      /**< Built by the loader, owned by the table user. / Construit par le loader. */
	size_t cpu_bytes;   /**< Reported by the loader. / Déclaré par le loader. */
	size_t gpu_bytes;
} resource_placeholder;

/**
 * @brief   Fixed table (one entry per loader at most).
 *
 * @par Français
 *          Table fixe (au plus une entrée par loader).
 */
typedef struct resource_placeholder_table
{
	resource_placeholder items[RES_MAX_LOADERS];
	uint32_t count;
} resource_placeholder_table;

/** Empty the table without destroying anything. / Vide la table sans rien détruire. */
void resource_placeholders_init(resource_placeholder_table* table);

/**
 * @brief   Store the placeholder of type.
 *
 * @par Français
 *          Mémorise le placeholder du type.
 *
 * @return  RETURN_SUCCESS, NULL_POINTER_EXCEPTION (table or payload),
 *          INVALID_PARAMETER_EXCEPTION (type RES_NONE or already present),
 *          RESOURCE_TABLE_FULL_EXCEPTION.
 */
AbyssalReturnCode resource_placeholders_add(resource_placeholder_table* table, resource_type type, void* payload,
	size_t cpu_bytes, size_t gpu_bytes);

/** Placeholder payload of type, NULL if none. / Placeholder du type, NULL si aucun. */
const void* resource_placeholders_find(const resource_placeholder_table* table, resource_type type);

/**
 * @brief   Remove and return the last entry (shutdown loop: the caller
 *          destroys the payload with the owning loader).
 *
 * @par Français
 *          Retire et rend la dernière entrée (boucle d'arrêt).
 *
 * @return  1 if an entry was popped into out, 0 when empty.
 */
int resource_placeholders_pop(resource_placeholder_table* table, resource_placeholder* out);

/** Count and byte totals (any out may be NULL). / Nombre et totaux d'octets. */
void resource_placeholders_totals(const resource_placeholder_table* table, uint32_t* count, size_t* cpu_bytes,
	size_t* gpu_bytes);

#ifdef __cplusplus
}
#endif

#endif /* _INC_RESOURCE_PLACEHOLDERS_H_ */
