# Resource Manager — Phase 1: analysis and architecture proposal

Status: PROPOSAL (Mission-20261126, phase 1). No source file was modified. Phase 2 starts
only after the decisions of §9 are confirmed.
Every statement about existing code below was checked against the sources of branch
`agent/devl/no-goto-globals` (HEAD `dd869c9`).

## 0. Decisions taken by the user (2026-11-26) — they override the text below

- D1 module in `engine/src/resources/` inside `libabyssal_engine`: **yes**.
- D2 **no threads for now**: synchronous mode only (`update()` runs jobs inline). No pthread, no worker, no mutex in Phase 2; the code is structured so a queue can be added later. Async loading moves out of the current scope.
- D3 manifest: line-based text: accepted.
- D4 dependencies released at actual unload: **yes**.
- D5 **no `abyssal_` prefix on internal symbols** (skill `abyssal-naming-no-prefix`): read every `abyssal_resource_*`, `abyssal_asset_*`, `abyssal_fs`, `ABYSSAL_RES_*` below as `resource_*`, `asset_*`, `file_system`, `RES_*`. The prefix is only for a public facade, added if the module becomes app-visible.
- D6 standalone object owned by the host, `update(now_ns)` beside `frame()`: yes.
- D7 renderer upload API and GPU/OpenAL integration: later.
- Tests are run in MSYS2 (UCRT64) only; no WSL.

## 1. Analysis of the existing code

### 1.1 Layout and conventions (docs/CONVENTIONS.md, docs/architecture.md)

- One git repo per component; resource code belongs to `abyssal-engine/engine/src/resources/`.
- Headers sit next to their `.c`; the only include root is `engine/src`, includes are
  `"<area>/<file>.h"`. File names: `snake_case`, no `abyssal_` prefix. Symbols keep the
  `abyssal_` / `Abyssal` prefix.
- Plain C tests are `tst/0NN_test_<subject>.c` with NN >= 10 (engine uses 011-016; **017+ is free**),
  registered both in `bld/Makefile_tests` and `CMakeLists.txt` (CTest). Both build systems must list
  the same sources.
- Code style: tabs, Allman braces, `NULL == x` comparisons, bilingual Doxygen headers
  (English, then `@par Français`).
- Standing rules (audit-globals-and-jumps.md): **no `goto`, no mutable global / file-scope
  `static` / non-const static local.** Callbacks carry a `void* user`. Status vocabulary: `return_codes.h`
  (X-macro tables, `CREATE_RETURN_INFO`), new codes are **appended** (precedent: `GRAPHICS_SHADER_EXCEPTION`).
