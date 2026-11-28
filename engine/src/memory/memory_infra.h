/**
 * @file    memory_infra.h
 * @brief   INTERNAL: the CLOSED list of infrastructure allocations that the
 *          controlled memory policy never refuses (DESIGN-0003 Addendum A.1).
 *
 * @details An infrastructure allocation is one the renderer / backend makes
 *          by itself to exist and present an image, whose size depends only
 *          on the device and the surface. It is still COUNTED in its category
 *          (infra_current / infra_peak) and an overrun of a budget is reported
 *          (WARNING once per episode, frame_stats.over_budget_mask, counters).
 *          Everything else, application render targets included, is
 *          refusable. Adding an entry requires a revision of the design; the
 *          callers of the forced functions are checked against a whitelist by
 *          tst/check_frame_alloc.sh.
 *
 * @par Français
 *          Liste FERMÉE des allocations d'infrastructure jamais refusées par
 *          la politique contrôlée (toujours comptées, dépassement signalé).
 *          Toute nouvelle entrée exige une révision du design.
 *
 * @note    Abyssal Engine
 */

#ifndef _INC_MEMORY_INFRA_H_
#define _INC_MEMORY_INFRA_H_

/** Kind of a forced allocation; values equal abyssal_engine_memory_infra (api/engine.h). */
typedef enum engine_infra_kind
{
	ENGINE_INFRA_NONE = 0,       /**< Default: every application request, refusable. Rejected by the forced functions. */
	ENGINE_INFRA_CORE_STATE,     /**< Central state of abyssal_engine_create (HOST). */
	ENGINE_INFRA_FRAME_CONTEXT,  /**< Command pool, per frame slot command buffer / fence / semaphore (no engine bytes today). */
	ENGINE_INFRA_SWAPCHAIN,      /**< Swapchain images: GPU bytes ESTIMATED as width x height x texel size x images. */
	ENGINE_INFRA_SWAPCHAIN_PASS, /**< Render pass of the default pass and its framebuffers (no engine bytes today). */
	ENGINE_INFRA_COUNT           /**< Number of kinds, not a kind. */
} engine_infra_kind;

#endif /* _INC_MEMORY_INFRA_H_ */
