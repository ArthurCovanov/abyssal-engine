/**
 * @file    engine_abi.h
 * @brief   INTERNAL: size negotiation of the caller-owned output structs of
 *          the public API (Mission 0008) and the frozen public layouts.
 *
 * @details Every public getter that fills a struct owned by the caller takes
 *          the caller's `sizeof` of that struct (docs/engine-contract.md
 *          §8.20). engine_abi_out_size() turns that size into the number of
 *          bytes the engine may write:
 *            - any size >= sizeof(current struct): sizeof(current struct)
 *              (a bigger, newer caller struct keeps its tail untouched);
 *            - a published snapshot size (the full size of the struct in an
 *              earlier API version, always the offset of the first field
 *              appended after it): exactly that prefix of the current layout;
 *            - anything else (0, 1..3, a size inside a field or between two
 *              fields, a size older than the negotiation): 0 = refused, the
 *              getter returns INVALID_PARAMETER_EXCEPTION and writes nothing.
 *          The snapshot lists start at API v16 (the first version with the
 *          size argument): no earlier caller can pass a size, so no earlier
 *          layout is accepted. A version that appends fields adds the previous
 *          size (offsetof its first new field) to the list of that struct.
 *          The getters fill a complete struct of the current layout and copy
 *          the accepted prefix (engine_abi_copy_out()): never a torn field.
 *
 *          The _Static_asserts below freeze what a top-level size cannot
 *          re-layout (nested structs, the counts of their arrays, handles, the
 *          by-value AbyssalReturnInfo, config / host which have no size
 *          argument) and the v16 sizes of the negotiated structs on 64-bit
 *          targets (every shipped ABI): they document the frozen layouts,
 *          they are 64-bit only, and the build does not consult the
 *          published-snapshot list — `ENGINE_ABI_OUT_SIZE` passes `NULL, 0`,
 *          so getters accept any size `>= sizeof(current struct)` and refuse
 *          the rest; a missing snapshot entry never fails the build.
 *          When a struct is appended to, the next append must pass a per-type
 *          snapshot table into `ENGINE_ABI_OUT_SIZE` and add the previous
 *          size (offset of its first new field) to that type's list; the
 *          `_v16` link suffix stays — compatibility is kept by the `_v16`
 *          suffix, not by a v17 rename.
 *
 * @par Français
 *          Négociation de taille des structures de sortie fournies par
 *          l'appelant : la taille annoncée donne le nombre d'octets écrits
 *          (>= taille courante : la taille courante ; instantané publié : ce
 *          préfixe ; sinon refus INVALID_PARAMETER_EXCEPTION sans écriture).
 *          Les instantanés commencent à l'API v16. Les _Static_assert figent
 *          les dispositions que la taille ne peut pas négocier.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_ENGINE_ABI_H_
#define _INC_ENGINE_ABI_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "api/engine.h"

/**
 * @brief   Bytes to write for a caller struct of struct_size bytes.
 * @param   struct_size     sizeof of the caller's struct (the getter argument).
 * @param   current_size    sizeof of the struct in this engine.
 * @param   snapshots       Published snapshot sizes (each < current_size), may be NULL when count is 0.
 * @param   snapshot_count  Entries of snapshots.
 * @return  current_size, a snapshot size, or 0 when struct_size is refused.
 *
 * @par Français
 *          Octets à écrire pour une structure appelante de struct_size octets ; 0 = refus.
 */
static inline uint32_t engine_abi_out_size(uint32_t struct_size, uint32_t current_size, const uint32_t* snapshots,
                                           uint32_t snapshot_count)
{
	uint32_t i = 0;
	if(struct_size >= current_size)
		return current_size;
	for(i = 0; i < snapshot_count; i++)
	{
		if(struct_size == snapshots[i])
			return struct_size;
	}
	return 0;
}

/**
 * @brief   Copy the accepted prefix of a filled struct to the caller.
 * @param   out     Caller struct (not NULL).
 * @param   filled  Complete struct of the current layout.
 * @param   bytes   Result of engine_abi_out_size() (> 0).
 *
 * @par Français
 *          Copie le préfixe accepté d'une structure remplie vers l'appelant.
 */
static inline void engine_abi_copy_out(void* out, const void* filled, uint32_t bytes)
{
	memcpy(out, filled, bytes);
}

/** Published snapshots of abyssal_engine_memory_stats: its first v16 layout (before the Mission 0011 tail). */
#define ENGINE_ABI_MEMORY_STATS_SNAPSHOT_COUNT 1u
static const uint32_t k_engine_abi_memory_stats_snapshots[ENGINE_ABI_MEMORY_STATS_SNAPSHOT_COUNT] = { 648u };