- Engine invariants that matter here:
  - the engine does **no file IO** (host/platform reads files: `platform/glfw/src/resources/file_loader.c`,
    `platform/android/src/android_assets.c`; whole-file reads into a malloc'd buffer);
  - one thread owns the engine; **no engine thread**, no lock (architecture §7);
  - engine memory is one host-provided block carved by `memory/arena.c`; zero allocation in the
    frame path (gate `tst/check_frame_alloc.sh` scans `api core core/frame events memory
    rendering/description rendering/pipeline rendering/cmd` plus the per-frame functions of
    `rendering/vulkan/vulkan_renderer.c`);
  - no GLFW/NDK in `engine/` (gate `check_glfw_free.sh`);
  - the engine public header (`api/engine.h`, API v10) must not need Vulkan or OpenAL headers.

### 1.2 What exists in `engine/src/resources/` and neighbours

| Item | State (verified) | Verdict |
|---|---|---|
| `resources_manager.{h,c}` | vtable of 4 stubs that only `printf`; `loadResourceByName/Hash`, `ifResourceLoaded` never assigned; `Resource{id,type,name,datas}`, `ResourcesSet`. **Nothing references it** (no caller in engine, platform, apps, tests; only the two build files list the `.c`). | Replace. Legacy `AbyssalXxxDatas` + vtable style comes from the pre-phase-B architecture (`AbyssalDatas` no longer exists). No consumer, so replacing breaks nothing. |
| `resources_loader.h` | `load_texture/load_text/load_image` declared, never defined; **`load_resource_by_type` is a non-static, non-inline function defined in a header** (multiple-definition at link as soon as two files include it). | Replace. |
| `png.{h,c}` | `load_png_image` (libpng, RGBA8 out, `fopen`, `setjmp`). **`png.h` does not compile** (missing `;` after `int height` and after the prototype) and `png.c` is not in `CMakeLists.txt` nor in `bld/Makefile_engine` — dead code. | Reuse the libpng conversion logic (strip16, palette, tRNS, add alpha) but read from a memory buffer (`png_set_read_fn`) so decoding does not depend on `fopen`. Fix header. |
| `audio/audio_engine.c` | `load_ogg` = `fopen` + `ov_open` + `alGenBuffers` + `alBufferData` in one function (decode and AL creation fused); `playSword` opens/closes a device per call with a hard-coded path. Not called by the frame. | Reuse the vorbis decode loop (split: PCM decode vs `alBufferData`). Do **not** reuse `playSword`/device handling. |
| `core/threads_manager.{h,c}` | 4 stubs printing to stdout; no thread anywhere in `engine/src` or `platform/glfw/src` (grep `pthread/thrd/mtx_/CreateThread/stdatomic`: none). | Not reusable as is. Worker pool is new code. |
| `memory/arena.{h,c}` | Linear measure-then-carve arena, never frees. | Reuse the idea for fixed-size tables only; payloads need individual free, so a separate allocator is required. |
| `core/return_codes.*`, `*_exceptions.h` | X-macro codes, `AbyssalReturnInfo{code,message,file,line}`. Already has `FILE_NOT_FOUND_EXCEPTION`, `EMPTY_DATAS_EXCEPTION`, `NULL_POINTER_EXCEPTION`, `MEMORY_ALLOCATION_EXCEPTION`, `INVALID_PARAMETER_EXCEPTION`, `AUDIO_*`, `GRAPHICS_SHADER_EXCEPTION`. | Reuse. Append resource-specific codes (§6). |
| `abyssal_engine_host` (engine.h) | callbacks `present`, `log`, Vulkan surface bridge. `log(user, level, msg)` sink. | Reuse the log sink for diagnostics (no `printf`). |
| Platform file helpers | `abyssal_platform_glfw_read_file` / `android_assets_read` already implement "whole file into aligned malloc buffer". | Become the two first `abyssal_fs` implementations (thin wrappers). |
| Vulkan renderer | one pipeline for the v0 triangle; **no buffer / image / sampler / memory-allocation code** (grep `vkCreateImage vkAllocateMemory vkCreateBuffer`: none); single `graphicsQueue`, no transfer queue; everything on the engine thread. Internal to the engine (`rendering/renderer.h`). | **Conflict**: GPU loaders need a renderer upload API that does not exist. Handled by a backend interface (§4.4); the Vulkan implementation is Phase 3 and needs a renderer extension. |
| OpenAL | device+context opened inside `playSword` only; no engine-level audio state. | Same: backend interface; real OpenAL device ownership is a Phase 3 decision. |
| Shaders | `engine.h` v0 contract: host loads SPIR-V and passes blobs in `abyssal_engine_config.shaders`; engine copies them. | Not touched. A `SHADER` resource type (SPIR-V blob, validated with `engine_shaders_valid`) is added for future use; it does **not** replace the v0 contract. |
| Tests/gates | plain C 011-016, shell gates, Catch2 suites (Makefile only). | New tests 017+ in plain C; same gate style. |

### 1.3 Conflicts with the mission, and how the design resolves them

| # | Conflict | Resolution |
|---|---|---|
| C1 | "engine does no file IO" vs Resource Manager reads files | File access goes through an injected `abyssal_fs` vtable (host/platform implements it). The RM core never calls `fopen`. |
| C2 | "no engine thread, no lock" vs async loading with workers | The RM is a **separate object** with its own mutex and workers. The `abyssal_engine_*` API keeps its single-thread contract and is not modified. Workers do read+decode only; no engine/Vulkan/OpenAL call from a worker. |
| C3 | Engine memory is one host block, zero-alloc frame | RM does not live in that block (no `engine.h` change, no API version bump). It allocates through an injectable allocator at create/load time; the per-frame `update()` is allocation-free in steady state. RM files are outside the `check_frame_alloc` directories. |
| C4 | `png.h` broken, `resources_loader.h` defines a function in a header, stubs unused | Replaced (§1.2). |
| C5 | Vulkan/OpenAL objects are created only by renderer/audio code that has no resource API | Backend interfaces; RM core has no `vulkan.h`/`al.h` dependency (no circular dependency). |
| C6 | Engine reads no clock | RM time is injected: `update(rm, now_ns)`, same `now_ns` the host already gives `abyssal_engine_frame`. |
| C7 | Android CMake excludes `resources/` and `audio/` | RM core is portable C (no libpng/vorbis); only `resources/loaders/{png,ogg}` are desktop-gated. Android CMake gets the core file list in Phase 2. |

## 2. Module split (four responsibilities kept)

```
                 consumers (renderer, audio, game code)
                                  |  handles only
                                  v
 +------------------------ resource_manager ------------------------+
 | registry slots · refcount · cache/LRU · dependencies · stats      |
 | async queue (jobs) · finalize queue · update(now_ns)              |
 +----+------------------+--------------------+----------------------+
      | lookup/declare   | read bytes         | decode / finalize / destroy
      v                  v                    v
 asset_registry       file_system         resource_loader (per type)
 id<->path<->type     abyssal_fs vtable   loaders/ text, image(png), audio(ogg),
 dev scan / manifest  (host implements)   shader, model, texture(GPU), sound(AL)
                                              |
                                              v  (interfaces owned by resources/)
                                   rm_gpu_backend    rm_audio_backend
                                   (renderer later)  (audio later)
```

Dependency direction (no cycles): `resource_manager` -> `asset_registry`, `file_system`(interface),
`resource_loader`(interface), `return_codes`. Loaders -> their decoder library + backend interface.
Nothing in `resources/` includes `rendering/` or `audio/`; the renderer/audio code implements the
backend interfaces and is wired by the host at `create`.

Files (all in `engine/src/resources/`, headers beside sources):

| File | Content |
|---|---|
| `file_system.h` | `abyssal_fs` vtable (interface only, no `.c`) |
| `asset_registry.{h,c}` | inventory: declare/lookup by id and by path, dev scan, manifest parse |
| `resource_manager.{h,c}` | public API, registry slots, refcount, cache, dependencies, stats |
| `resource_queue.{h,c}` | internal: job ring, worker threads, finalize queue (the only file touching pthread) |
| `resource_loader.h` | `abyssal_resource_loader` vtable, loader context |
| `loaders/loader_text.c`, `loader_image.c` (PNG), `loader_shader.c`, `loader_audio.c` (OGG), `loader_model.c`, `loader_texture.c`, `loader_sound.c` | one file per type |
| `resource_placeholders.c` | built-in placeholders (§7) |
| *(Phase 2 actual layout)* | subfolders `fs/ registry/ manager/ loader/ placeholder/`, see §13 |
| `png.{h,c}` | kept, header fixed, decode from memory |

## 3. Data structures

All types `abyssal_*`; sketches, final field names fixed in Phase 2.

```c
/* Opaque to consumers; generation detects stale handles. 0/0 = invalid. */
typedef struct abyssal_resource_handle { uint32_t index; uint32_t generation; } abyssal_resource_handle;

typedef uint32_t abyssal_asset_id;            /* stable id: 64->32 bit FNV-1a of the normalised logical path,
                                                 or the id written in the manifest; collisions rejected at declare */
typedef uint32_t abyssal_resource_type;       /* open set, see below */
enum { ABYSSAL_RES_NONE = 0, ABYSSAL_RES_DATA, ABYSSAL_RES_TEXT, ABYSSAL_RES_IMAGE /*CPU pixels*/,
       ABYSSAL_RES_TEXTURE /*GPU*/, ABYSSAL_RES_AUDIO /*AL buffer*/, ABYSSAL_RES_MODEL,
       ABYSSAL_RES_SHADER, ABYSSAL_RES_FONT /*TTF/OTF, = 8, added by the user*/, ABYSSAL_RES_USER_BASE = 0x100 };

typedef enum { ABYSSAL_RES_UNLOADED, ABYSSAL_RES_LOADING, ABYSSAL_RES_LOADED, ABYSSAL_RES_FAILED }
        abyssal_resource_state;               /* the 4 states of the spec; the only thing consumers see */
```

Internal registry entry (never exposed; slots live in chunks of 32 entries grown on demand (§15), so entry
addresses never move and no realloc happens under the lock):

```c
typedef struct rm_entry
{
	uint32_t generation;          /* bumped when the slot is freed; handle valid iff equal */
	uint8_t  in_use, permanent;   /* permanent = placeholder: never evicted */
	abyssal_resource_type type;
	abyssal_resource_state state; /* published state */
	uint8_t  stage;               /* READ, DECODE, WAIT_DEPS, WAIT_FINALIZE, FINALIZE (pipeline, internal) */
	uint32_t refcount;            /* external references (retain/request) */
	abyssal_asset_id id;          /* 0 = undeclared (loaded by path in dev mode) */
	char     path[ABYSSAL_RES_PATH_MAX];  /* logical path, fixed buffer: no per-entry malloc */
	void*    payload;             /* final object, set ONLY at LOADED (release-published under the lock) */
	void*    cpu_stage;           /* decode result waiting for finalize (owned by the manager) */
	size_t   cpu_bytes, gpu_bytes;/* memory estimate, filled by the loader */
	abyssal_resource_handle deps[ABYSSAL_RES_MAX_DEPS]; uint8_t dep_count;  /* references this entry holds */
	uint32_t deps_pending;        /* dependencies not yet LOADED */
	abyssal_resource_handle parents_waiting;  /* intrusive list of entries waiting on this one */
	uint64_t last_release_ns;     /* cache clock; valid while refcount == 0 */
	uint32_t lru_prev, lru_next;  /* intrusive LRU of unreferenced LOADED entries */
	uint32_t free_next;           /* free list when !in_use */
	AbyssalReturnInfo error;      /* first failure, kept for diagnosis */
	char     error_detail[128];   /* e.g. file path + reason */
	uint8_t  hot_reload_pending;
} rm_entry;
```

Hash index: open-addressing table (power of two, starts at 64 entries, rebuilt at double size before it is
half full) for path -> slot and id -> slot.
`asset_registry` owns the declared-asset table (`{id, type, path, deps[], flags}`) separate from the
runtime slots: an asset can be declared without being loaded (UNLOADED has no slot; the first request
creates a slot).

`abyssal_resource_manager_config`: `fs`, `loaders` registered after create, `gpu`/`audio` backends
(may be NULL: headless), `allocator` (NULL = malloc/free), `log` sink (reuses the engine log signature),
`max_resources` (maximum slot count, slots created on demand; 0 = hard maximum 2^20), `worker_count` (0 = synchronous, see §5), `cache_ttl_ns`,
`cache_max_cpu_bytes`/`cache_max_gpu_bytes` (0 = unlimited), `mode` (DEV|PROD), `allow_undeclared`
(default 1 in DEV, 0 in PROD), `manifest_path`, `root_dir`, `fallback_on_failure`.

## 4. Public interfaces (proposal)

Spec names (`resource_request`, ...) get the project prefix: `abyssal_resource_*`
(CONVENTIONS §4: symbols keep the `abyssal_` prefix). Decision D5.

### 4.1 Manager API (`resource_manager.h`)

```c
abyssal_engine_status abyssal_resource_manager_init(const abyssal_resource_manager_config*, abyssal_resource_manager** out);
void   abyssal_resource_manager_shutdown(abyssal_resource_manager*);   /* joins workers, destroys every payload, frees; logs leaks */

abyssal_engine_status abyssal_resource_manager_register_loader(abyssal_resource_manager*, const abyssal_resource_loader*);

/* Requests: return a handle at once (state may be LOADING); +1 reference. */
abyssal_resource_handle abyssal_resource_request     (rm, abyssal_resource_type, const char* logical_name_or_path, uint32_t flags);
abyssal_resource_handle abyssal_resource_request_path(rm, abyssal_resource_type, const char* path,  uint32_t flags);
abyssal_resource_handle abyssal_resource_request_id  (rm, abyssal_asset_id id, uint32_t flags);
/* flags: ABYSSAL_RES_SYNC (block the caller until LOADED/FAILED), ABYSSAL_RES_PERMANENT, ABYSSAL_RES_NO_FALLBACK */

abyssal_engine_status abyssal_resource_retain (rm, abyssal_resource_handle);   /* +1, INVALID_HANDLE on stale/invalid */
abyssal_engine_status abyssal_resource_release(rm, abyssal_resource_handle);   /* -1, underflow/double release = error, never UB */

abyssal_resource_state abyssal_resource_state_of(rm, abyssal_resource_handle);
int    abyssal_resource_is_ready(rm, abyssal_resource_handle);                 /* state == LOADED */
const void* abyssal_resource_get(rm, abyssal_resource_handle);                 /* payload, or the type placeholder when FAILED, else NULL */
abyssal_engine_status abyssal_resource_error(rm, abyssal_resource_handle, AbyssalReturnInfo* info, char* detail, size_t cap);

void   abyssal_resource_manager_update(rm, uint64_t now_ns);   /* main thread, once per frame: finalize, callbacks, cache expiry */
size_t abyssal_resource_unload_unused(rm, size_t target_bytes_or_0_for_all_expired);
void   abyssal_resource_manager_stats(rm, abyssal_resource_stats*);  /* loaded, loading, failed, unused, refs, cpu/gpu bytes */
abyssal_engine_status abyssal_resource_reload(rm, abyssal_resource_handle);   /* dev hot reload */
```

Lifetime of `get()`: the pointer is valid while the caller holds a reference. Callers must not
cache it across a `release`. A consumer that wants to be reorganisation-safe stores the handle.

### 4.2 File system (`file_system.h`, interface only)

```c
typedef struct abyssal_fs
{
	void* user;
	int   (*exists)  (void* user, const char* path);
	abyssal_engine_status (*read_all)(void* user, const char* path, void** data, size_t* size);  /* aligned malloc'd, like read_file */
	void  (*free_data)(void* user, void* data);
	abyssal_engine_status (*list)(void* user, const char* dir, abyssal_fs_visit_fn visit, void* visit_user);  /* dev scan; NULL = unsupported */
	/* later: open/read_range for streaming, mounted archives behind the same vtable */
} abyssal_fs;
```

`read_all` and `free_data` must be thread-safe (called from workers). Implementations: PC
(wrapper of `abyssal_platform_glfw_read_file`), Android (`android_assets_read`), in-memory (tests),
later a pack-file implementation. Path normalisation (`/`, no `..`, case policy) is done by the
manager before calling the fs, so a pack backend needs no knowledge of the host OS.

### 4.3 Asset registry (`asset_registry.h`)

```c
abyssal_engine_status abyssal_asset_registry_declare(reg, id, type, path, const abyssal_asset_id* deps, size_t dep_count);
const abyssal_asset_info* abyssal_asset_registry_find_path(reg, path);
const abyssal_asset_info* abyssal_asset_registry_find_id  (reg, id);
abyssal_engine_status abyssal_asset_registry_scan_dev(reg, fs, root);       /* DEV: walk fs->list, type from extension */
abyssal_engine_status abyssal_asset_registry_load_manifest(reg, fs, path);  /* PROD */
```

Manifest (D3): line-based UTF-8 text generated by a build tool, `id<TAB>type<TAB>path[<TAB>dep_id,...]`,
`#` comments, header line `abyssal-manifest 1`. Chosen over INI (inih is a config-file parser; one
section per asset is heavy) and over a binary format (not imposed prematurely, task §7). Parsed once at
init, no allocation per line.

In DEV, a request by path of an undeclared file is allowed when `allow_undeclared` is set: the
registry auto-declares it (type from the explicit request) and a WARNING is logged once. A missing
file reports `FILE_NOT_FOUND_EXCEPTION` with the path (never silent). In PROD with
`allow_undeclared == 0`, the request fails with `RESOURCE_UNDECLARED_EXCEPTION`.

### 4.4 Loader interface (`resource_loader.h`) — decode vs GPU/audio creation

```c
typedef struct abyssal_resource_loader
{
	abyssal_resource_type type;  const char* name;  void* user;
	/* WORKER or caller thread. Pure CPU: bytes -> cpu object. Must not touch Vulkan/OpenAL. Thread-safe. */
	abyssal_engine_status (*decode)(void* user, abyssal_loader_ctx* ctx, const void* bytes, size_t size, void** cpu_out);
	/* MAIN thread (inside update). Creates the GPU/AL object from the cpu object; NULL = cpu object IS the payload. */
	abyssal_engine_status (*finalize)(void* user, abyssal_loader_ctx* ctx, void* cpu, void** payload_out);
	void (*destroy_cpu)(void* user, void* cpu);      /* discarded decode result (failure, shutdown) */
	void (*destroy)(void* user, void* payload);      /* MAIN thread: unload; Vulkan/AL objects freed here */
	abyssal_engine_status (*make_placeholder)(void* user, void** payload_out, size_t* cpu_bytes, size_t* gpu_bytes);
} abyssal_resource_loader;
```

`abyssal_loader_ctx` lets `decode` declare dependencies (`abyssal_loader_add_dependency(ctx, type, path)`)
and report the memory estimate (`..._set_memory(ctx, cpu, gpu)`). Decoders never see the registry.

Backends (interfaces owned by `resources/`, implemented later by renderer/audio):

```c
typedef struct rm_gpu_backend   { void* user;
	abyssal_engine_status (*create_texture)(void*, const abyssal_image* cpu, void** gpu_tex, size_t* gpu_bytes);
	abyssal_engine_status (*create_mesh)(void*, const abyssal_mesh* cpu, void** gpu_mesh, size_t* gpu_bytes);
	abyssal_engine_status (*create_shader)(void*, const uint32_t* spirv, size_t bytes, void** gpu_shader);
	void (*destroy)(void*, abyssal_resource_type, void* gpu_obj);   /* must wait for in-flight GPU use */ } rm_gpu_backend;
typedef struct rm_audio_backend { void* user;
	abyssal_engine_status (*create_buffer)(void*, const abyssal_pcm*, void** al_buffer, size_t* bytes);
	void (*destroy_buffer)(void*, void* al_buffer); } rm_audio_backend;
```

### 4.5 Specialised loaders (spec §11 "fonctions spécialisées")

**Font (user request, 2026-11-26).** Phase 2: `RES_FONT` keeps the raw TTF/OTF bytes as the payload
(`resource_font`), because FreeType's `FT_New_Memory_Face` reads from the caller's buffer, which must
outlive the face. No FreeType call in Phase 2 (portable core, no new link dependency). The placeholder is a
zero-length blob flagged `is_placeholder` (no font file embedded). Phase 3: FreeType decode in the loader
(face from memory, size-specific glyph cache / atlas as a dependent or derived resource) and the atlas
texture created through the GPU backend (`finalize`).

`abyssal_resource_register_builtin_loaders(rm)` registers text, data, font, image (PNG), shader (SPIR-V
validated like `engine_shaders_valid`), audio (OGG -> PCM), and, when backends are given, texture,
sound/audio-buffer, model. Typed convenience getters: `abyssal_resource_get_text(rm,h)`,
`..._get_image`, `..._get_texture`, `..._get_audio`, `..._get_shader` (type-checked, NULL on mismatch).

## 5. Lifecycle, references, cache, async pipeline

### 5.1 State machine

```
            request (no entry / UNLOADED)
 UNLOADED ---------------------------------> LOADING (stage READ -> DECODE -> WAIT_DEPS -> FINALIZE)
     ^                                         |            \
     | unload (refcount 0 and expired/pressure)|ok           \ error at any stage
     |                                         v              v
     +---------------------------------------LOADED         FAILED
                          refcount 0 -> LRU cache (still LOADED, last_release_ns set)
                          request while cached -> refcount 1, leaves the LRU, no reload
```

`FAILED` keeps the error. A new request of a FAILED entry returns the same handle (+1 ref) and does
**not** retry automatically (no retry storm); `abyssal_resource_reload` retries explicitly.

### 5.2 request(type, path) — under the manager lock

1. normalise path; look up the path/id in the registry index (existing slot?).
2. slot LOADED -> `refcount++` (leave LRU if it was there), return handle. No IO.
3. slot LOADING -> `refcount++`, return the same handle (one job only: no duplicate load, also
   for simultaneous requests from several threads).
4. slot FAILED -> `refcount++`, return the handle.
5. no slot: declare check (§4.3), allocate a slot, `state = LOADING`, `refcount = 1`, push a read+decode
   job; return the handle. If the type is unknown or the table is full -> invalid handle + last-error
   (`RESOURCE_TABLE_FULL_EXCEPTION`, `RESOURCE_TYPE_EXCEPTION`).

### 5.3 release

Under the lock: validate handle (index range, `in_use`, generation) -> else
`RESOURCE_INVALID_HANDLE_EXCEPTION`; `refcount == 0` -> `RESOURCE_REFCOUNT_EXCEPTION` (logged, no
decrement: no underflow, double release detected); `refcount--`. At 0: permanent -> nothing; LOADED ->
push to the LRU with `last_release_ns = last now_ns seen by update`; LOADING/FAILED with 0 refs ->
cancelled/freed when the job completes. Memory is never freed inside `release` (so a release from any
thread is cheap and never calls Vulkan/OpenAL); freeing happens in `update`/`unload_unused`.

### 5.4 Cache and eviction (`update(now_ns)`, main thread)

- Expiry: LRU entries with `now_ns - last_release_ns >= cache_ttl_ns` are unloaded oldest-first.
- Pressure: if `cpu_bytes_total > cache_max_cpu_bytes` or `gpu_bytes_total > cache_max_gpu_bytes`, unload LRU entries
  (oldest first, ignoring TTL) until under budget or LRU empty.
- `abyssal_resource_unload_unused` forces the same pass on demand (level change).
- Per-call work bound (`max_unloads_per_update`, `max_finalize_per_update`) keeps the frame cost predictable.
- Unload = `loader.destroy(payload)`, release the entry's dependencies (§7), bump `generation`, return
  the slot to the free list. A stale handle then fails validation.
- Permanent entries (placeholders, `ABYSSAL_RES_PERMANENT`) are never in the LRU.

### 5.5 Handles

`{index, generation}` with generation starting at 1; `{0,0}` invalid. Generation is checked on every
API call, so a handle kept after the slot was recycled is rejected (the spec's "libérées" detection).
Slots live in chunks that never move (§15), so the registry can be reorganised (rehash, defrag) without invalidating
consumers; nothing outside the manager gets a pointer to an entry.

### 5.6 Asynchronous pipeline (spec §7 steps 1-7)

| Spec step | Where | Thread |
|---|---|---|
| 1 request | `abyssal_resource_request*` | any (locked) |
| 2 registry lookup | same call (§5.2) | any |
| 3 read from storage | job: `fs->read_all` | worker |
| 4 decode | job: `loader->decode` -> `cpu_stage` | worker |
| 5 prepare (dependencies declared during decode are requested) | back under the lock | worker |
| 6 finalize (GPU / AL object creation) | `update()` drains the finalize queue (bounded) | **main** thread |
| 7 make available | `payload` set, `state = LOADED`, parents' `deps_pending--` | main |

`state_of`/`is_ready` can be called at any time; `payload` is published only in step 7, so a partially
initialised resource is never reachable. Loaders with no `finalize` skip step 6 (the worker publishes
straight to LOADED... still under the lock; the payload pointer is written once).

Threads: `worker_count` workers created at init (pthread; D2), each pops jobs from a fixed ring
allocated at init. `worker_count == 0` = **synchronous mode**: jobs run inline inside `update()`
(deterministic; used by tests, headless, and a safe default until Phase 3). All Vulkan/OpenAL calls
(`finalize`, `destroy`, `make_placeholder`, backends) run only on the thread that calls `update()`,
which must be the engine thread: this respects Vulkan's external-synchronisation rules (single
graphics queue today) and OpenAL's context-current rule. `RM_SYNC` request from the main thread
blocks by running the pipeline stages itself (never waits for a job that needs the main thread).

Locking: one mutex for the slot table/hash/LRU/queues, one condition variable for workers. Decode and IO
run outside the lock. Lock order is fixed (manager lock only; loader callbacks are never called with
it held), so no deadlock between loaders and the manager.

### 5.7 Hot reload (DEV)

`abyssal_resource_reload` (or an mtime poll in `update` when the fs provides it): a new job decodes into
a second `cpu_stage`; at finalize the payload is swapped in place under the lock and the old one
destroyed after the swap; the handle and refcount are unchanged. Not in Phase 2.

## 6. Error handling

New codes appended to `ENGINE_EXCEPTIONS` via a new `core/resources_exceptions.h` (append-only, same
way as `GRAPHICS_SHADER_EXCEPTION`): `RESOURCE_INVALID_HANDLE_EXCEPTION`, `RESOURCE_REFCOUNT_EXCEPTION`,
`RESOURCE_UNDECLARED_EXCEPTION`, `RESOURCE_TYPE_EXCEPTION`, `RESOURCE_TABLE_FULL_EXCEPTION`,
`RESOURCE_DECODE_EXCEPTION`, `RESOURCE_DEPENDENCY_CYCLE_EXCEPTION`, `RESOURCE_NOT_READY_EXCEPTION`.
Existing `FILE_NOT_FOUND_EXCEPTION`, `EMPTY_DATAS_EXCEPTION`, `MEMORY_ALLOCATION_EXCEPTION`,
`NULL_POINTER_EXCEPTION` are reused.

- Every API function returns a status or an invalid handle; none asserts or crashes on bad input
  (NULL manager, stale handle, wrong type, double release).
- A failed load: `state = FAILED`, `error` + `error_detail` (path, reason) stored in the entry, one
  ERROR line through the log sink at the time of failure (never silent). `abyssal_resource_get` then
  returns the type placeholder unless `ABYSSAL_RES_NO_FALLBACK`. `is_ready` stays 0 so callers can tell.
- Shutdown with live resources: logs one WARNING per leaked reference (path + refcount) in DEV, then
  destroys everything (loader `destroy` for every payload and `destroy_cpu` for pending stages, jobs
  cancelled, workers joined) — counters at the end must be zero, verified by the test allocator.
- No `goto`, no global: cleanup helpers safe on partially initialised structs (project rule).

## 7. Dependencies and placeholders

### Dependencies
- Declared in the manifest (`dep_id,...`) or during `decode` via the loader context (e.g. a model
  lists its textures and shaders).
- When the parent's decode finishes, the manager calls `request` for each dependency (+1 ref each,
  recorded in `deps[]`, `deps_pending` = those not yet LOADED), parent stage = WAIT_DEPS. When the last
  one reaches LOADED the parent goes to FINALIZE. A dependency that FAILS does not fail the parent:
  the dependency resolves to its placeholder and the parent is marked with a "degraded" flag in stats
  (visible in the error log). Option: fail the parent (config `dependency_failure_fails_parent`).
