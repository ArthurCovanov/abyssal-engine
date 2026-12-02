/**
 * @file    retire_queue.h
 * @brief   INTERNAL: deferred destruction queue ("retire queue"): a destroyed
 *          resource is released only once the GPU has finished every
 *          submission that could reference it (serial based).
 *
 * @details Design DESIGN-0003 §3.4 and A.4. The queue is INTRUSIVE: every
 *          retirable resource carries its own retire_link inside its record
 *          (allocated with the resource, so counted and refusable like it):
 *          retire_queue_push never allocates and can never fail. Entries are
 *          kept in FIFO order, which is also serial order (a pushed serial
 *          lower than the tail's is raised to it: never earlier, only later).
 *
 *          Collection releases the entries whose serial is <= the completed
 *          serial, oldest first, at most `limit` entries per call (the engine
 *          passes engine_tuning.retire_per_frame on the frame path): the
 *          rest stays queued for a later call, it is never dropped and never
 *          an error. Each entry is handed to the handler of its kind
 *          (resource-kind callback) AFTER being unlinked, so the handler may
 *          release the memory holding the link.
 *
 * @par Français
 *          File de retrait intrusive : le maillon est dans la ressource, donc
 *          `push` n'alloue jamais ; retrait par numéro de série terminé,
 *          borné par appel, le reste attend l'appel suivant.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_RETIRE_QUEUE_H_
#define _INC_RETIRE_QUEUE_H_

#include <stdint.h>

#include "memory/memory_accounting.h"

/** Kinds of retirable resources (one handler each). */
typedef enum retire_kind
{
	RETIRE_KIND_GRAPHICS_PIPELINE = 0,  /**< A graphics pipeline slot (rendering/pipeline/pipeline_store.h). */
	RETIRE_KIND_BUFFER,                 /**< A buffer slot (rendering/buffer/buffer_store.h). */
	RETIRE_KIND_UPLOAD,                 /**< A recorded upload: staging buffer + record (buffer_store.h). */
	RETIRE_KIND_TEXTURE,                /**< A texture slot (rendering/texture/texture_store.h). */
	RETIRE_KIND_TEXTURE_UPLOAD,         /**< A recorded texture upload: staging buffer + record (texture_store.h). */
	RETIRE_KIND_SAMPLER,                /**< A sampler slot (rendering/texture/sampler_store.h). */
	RETIRE_KIND_BINDING_SET,            /**< A binding set slot (rendering/binding/binding_set_store.h). */
	RETIRE_KIND_BINDING_SET_RETIREE,    /**< A replaced descriptor set (binding_set_store.h). */
	RETIRE_KIND_SET_LAYOUT,             /**< A set layout whose last reference went (rendering/binding/set_layout_cache.h). */
	RETIRE_KIND_TRANSIENT_RING,         /**< A transient ring buffer replaced by a growth (core/engine_transient.c). */
	RETIRE_KIND_COUNT
} retire_kind;

/** No per-call bound: retire_queue_collect releases every ready entry. */
#define RETIRE_QUEUE_UNBOUNDED UINT32_MAX

/** Link stored INSIDE each retirable resource record. Zeroed = not queued. */
typedef struct retire_link
{
	struct retire_link* next;  /**< Next entry (NULL = last). */
	uint64_t serial;           /**< Released once the completed serial reaches it. */
	uint64_t bytes;            /**< Logical bytes the resource still holds (pending_release statistics). */
	uint32_t category;         /**< memory_category of bytes. */
	uint32_t kind;             /**< retire_kind: selects the handler. */
	uint8_t queued;            /**< 1 between push and its handler call. */
} retire_link;

/** Release one entry (already unlinked). context = the queue's context. */
typedef void (*retire_handler)(void* context, retire_link* link);

/** A queue. Fields are read by tests; only the functions below modify them. */
typedef struct retire_queue
{
	retire_link* head;                          /**< Oldest entry (NULL = empty). */
	retire_link* tail;                          /**< Newest entry. */
	uint32_t count;                             /**< Entries queued. */
	uint64_t pushed;                            /**< Entries pushed since init. */
	uint64_t released;                          /**< Entries handed to their handler since init. */
	uint64_t pending_bytes[MEMORY_CATEGORY_COUNT]; /**< Sum of the queued links' bytes per category
	                                                    (pending_release of the memory statistics). */
	uint64_t pending_underflow_count;            /**< Times release subtracted more than pending_bytes
	                                                 (saturated at 0; same class as over_release_count).
	                                                 / Fois où le retrait a soustrait plus que pending. */
	uint64_t pending_underflow_bytes;            /**< Sum of excess bytes discarded by pending saturation
	                                                 (never wraps pending_bytes below 0).
	                                                 / Octets d'excès jetés par saturation pending. */
	retire_handler handlers[RETIRE_KIND_COUNT]; /**< Per kind; NULL = entry released without callback. */
	void* context;                              /**< First argument of every handler. */
} retire_queue;

/** Empty queue, no handler (no allocation). */
void retire_queue_init(retire_queue* queue, void* context);

/** Handler of kind (kind < RETIRE_KIND_COUNT). */
void retire_queue_set_handler(retire_queue* queue, retire_kind kind, retire_handler handler);

/**
 * @brief   Append link (not queued) with its kind and serial. O(1), never
 *          allocates, never fails. serial is raised to the tail's serial when
 *          lower, so FIFO order stays serial order.
 *
 * @par Français
 *          Ajoute le maillon (jamais d'allocation, jamais d'échec).
 */
void retire_queue_push(retire_queue* queue, retire_link* link, retire_kind kind, uint64_t serial);

/**
 * @brief   retire_queue_push for a resource still holding bytes of category
 *          (category < MEMORY_CATEGORY_COUNT): counted in pending_bytes until
 *          its handler runs. Never allocates.
 *
 * @par Français
 *          Ajout avec les octets encore détenus (statistique pending_release).
 */
void retire_queue_push_counted(retire_queue* queue, retire_link* link, retire_kind kind, uint64_t serial,
                               memory_category category, uint64_t bytes);

/**
 * @brief   Release the oldest entries whose serial <= completed_serial, at most
 *          limit of them (RETIRE_QUEUE_UNBOUNDED = no bound). Stops at the
 *          first entry not ready (serial order).
 *
 * @par Français
 *          Retire au plus `limit` entrées terminées, les plus anciennes d'abord.
 *
 * @return  Entries released.
 */
uint32_t retire_queue_collect(retire_queue* queue, uint64_t completed_serial, uint32_t limit);

/**
 * @brief   Release EVERY entry whatever its serial (engine teardown, after a
 *          full GPU wait).
 *
 * @par Français
 *          Vide toute la file (démontage, après attente complète du GPU).
 *
 * @return  Entries released.
 */
uint32_t retire_queue_flush(retire_queue* queue);

#endif /* _INC_RETIRE_QUEUE_H_ */