/** Size argument accepted for abyssal_engine_memory_stats (current layout or its published snapshot). */
#define ENGINE_ABI_MEMORY_STATS_SIZE(struct_size)                                                                         \
	engine_abi_out_size((struct_size), (uint32_t)sizeof(abyssal_engine_memory_stats), k_engine_abi_memory_stats_snapshots, \
	                    ENGINE_ABI_MEMORY_STATS_SNAPSHOT_COUNT)

/** Size argument accepted for one of the negotiated structs of API v16 (no published snapshot below v16). */
#define ENGINE_ABI_OUT_SIZE(type, struct_size) engine_abi_out_size((struct_size), (uint32_t)sizeof(type), NULL, 0u)

/* ------------------------------------------------------------------ */
/* Frozen layouts / dispositions figées                                */
/* ------------------------------------------------------------------ */

// Counts of the nested arrays: growing one would re-layout memory_stats mid-struct
// Nombres d'éléments des tableaux imbriqués : les agrandir déplacerait les champs suivants
_Static_assert((int)ABYSSAL_MEMORY_CATEGORY_COUNT == 4, "memory_stats.category[] / physical[] are frozen (API v16)");
_Static_assert((int)ABYSSAL_RESOURCE_KIND_COUNT == 5, "memory_stats.live[] is frozen (API v16)");
_Static_assert(ABYSSAL_ENGINE_GPU_NAME_SIZE == 256, "abyssal_engine_gpu.name is frozen (API v16)");
_Static_assert(ABYSSAL_AUDIO_DEVICE_NAME_SIZE == 256, "abyssal_engine_audio_device_info.name is frozen (API v16)");
_Static_assert(ABYSSAL_AUDIO_DRIVER_NAME_SIZE == 32, "abyssal_engine_audio_device_info.driver is frozen (API v16)");
_Static_assert(sizeof(abyssal_engine_audio_device_info) == 308, "abyssal_engine_audio_device_info v16 layout: grow only at the tail");
// Handles written through create_* / load_asset / asset_texture: one 64-bit id, never negotiated
// Poignées : un identifiant 64 bits, jamais négocié
_Static_assert(sizeof(abyssal_engine_buffer) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_texture) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_sampler) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_binding_set) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_graphics_pipeline) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_asset) == sizeof(uint64_t), "handle layout is frozen");
_Static_assert(sizeof(abyssal_engine_voice) == sizeof(uint64_t), "handle layout is frozen");
// Audio inputs (Mission 0009): read with this layout only, so frozen; they carry reserved fields for later use
// Entrées audio : lues avec cette disposition seulement, donc figées ; champs réservés pour plus tard
_Static_assert(sizeof(abyssal_engine_audio_desc) == 16, "audio_desc (input, no size argument) is frozen");
_Static_assert(sizeof(abyssal_engine_play_desc) == 16, "play_desc (input, no size argument) is frozen");
// abyssal_engine_last_error returns it BY VALUE (written by the callee into caller storage): frozen on every ABI
// Retournée par valeur (écrite par l'appelé chez l'appelant) : figée sur toutes les ABI
_Static_assert(sizeof(AbyssalReturnInfo) == 4u * sizeof(void*), "AbyssalReturnInfo (returned by value) is frozen");

#if UINTPTR_MAX == UINT64_MAX
// v16 sizes on 64-bit targets (Windows x64, Linux x86-64, Android arm64-v8a / x86_64)
// Tailles v16 sur cibles 64 bits
_Static_assert(sizeof(abyssal_engine_memory_category_stats) == 80, "nested in memory_stats: frozen");
_Static_assert(sizeof(abyssal_engine_memory_physical_stats) == 40, "nested in memory_stats: frozen");
_Static_assert(offsetof(abyssal_engine_memory_stats, spatial_overflow_current_bytes) == 648,
               "first v16 memory_stats layout (648 bytes) = its published snapshot");
_Static_assert(sizeof(abyssal_engine_memory_stats) == 688, "v16 size with the Mission 0011 tail: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_memory_failure) == 48, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_frame_stats) == 104, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_frame_info) == 80, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_asset_stats) == 64, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_mesh_asset) == 32, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_audio_asset) == 24, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_gpu) == 264, "v16 size: add a snapshot before changing it");
_Static_assert(sizeof(abyssal_engine_audio_stats) == 80, "v16 size (Mission 0009): add a snapshot before changing it");
// No size argument: config_init writes sizeof(config), create reads it after the api_version check
// Sans argument de taille : config_init écrit sizeof(config), create la lit après api_version
_Static_assert(sizeof(abyssal_engine_config) == 208, "config has no size argument: frozen (negotiate before growing it)");
_Static_assert(sizeof(abyssal_engine_host) == 56, "host has no size argument: frozen (negotiate before growing it)");
#endif

#endif /* _INC_ENGINE_ABI_H_ */