- Shared dependencies are naturally protected: unload of a parent only does `release` on each
  dependency; the dependency leaves its own refcount to 0 only when the last holder is gone (§5.3).
- Cycles: before adding an edge parent -> dep, walk the `LOADING` parent chain (bounded by
  `ABYSSAL_RES_MAX_DEPTH`, default 8); closing a cycle -> `RESOURCE_DEPENDENCY_CYCLE_EXCEPTION`, edge
  rejected, parent FAILED with that error. Max fan-out `ABYSSAL_RES_MAX_DEPS` (16) per entry.
- Cascade release is iterative (explicit worklist, bounded) so a deep chain cannot overflow the stack.
- Timing of the parent's dependency release: **at actual unload, not when the parent's refcount hits 0**
  (D4): a parent sitting in the cache stays fully usable, and re-requesting it does not re-resolve
  dependencies. Consequence: dependencies stay alive as long as their cached parent does.

### Placeholders
Created at `init` (after backends are set), flagged `permanent`, refcount pinned, never in the LRU,
excluded from budget eviction. One per type, by the loader's `make_placeholder`:
text -> `"<missing text>"` (or empty), data -> zero-length blob, image -> 8x8 magenta/black checker (CPU),
texture -> same checker uploaded when a GPU backend exists, audio -> 1 frame of silence (PCM 16-bit mono 44.1 kHz),
model -> unit cube, shader -> minimal fallback SPIR-V (generated bytes embedded as `static const`
array; must pass `engine_shaders_valid`). Without a GPU/audio backend (headless) GPU/AL types have no
placeholder and report `NULL` + FAILED honestly rather than faking one.

## 8. Memory accounting

Per entry `cpu_bytes`, `gpu_bytes` (set by the loader/backend). Manager totals updated under the lock:
loaded count, loading count, failed count, unused (in LRU) count, total references, cpu/gpu bytes,
cpu/gpu bytes of the unused set, peak. Exposed by `abyssal_resource_manager_stats`. Payload allocations
go through the injectable `abyssal_allocator`; the test allocator counts allocs/frees per call site and
fails the test on leak or double free.

## 9. Decisions needed (alternatives and consequences)

| # | Question | Options | Recommendation |
|---|---|---|---|
| D1 | Where does the module live? | (a) `engine/src/resources/` inside `libabyssal_engine`, core portable, only PNG/OGG loaders desktop-gated. (b) separate `libabyssal_resources`. | (a): directory already exists, engine already links libpng/vorbis, one library to install; Android just adds the core files to its CMake list. (b) costs a second library + second install/pkg-config for no isolation gain, since the interfaces already keep it decoupled. |
| D2 | Thread primitive | (a) pthread (winpthreads on MSYS2 UCRT64, bionic on Android) behind `resource_queue.c` only. (b) host-provided executor callbacks. (c) C11 `<threads.h>` (absent on MinGW). | (a) now; `worker_count == 0` mode needs no thread at all. Availability of `-pthread` in the UCRT64 toolchain to be **verified at the start of Phase 2** (not yet tested). |
| D3 | Manifest format | line text (proposed) / INI via inih / binary | line text; binary and archives wait (task §7). |
| D4 | When a parent releases its dependencies | at unload (proposed) / when its refcount hits 0 | at unload (§7). |
| D5 | Public names | `abyssal_resource_*` (convention) / spec's bare `resource_*` | prefixed; bare names would pollute the C namespace of apps. |
| D6 | Wiring in `abyssal_engine_frame` | (a) standalone object owned by the host, `update()` next to `frame()`. (b) engine owns it, API v4. | (a): no `engine.h` change, no API bump, engine tests/gates untouched. (b) can follow once stable. |
| D7 | GPU/AL integration | RM defines backend interfaces; renderer/audio implement them in Phase 3. | Needed because the renderer has no image/buffer API today: Phase 3 requires a renderer extension (staging buffer, queue sync) that will be designed separately and reviewed. |
| D8 | Failed dependency | degrade parent (proposed) / fail parent | degrade, configurable. |
| D9 | Streaming audio | whole-file decode (matches the current `read_file`) / streamed | whole file in v1; `abyssal_fs` has room for `open/read_range` later. |

## 10. Test plan (plain C, `tst/017_..`, in-memory fs + counting allocator + fake loaders/backends)

`017_test_resource_registry.c` (handles, ids, paths, manifest, dev scan, undeclared policy),
`018_test_resource_manager.c` (rows below, synchronous mode), `019_test_resource_async.c` (workers,
concurrency). Both Makefile and CMake, plus `ctest` names.

| Required case (task §11) | Test |
|---|---|
| load one resource | request -> update -> LOADED, payload content, stats |
| load the same resource several times | N requests -> one `decode` call (counter), refcount N, same handle |
| ref inc/dec | retain/release sequence, refcount via stats |
| unload after cache expiry | release to 0, `update(t + ttl - 1)` still LOADED, `update(t + ttl)` unloaded, `destroy` count 1 |
| missing resource | fs reports not found -> FAILED, error code `FILE_NOT_FOUND_EXCEPTION`, message holds path |
| failed load | decoder returns error -> FAILED, `error` kept, log line emitted |
| placeholder | FAILED `get` returns placeholder, `is_ready == 0`, placeholder survives `unload_unused` and budget pressure |
| simultaneous requests | N threads request one path: one decode, refcount N (run repeatedly) |
| invalid handles | zeroed, out-of-range, stale after unload (generation), wrong manager, NULL |
| dependencies | model -> 2 textures + shader: parent LOADED after children; shared dep survives one parent unload; cycle rejected; failed dep -> degraded |
| shutdown with loaded resources | leak warnings, every payload destroyed once, allocator balance zero, workers joined |
| double release / underflow | second release returns `RESOURCE_REFCOUNT_EXCEPTION`, count unchanged |

Leaks/double free: counting allocator in the tests (portable on UCRT64). For races and memory errors,
ASan/TSan/valgrind are not available with MinGW GCC: run the same tests in WSL Debian
(`wsl.exe -d Debian ...`) if the toolchain is installed there — to be checked in Phase 2, not assumed.
Static gates added: no `goto`/globals (`grep` gate of the audit), `check_glfw_free.sh` still passes,
resource files contain no `vulkan.h` / `AL/` include outside `loaders/` backends implementations.

## 11. Implementation plan (Phase 2 / 3) and team split

Phase 2 — core, one simple type (TEXT/DATA, synchronous mode first):
1. (devL) `resource_manager` slots, handle, refcount, LRU/cache, stats, errors; `resources_exceptions.h`;
   Makefile + CMake + Android CMake file lists; remove the old stubs and `resources_loader.h`.
2. (devS, parallel on its own branch/worktree, file scope `file_system.h`, `asset_registry.*`,
   `tst/017`) registry: id/path index, dev scan, manifest parser.
3. (dev1) in-memory fs + counting allocator + fake loader test helpers (test-only, `tst/`).
4. (devL) `resource_queue` + worker mode + simultaneous-request tests.
5. reviewer: independent audit of locking, handle validation, shutdown path.

Phase 3 — extensions: dependencies + cycle check; placeholders for every type; image (PNG from memory),
shader, audio decode loaders; then the renderer upload API (design note first, D7) and `finalize`
implementations for texture/model, OpenAL buffer creation; hot reload; docs (`architecture.md` §2/§11,
README, Doxygen headers bilingual).

Each step: own branch `agent/<profile>/<topic>` from `agent/iago/resource-manager`; no push.

## 12. Risks

- Renderer has no upload path: Phase 3 GPU types depend on an engine-side change (D7).
- Threading is a first for this code base: the main risk is races at shutdown and on `release` during
  LOADING; hence the synchronous mode, the single lock, and the repeated concurrent tests.
- `pthread` availability on the MSYS2 UCRT64 build and in the Android NDK build must be verified (D2).
- OpenAL context ownership is undecided in the engine (today only `playSword`).
- 32-bit asset ids can collide in a large project; the registry rejects a collision at declare time
  (the manifest tool can assign explicit ids).

## 13. Phase 2 status (implemented, synchronous core)

Branch `agent/devl/resource-manager-core`. Synchronous mode only (D2): no thread, no mutex.
Tests: `tst/017_test_resource_registry.c`, `tst/018_test_resource_manager.c` (make `unit_tests`, ctest).

### Files (one subfolder per responsibility, includes rooted at `src/`)

| File | Content |
|---|---|
| `resources/resource_types.h` | `asset_id`, `resource_type` + `RES_*` types, `resource_state` (`RES_UNLOADED/LOADING/LOADED/FAILED`), flags `RES_SYNC/RES_PERMANENT/RES_NO_FALLBACK`, `resource_allocator`, `resource_log_fn`, limits (`RES_PATH_MAX` 256, `RES_MAX_DEPS` 16, `RES_MAX_DEPTH` 8, `RES_MAX_LOADERS` 16) |
| `resources/fs/file_system.h` | `file_system` vtable: `read_all`, `free_data`, `list` (opt). The proposed `exists` was dropped (never used: a missing file is reported by `read_all` as `FILE_NOT_FOUND_EXCEPTION`) |
| `resources/registry/asset_registry.{h,c}` | asset table + path/id indexes, DEV/PROD policy, manifest, DEV scan |
| `resources/manager/resource_manager.{h,c}` | lifetime, slots, path index, pipeline, requests, queries, stats |
| `resources/manager/resource_cache.c` | queue/LRU lists, reference drop, unload, ttl/budget eviction, `resource_unload_unused` |
| `resources/manager/resource_deps.c` | dependency edges, cycle/depth refusal, degraded parent, release at unload (D4), `resource_loader_add_dependency` |
| `resources/manager/resource_manager_internal.h` | entry/manager structs shared by the three manager files only |
| `resources/loader/resource_loader.h` | `resource_loader` vtable, `resource_loader_ctx` API, payloads `resource_text`, `resource_data`, `resource_font` |
| `resources/loader/loader_{text,data,font}.c` | built-in loaders |
| `resources/placeholder/resource_placeholders.{h,c}` | per-type placeholder table |
| `core/resources_exceptions.h` | the 8 `RESOURCE_*_EXCEPTION` codes, appended after `ENGINE_EXCEPTIONS` |

Removed: `resources/resources_manager.{h,c}`, `resources/resources_loader.h` (unreferenced stubs).
`png.{h,c}` untouched (still broken, still not built; PNG loader is Phase 3; removed in Phase 3, §14).

### Final function names

- Manager: `resource_manager_config_init`, `resource_manager_init`, `resource_manager_shutdown`,
  `resource_manager_register_loader`, `resource_manager_register_builtin_loaders` (text, data, font),
  `resource_manager_registry`, `resource_manager_update(rm, now_ns)`, `resource_manager_stats`,
  `resource_manager_last_error`.
- Requests/references: `resource_request(rm, type, path, flags)`, `resource_request_id`,
  `resource_retain`, `resource_release`, `resource_unload_unused`.
- Queries: `resource_state_of`, `resource_is_ready`, `resource_get`, `resource_get_text`,
  `resource_get_data`, `resource_get_font`, `resource_type_of`, `resource_refcount`,
  `resource_is_degraded`, `resource_error`.
- Handles: `resource_handle_invalid`, `resource_handle_equal`, `resource_handle_is_set`.
- Registry: `asset_path_normalize`, `asset_id_from_path`, `asset_type_from_name`,
  `asset_registry_config_init`, `asset_registry_create`, `asset_registry_destroy`,
  `asset_registry_declare`, `asset_registry_find_path`, `asset_registry_find_id`,
  `asset_registry_resolve`, `asset_registry_parse_manifest`, `asset_registry_load_manifest`,
  `asset_registry_scan_dev`, `asset_registry_count`, `asset_registry_get_mode`.
- Loader context: `resource_loader_add_dependency`, `resource_loader_set_memory`,
  `resource_loader_path`, `resource_loader_alloc`, `resource_loader_free`;
  built-ins `resource_loader_text`, `resource_loader_data`, `resource_loader_font`.
- Placeholders: `resource_placeholders_init/add/find/pop/totals`.

### Deviations from the proposal

1. Names without the `abyssal_` prefix (D5); one request function `resource_request(type, path)`
   (`type` = `RES_NONE` takes the declared type) + `resource_request_id`; no separate `request_path`.
2. `resource_types.h` added (shared vocabulary) instead of repeating typedefs in each header.
3. Placeholders are not slots: a per-type table (`placeholder/`) filled at loader registration.
   They are never in the LRU, so `unload_unused` and budget pressure cannot evict them.
4. Every loader callback (`destroy`, `destroy_cpu`, `make_placeholder` too) receives the
   `resource_loader_ctx`, which gives access to the manager allocator. Without `finalize`, the
   decode result is the payload and is discarded with `destroy`.
5. Dependencies are processed inline (RES_SYNC, depth + 1), right after the parent's decode,
   including the parent's whole tree inside one `update` budget unit (bounded by depth 8 x
   fan-out 16). A cycle is detected as an edge to an entry still on the processing stack. The
   entry that would close the cycle FAILS with `RESOURCE_DEPENDENCY_CYCLE_EXCEPTION` and its edge is
   not added. The cycle root is only *degraded*. Degradation does not propagate to grand-parents.
6. A FAILED entry is kept while referenced (no automatic retry) and freed when its last reference
   is released. A queued request released before processing is cancelled (slot freed, no read).
7. `resource_unload_unused(rm)` unloads the whole cache (TTL ignored, cascades included) and
   returns the count. It takes no byte target.
8. `max_loads_per_update` / `max_unloads_per_update` bound the work of `update`.
   `dependency_failure_fails_parent` is the D8 option.
9. Error detail per entry: `"path: reason"`, `RES_ERROR_DETAIL_MAX` = 386 bytes (reason
   truncated at 128).
10. FONT type added (user request): `RES_FONT` = 8 (appended), manifest name `font`, DEV scan
    `.ttf/.otf`, loader keeps the raw bytes (`resource_font{size, is_placeholder, bytes[]}`).
    Placeholder = zero-length blob with `is_placeholder = 1`: no font file is embedded in the
    engine, so a consumer must treat it as "no font".

### Documented behaviour (review fix round)

- Cache clock: a release is stamped with the `now_ns` of the last `resource_manager_update`
  (0 before the first update), not with the real release time. With one `update(now_ns)` per
  frame an entry leaves the cache at most one frame early. No API change (no clock in `release`).
- Loader error paths: an object left in `*cpu_out` by a failing decode, or returned as
  `*payload_out == cpu` by a failing finalize, is owned and discarded by the manager
  (`destroy_cpu` with finalize, `destroy` without).
- Shutdown logs one WARNING per leaked entry (with its external reference count), not per reference.
- `max_unloads_per_update` counts payload unloads; a FAILED / never processed dependency freed by
  a parent's unload (cascade, recursion depth <= `RES_MAX_DEPTH` + 1) is not counted.
- Handles do not record their manager: a handle given to another manager is rejected only when
  that slot is free there or has another generation.
- Registry: identical redeclare must repeat the same dependency list; manifest numeric types are
  built-in ids or `>= RES_USER_BASE`; manifest fields must not start/end with a space; NUL bytes
  and lines over `RES_PATH_MAX + 512` bytes are refused; DEV scan extensions are case-insensitive.

- Budget eviction (m7): eviction only runs while it can bring a dimension back under its budget
  (`total - unused <= budget`, unused = bytes of cached entries, kept incrementally by the LRU
  helpers). When in-use bytes alone exceed the budget the cache is kept: flushing cannot reach the
  budget and only converts future hits into reloads; the ttl and `resource_unload_unused` still
  empty it.
- Permanent entries (m8, behaviour kept): `RES_PERMANENT` is sticky; such an entry never enters the
  cache, so the ttl, budget eviction and `resource_unload_unused` never release it, even at 0
  references, and it keeps its slot until shutdown (not reported as a leak). A permanent FAILED
  entry keeps its error and is not retried. Not a bug: "permanent" is the caller's request to pin
  the slot; a host wanting a retry must not use the flag for optional assets.
- DEV scan (r6): `asset_registry_scan_dev(reg, fs, root, &skipped)` skips a file that cannot be
  declared on its own (invalid / too long path, id collision -> `INVALID_PARAMETER_EXCEPTION`) with
  one WARNING and continues; `skipped` (optional) gives the count and the call still returns
  `RETURN_SUCCESS`. A full registry (`RESOURCE_TABLE_FULL_EXCEPTION`) or an `fs->list` error stops
  the scan and is returned; files declared before stay declared.
- Stack use (m9): the dependency paths reported by decode (16 x 256 bytes) no longer live in the
  `resource_loader_ctx` on the stack but in `RES_MAX_DEPTH + 1` lists owned by the manager
  (allocated once in the init block, ~37 KB, one per processing depth; a decode at depth d fills
  list d, its children run at d + 1). `sizeof(resource_loader_ctx)` 4200 -> 40 bytes on 64-bit (lists: 37476 bytes),
  `_Static_assert` <= 64. Measured with `gcc -fstack-usage` (x86_64, -O0 / -O2): `manager_process`
  8816 / 8864 -> 512 / 560 bytes; one dependency level (`manager_process` + `resource_deps_resolve`
  + `deps_add_edge` + `resource_manager_request_entry`) ~9.3 KB -> ~1 KB, so the worst chain
  (depth 0..8, 9 levels, plus ~1 KB of logging leaf) went from ~85 KB to ~10 KB plus the loader's
  own frames. Cascaded destroys: `resource_cache_entry_destroy` 4272 -> 112/128 bytes per level.
  Callers on small stacks (Android / worker threads) should still keep >= 64 KB for the manager.

### Not done in Phase 2

- Worker threads, `resource_queue.c`, mutex, and the "simultaneous requests" test (deferred with D2).
- Hot reload (`resource_reload`), `rm_gpu_backend` / `rm_audio_backend`, the PNG/OGG/shader/model/texture
  loaders, the host `file_system` implementations (PC wrapper, Android assets).
- Android: `platform/android/CMakeLists.txt` (nested repo, not edited) must add the 8 portable
  `.c` files of `resources/` (registry, manager x3, placeholder, loader x3) to
  `ABYSSAL_ENGINE_ANDROID_SOURCES` when the module is used on Android. `return_codes.c` already
  compiles there and picks up `resources_exceptions.h` through the include root.
- Install: the Makefile installs `core/*_exceptions.h` by wildcard, so `resources_exceptions.h`
  is installed because the installed `return_codes.h` includes it. CMake install lists it
  explicitly. No `resources/` header is installed.

## 14. Phase 3 status (CPU-side loaders)

Branch `agent/devl/resource-manager-loaders` (from `agent/iago/resource-manager`). User decisions for
this round: still **no threads** (async loading deferred), **no GPU/OpenAL object creation** (no
`finalize` touching Vulkan or OpenAL), **no new dependency** (libpng, vorbisfile/vorbis/ogg and FreeType
were already linked by the engine: `PKGCLIBS` of `engine/Makefile`, CMake `ABYSSAL_AUDIO` /
`ABYSSAL_IMAGE`), **no model loader** (format undecided).

### Loaders and payloads

All payload structs live in `loader/resource_loader.h` (no library header needed to read them).
No loader has a `finalize`: the decode result is the payload.

| Type | File (library) | Payload | Decode | Placeholder (permanent) |
|---|---|---|---|---|
| `RES_TEXT` | `loader/loader_text.c` (none) | `resource_text` | copy + NUL | `"<missing text>"` |
| `RES_DATA` | `loader/loader_data.c` (none) | `resource_data` | raw copy | zero-length blob |
| `RES_SHADER` | `loader/shader/loader_shader.c`, `spirv_module.{h,c}` (none) | `resource_shader {size_bytes, word_count, is_placeholder, uint32_t words[]}` | `spirv_module_check`: size >= 20, multiple of 4, magic `0x07230203` in host order or byte-swapped (a swapped module is converted to host order); words copied into the aligned flexible array. The rule mirrors `engine_shaders_valid` without including `core/engine_core.h` (019 asserts the constants equal `ABYSSAL_SPIRV_MAGIC` / `ABYSSAL_SPIRV_MIN_SIZE`) | embedded 88-word fragment module (opaque magenta), generated with glslangValidator 16.6.0 (MSYS2 ucrt64) from the GLSL quoted in the file header, checked with `spirv-val`; passes the same check |
| `RES_FONT` | `loader/font/loader_font.c` (FreeType) | `resource_font {size, is_placeholder, is_scalable, num_faces, num_glyphs, units_per_em, family_name[64], style_name[64], bytes[]}` | `FT_Init_FreeType` per decode (no global, no loader state), `FT_New_Memory_Face` on face 0, metadata copied into fixed buffers, `FT_Done_Face` + `FT_Done_FreeType` at once; the file bytes are kept for the future glyph renderer. Garbage -> `RESOURCE_DECODE_EXCEPTION`, empty -> `EMPTY_DATAS_EXCEPTION` | zero-length blob, `is_placeholder = 1`: **consumers must check `is_placeholder`** (no font is embedded) |
| `RES_IMAGE` | `loader/png/loader_image.c` (libpng) | `resource_image {width, height, channels = 4, is_placeholder, size, pixels}` (one block, pixels after the header) | PNG from memory (`png_set_read_fn`), always RGBA8: strip 16, palette -> RGB, gray 1/2/4 -> 8, gray -> RGB, tRNS -> alpha, opaque alpha added; Adam7 handled. Dimensions 0 or above `image_max_dimension` (default 16384, also given to `png_set_user_limits`), a `w * h * 4` overflow or a size above `image_max_bytes` are refused before allocating | 8x8 magenta / black checkerboard, one pixel per cell, computed at runtime |
| `RES_AUDIO` | `loader/ogg/loader_audio.c` (vorbisfile) | `resource_audio_pcm {channels, sample_rate, frames, is_placeholder, size, samples}` (one block) | `ov_open_callbacks` over a memory cursor (read / seek / tell, no close, no `fopen`), whole stream to interleaved signed 16-bit host-order PCM (the `ov_read` loop of `audio_engine.c load_ogg`, which is **not** modified). 1 or 2 channels only (the engine's OpenAL mono16 / stereo16 formats); every chained link must keep channels and rate. Buffer sized from `ov_pcm_total` (capped, see Hardening), grown by doubling if needed (alloc + copy + free: the allocator has no realloc), bounded by `audio_max_bytes` (default 256 MiB) | one frame of silence, mono, 44100 Hz |

Memory estimate: each loader reports the size of its single allocation (header + data), e.g.
`sizeof(resource_image) + w*h*4` for an image, through `resource_loader_set_memory`.

Errors: every corrupt / truncated / unsupported input returns `RESOURCE_DECODE_EXCEPTION`, so the
entry is FAILED with that code and `resource_get` returns the type placeholder.
libpng `setjmp`: isolated in `png_decode_run`, whose state is a caller-owned struct reached by pointer
(nothing it needs after a `longjmp` is a modified local); the output is allocated only after the
header is validated and recorded in that struct, and the caller frees it on any error. No `goto`. The
test proves both paths (header errors allocate nothing; a cut IDAT allocates, then frees).
libpng, vorbisfile and FreeType allocate their own state with `malloc` (not through the manager
allocator) and free it before `decode` returns; only manager allocations are counted by the tests.

Limits: `resource_loader_limits` (0 = default, NULL = all defaults) is passed as the image / audio /
font loader `user` pointer. Since the hardening round (below) the manager **copies** it at
registration, so a short-lived struct is safe.

| Field | Default | Checked |
|---|---|---|
| `image_max_dimension` | 16384 | IHDR width / height (also `png_set_user_limits`), before allocating |
| `image_max_bytes` | 256 MiB (`RES_IMAGE_MAX_BYTES_DEFAULT`) | IHDR `w * h * 4`, before allocating |
| `audio_max_bytes` | 256 MiB (`RES_AUDIO_MAX_BYTES_DEFAULT`) | claimed length (fails before decoding) and every buffer growth |
| `audio_reserve_bytes` | 64 x compressed input size | size of the FIRST PCM reservation |
| `font_max_bytes` | 64 MiB (`RES_FONT_MAX_BYTES_DEFAULT`) | file size, before FreeType |

### Registration, getters, DEV scan

- `resource_register_builtin_loaders(manager, limits)` (`loader/builtin/`) registers text, data, font,
  image, audio, shader with their placeholders. It **replaces** the Phase 2
  `resource_manager_register_builtin_loaders(manager)`: the manager core no longer references any
  loader, so it stays free of libpng / vorbis / FreeType. A second call fails with
  `INVALID_PARAMETER_EXCEPTION` (duplicate types).
- Typed getters: `resource_get_text`, `resource_get_data`, `resource_get_font`, `resource_get_image`,
  `resource_get_audio`, `resource_get_shader`: type-checked (NULL on mismatch), return the FAILED
  placeholder of the same type, valid while the caller holds a reference.
- DEV scan extension map (ASCII case-insensitive): `.txt .json .ini` -> text, `.ttf .otf` -> font,
  `.png` -> image, `.ogg` -> audio, `.spv` -> shader, `.bin .dat` and **any other file** (no extension
  included) -> data. Phase 2 skipped unknown extensions; now every file under the root is declared.
  Manifest type names unchanged: `data text image texture audio model shader font`.

### File system choice (PC)

The `file_system` vtable (`fs/file_system.h`) is engine-internal and not installed, and the resource
manager itself is not app-visible yet. Implementing it in `platform/glfw` would make the platform
include engine-internal headers (or push the vtable into the public API before the module has a public
facade): a new coupling from the platform to engine internals. The least-coupled option is the
engine-side reference adapter `fs/posix_file_system.{h,c}`: plain stdio (`fopen` / `fseek` / `ftell` /
`fread`) plus `<dirent.h>` + `stat` for the recursive `list` (provided by the MSYS2 UCRT64 / MinGW-w64
runtime, glibc and bionic; no new library), state in a caller-owned `posix_file_system {root,
outstanding}` struct, no global. It is **not compiled into `libabyssal_engine`**, which keeps the
invariant "the engine library does no file IO": the tests build it, and a PC host or tool adds the file
to its own build (the platform can reuse it as is once the resource manager has a public facade;
`abyssal_platform_glfw_read_file` stays the app-visible reader). No platform file was changed.
Differences with the platform reader: an empty file is read as size 0 with a non-NULL buffer (the
loader decides), and nothing is printed on `stderr`.

### Android

The Android engine CMake (nested repo, not edited) needs, to use the module:
- portable core, no extra library: `registry/asset_registry.c`, `manager/resource_{manager,cache,deps}.c`,
  `placeholder/resource_placeholders.c`, `loader/loader_{text,data}.c`,
  `loader/shader/{loader_shader,spirv_module}.c`;
- optional, each with its library: `loader/png/loader_image.c` (libpng), `loader/ogg/loader_audio.c`
  (libvorbisfile + libvorbis + libogg), `loader/font/loader_font.c` (FreeType),
  `loader/builtin/resource_builtin_loaders.c` (needs all three; without them, register the wanted
  loaders one by one with `resource_manager_register_loader`);
- a `file_system` over `AAssetManager` (`android_assets_read`) instead of `posix_file_system.c`
  (APK assets are not files).

### Tests

- `tst/019_test_resource_loaders.c` (make `unit_tests`, ctest `abyssal_engine_resource_loaders_tests`,
  run from `engine/`): PNG fixtures written in memory with libpng's write API (RGBA, RGB, gray 8 / 1 bit,
  gray+alpha, palette + tRNS, 16 bit, Adam7 == non-interlaced); errors (half file, IDAT CRC + IEND cut,
  signature only, corrupt IDAT, not a PNG, width over the limit, IHDR patched to 100000 x 1 with a valid
  CRC) -> `RESOURCE_DECODE_EXCEPTION`, no manager allocation left; OGG from the tracked fixture
  `res/audio/sounds/WEAPSwrd_Epee (ID 0129)_LS.ogg` (1 ch, 44100 Hz, 47232 frames; skipped with a
  message if the file is missing), truncated / garbage streams and the byte limit fail; SPIR-V
  placeholder validity, byte-swapped module, bad magic, size 22, 16 bytes; font: garbage, empty, and a
  real TrueType file (`ABYSSAL_TEST_FONT`, then `../../libs/vulkan_utils/res/fonts/BD_Cartoon_Shout.ttf`,
  `C:/Windows/Fonts/arial.ttf`, DejaVu; skipped with a message if none); end to end through
  `resource_register_builtin_loaders` (6 placeholders, same handle / refcount, typed getter mismatch,
  FAILED -> placeholder of the right type, ttl expiry unloads every payload, allocator balance zero).
- `tst/020_test_posix_file_system.c` (`abyssal_engine_resource_posix_fs_tests`): init, read_all /
  free_data, missing file / directory, recursive list with `/` paths, visitor stop, DEV scan of `res/`
  (.ogg -> audio, .png -> image, unknown -> data), text loaded through a manager on this fs.
- 017 updated for the new extension map; 018 registers text + data itself and its raw-bytes font test
  moved to 019 (a fake TTF no longer passes FreeType validation). Engine ctest: 12 tests (10 before).

### Hardening (fix round 3, branch `agent/devl/resource-manager-hardening`)

1. **PNG byte budget**: `image_max_bytes` bounds `w * h * 4` read from the IHDR before the output is
   allocated: a 16384 x 16384 header (valid CRC, 1 GiB) fails with `RESOURCE_DECODE_EXCEPTION` and zero
   allocation of ours (019).
2. **OGG first reservation**: `ov_pcm_total` comes from the last page's granule, which a file can forge.
   A claimed PCM size above `audio_max_bytes` fails at once (the former `max_bytes + 1` sentinel, which
   wrapped to 0 with `SIZE_MAX`, is gone); otherwise the first reservation is
   `min(claim, audio_reserve_bytes or 64 x input size)`, at least one frame; longer real streams grow by
   doubling up to `audio_max_bytes`. Inputs above `LONG_MAX` bytes are refused (vorbisfile tell/seek use
   `long`, 32-bit on Windows). Tests (019, forged pages built from the real fixture with recomputed Ogg
   CRCs): a 33 KB file claiming 50 000 000 frames reserves exactly the cap (2 140 904 bytes) and decodes
   the real samples (vorbisfile then skips its end trim: 47552 frames instead of 47232); a 2^40-frame
   claim fails without reservation with the default limit and stays capped with
   `audio_max_bytes = SIZE_MAX`; `audio_reserve_bytes = 2` exercises the growth path (same samples);
   `audio_max_bytes` = PCM size loads, one frame less fails; a header patched to 3 channels (vorbisfile
   opens it, checked directly) is refused; a two-link chain (second link with another serial) decodes
   both links, and links with different rates fail.
   Not testable: the growth path reaching `audio_max_bytes` (vorbisfile trims a stream at its claimed end,
   so the output never exceeds a claim that passed the limit; the check stays as defence in depth), and
   the `LONG_MAX` guard (needs a > 2 GiB buffer).
3. **Font**: `font_max_bytes` checked before FreeType. FreeType loads tables lazily and opened arial.ttf
   cut in half: TTF / OTF / TTC files are now also checked structurally (every table directory entry
   inside the file). Tested: 1 KB and half of a real TTF fail; arial.ttf, segoeui.ttf, cambria.ttc and
   an .otf load (the last three run manually with `ABYSSAL_TEST_FONT`).
4. **Limits lifetime**: chosen fix = copy. `resource_loader.user_size` (0 = previous behaviour): when
   set, `resource_manager_register_loader` copies `user_size` bytes (max `RES_LOADER_USER_COPY_MAX` = 64)
   into storage inside the manager's loader slot (slots never move, no allocation, no global) and passes
   the copy to every callback. The image / audio / font constructors set it. Tested by registering with
   a stack struct overwritten with 0xFF before the call returns.
5. **posix file system**: logical paths with a leading `/`, a `..` segment, `\` or `:` (drive letter,
   Windows stream) give `INVALID_PARAMETER_EXCEPTION` in `read_all` and `list`; the root may be any
   directory. I/O errors (seek, tell, short read) are still reported as `FILE_NOT_FOUND_EXCEPTION`:
   `return_codes` has no I/O code and none was appended this round. Tests (020): unsafe paths, and a
   19-level tree under `tst/out/` listed down to `POSIX_FS_MAX_DEPTH` = 16 levels. Not tested: the scan
   skip of a logical path >= `RES_PATH_MAX` (needs a > 260-character Windows path).
6. **Test hygiene (019)**: FAILED font entries are released before the skip path; each missing-fixture
   group is counted and summarised (`SKIPPED n check group(s)`); with `ABYSSAL_REQUIRE_FIXTURES` set
   (non-empty, not `0`) a skip is a failure (checked: root `nowhere` -> 3 groups skipped, exit 0 without
   the variable, exit 1 with it). Extra cases: PNG with IHDR + IEND and no IDAT.

### Deviations from the brief / earlier sections

1. `resources/png.{h,c}` deleted (`git rm`), superseded by `loader/png/loader_image.c` (§2 said "kept,
   header fixed").
2. `resource_manager_register_builtin_loaders` removed (replaced, see above); the font loader moved to
   `loader/font/` and now needs FreeType.
3. Audio accepts 1 or 2 channels only; images are always converted to RGBA8 (no 1/2/3-channel
   payloads).
4. The posix file system lives in `engine/src/resources/fs/` but outside the library (tests / hosts
   compile it); no platform/glfw file system and no platform test were added.

### Still deferred

Worker threads / async loading and the simultaneous-request tests (D2); GPU texture / shader module
creation and the OpenAL buffer (`finalize`, renderer upload API, D7); model loader (format to be chosen
by the user); font glyph cache / atlas (GPU phase); hot reload (`resource_reload`); Android
`file_system` over AAssetManager and the Android CMake file list; a public (prefixed) facade if the
module becomes app-visible.

## 15. S8 changes (asset layer, API v15)

S8 makes the asset layer the first client of this manager inside the engine. Facts of record:
`engine/src/core/engine_assets.{h,c}`, `engine/src/resources/assets/` (`asset_formats`, `asset_codecs`,
`asset_codecs_none`), API v15 in `engine/src/api/engine.h` (section "Assets (API v15)").

### 15.1 Architecture

- One `resource_manager` per engine instance, created at `abyssal_engine_create` only when
  `config.assets.source.read` is set (`read` and `release` go together, else INVALID_PARAMETER_EXCEPTION).
  Without a source, `load_asset` returns ENGINE_STATE_EXCEPTION and the asset stats are all zero.
- Loads are **synchronous** (RES_SYNC). No async loader thread in S8 (decision Q10).
- The path is the key (dedup); the asset is declared in the registry on first use. Path rules: non
  empty, at most 255 bytes, no `..`, relative to the source root.
- Resources are created through the same internal calls as the public API (SAMPLED texture with its
  initial data, STATIC vertex/index buffer), so validation, budgets, refusal sequence, deferred
  destruction and statistics are unchanged. Asset-owned textures and buffers refuse the public destroy
  (ENGINE_STATE_EXCEPTION).
- Host allocator bridge: all bookkeeping and CPU payloads go through the engine host allocator, with a
  16-byte header (size, category, magic `ABLK`); categories HOST and AUDIO (PCM).
- Thread contract: the engine thread only, like every `abyssal_engine_*` call. The file source
  callbacks run on that thread, synchronously, inside `load_asset`.
- Platforms: the GLFW platform gives `abyssal_platform_glfw_file_source` (paths relative to the
  current directory, or the game directory under `run_app`, which installs it). Android gives
  `android_assets_file_source` (APK assets, installed by the bridge).

### 15.2 Growth and maximums (replaces the fixed sizes of §3 and §5.5)

- The slot table grows on demand by chunks of 32 slots (`RES_CHUNK_SLOTS`). Slots never move, so
  entry pointers and handles stay valid. Nothing is allocated at create for a capacity.
- The path index starts at 64 entries (`RES_INDEX_INITIAL`) and is rebuilt at double size before it is
  half full.
- `max_resources` (resource manager config) and `max_assets` (the registry entries) are **maximums**,
  not sizes: 0 means the hard maximum (`RES_MAX_CAPACITY` 2^20 for the slots, the registry maximum for
  the entries). The asset registry grows on demand the same way (chunks, indexes rebuilt at double size).
- The default of `max_resources` (1024 in the earlier sketch of §3) no longer exists.

### 15.3 Configuration fields

- `resource_manager_config` fields are `cache_max_cpu_bytes` and `cache_max_gpu_bytes`
  (0 = unlimited). The earlier names `cpu_budget_bytes` / `gpu_budget_bytes` are gone.
- The cache limit of the asset layer (`config.assets.cache_max_bytes`, 0 = the engine default
  `asset_cache_max_bytes` from `engine_tuning`, 64 MiB; `ABYSSAL_MEMORY_UNLIMITED` = no limit) is
  counted in CPU + GPU bytes together. It is changed at run time with `abyssal_engine_set_asset_cache_limit`.

### 15.4 Cache functions added for the asset layer

Declared in `resources/manager/resource_manager.h` (comments there are the contract):

- `resource_cache_oldest(manager)`: the oldest cached entry (unreferenced, LOADED, non-permanent: the
  next one the cache evicts), or the invalid handle. No allocation.
- `resource_unload(manager, handle)`: unloads one cached entry now, as the cache eviction does
  (payload destroyed, dependency references dropped, slot freed, handle stale). Refused with
  INVALID_PARAMETER_EXCEPTION when the entry is not in the cache (referenced, permanent, loading, failed).
- `resource_cache_bytes(manager, &cpu, &gpu)`: bytes of the cached entries, read from the running totals.
- `resource_memory_of(manager, handle, &cpu, &gpu)`: bytes the loader reported for a LOADED entry
  (0 / 0 otherwise or for an invalid handle).

The asset layer uses `resource_cache_oldest` and `resource_unload` for the budget-aware eviction:
in the CONTROLLED policy, the refusal sequence evicts cached assets oldest first before it calls the
application reclaimers (`engine_memory_control`). Referenced assets and application resources
(render targets included) are never evicted. The FREE policy never evicts for budgets.

