/* Standalone Steam Audio 4.8.1 diagnostic; never linked into the engine.
 * Locks and printf here are measurement tools, not a real-time allocator. */
#include <assert.h>
#include <math.h>
#include <stdalign.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <malloc.h>
#include <windows.h>
static SRWLOCK lock = SRWLOCK_INIT;
static void enter(void) { AcquireSRWLockExclusive(&lock); }
static void leave(void) { ReleaseSRWLockExclusive(&lock); }
static unsigned tid(void) { return GetCurrentThreadId(); }
static void *heap_alloc(size_t n, size_t a) { return _aligned_malloc(n, a); }
static void heap_free(void *p) { _aligned_free(p); }
#define SIMD_LEVEL IPL_SIMDLEVEL_AVX2
#else
#include <pthread.h>
#include <unistd.h>
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void enter(void) { pthread_mutex_lock(&lock); }
static void leave(void) { pthread_mutex_unlock(&lock); }
static unsigned tid(void) { return (unsigned)gettid(); }
static void *heap_alloc(size_t n, size_t a)
{
    void *p;
    return posix_memalign(&p, a, n) == 0 ? p : NULL;
}
static void heap_free(void *p) { free(p); }
#define SIMD_LEVEL IPL_SIMDLEVEL_NEON
#endif
#include "phonon.h"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "check failed: %s (%d)\n", #expr, __LINE__); exit(1); } } while (0)
#define CREATE(expr, handle) do { \
    const IPLerror status = (expr); \
    printf("create %s status=%d handle=%d\n", #handle, (int)status, !!(handle)); \
    CHECK(status == IPL_STATUS_SUCCESS && (handle)); \
} while (0)

static alignas(4096) unsigned char storage[64 * 1024 * 1024];
static unsigned char *base = storage;
static size_t capacity = sizeof(storage), cursor, min_alignment = 1;
static int deny_on_miss, fail_spill;
static const char *phase;
static size_t calls, allocations, frees, misses, spills, spill_frees, null_frees;
static size_t zero_requests, live, peak;
static struct record { void *p; size_t bytes; int spill; } records[8192];

/* Phase labels change between calls; synchronize them with diagnostic callbacks. */
static void step(const char *name)
{
    enter();
    phase = name;
    printf("phase %s used=%zu\n", phase, cursor);
    leave();
}

static void *IPLCALL probe_alloc(IPLsize bytes, IPLsize requested)
{
    enter();
    CHECK(allocations < sizeof(records) / sizeof(*records));
    CHECK(requested && requested <= 4096 && !(requested & (requested - 1)));
    const size_t a = requested < min_alignment ? min_alignment : requested;
    const size_t n = bytes ? bytes : 1;
    const size_t pad = (a - (uintptr_t)(base + cursor) % a) % a;
    const size_t offset = cursor + pad;
    const int spill = offset > capacity || n > capacity - offset;
    void *p = NULL;
    ++calls;
    zero_requests += bytes == 0;
    if (!spill) {
        p = base + offset;
        cursor = offset + n;
    } else {
        ++misses;
        if (!deny_on_miss) {
            p = fail_spill ? NULL : heap_alloc(n, a < sizeof(void *) ? sizeof(void *) : a);
            if (!p) {
                fputs("Steam Audio spill allocation failed.\n", stderr);
                abort();
            }
            ++spills;
        }
    }
    if (p) {
        CHECK((uintptr_t)p % a == 0);
        for (size_t i = 0; i < allocations; ++i)
            CHECK(records[i].p != p);
        records[allocations++] = (struct record){p, bytes, spill};
        live += bytes;
        if (live > peak) peak = live;
    }
    printf("alloc seq=%zu tid=%u phase=%s bytes=%zu req=%zu align=%zu ptr=%p offset=%zu used=%zu origin=%s\n",
           calls, tid(), phase, bytes, (size_t)requested, a, p, offset, cursor,
           !p ? "null" : spill ? "spill" : "arena");
    leave();
    return p;
}

static void IPLCALL probe_free(void *p)
{
    enter();
    printf("free tid=%u phase=%s ptr=%p\n", tid(), phase, p);
    if (!p) {
        ++null_frees;
    } else {
        size_t i = 0;
        while (i < allocations && records[i].p != p) ++i;
        CHECK(i < allocations);
        live -= records[i].bytes;
        if (records[i].spill) {
            ++spill_frees;
            heap_free(p);
        }
        records[i].p = NULL;
        ++frees;
    }
    leave();
}

static void summary(int cleared)
{
    enter();
    printf("teardown cleared=%d calls=%zu alloc=%zu free=%zu null_frees=%zu live=%zu "
           "peak_payload=%zu used=%zu misses=%zu spills=%zu spill_frees=%zu zeros=%zu\n",
           cleared, calls, allocations, frees, null_frees, live, peak, cursor, misses, spills,
           spill_frees, zero_requests);
    CHECK(cleared && allocations == frees && live == 0 && spills == spill_frees);
    for (size_t i = 0; i < allocations; ++i) CHECK(records[i].p == NULL);
    leave();
}

static IPLContextSettings context_settings(void)
{
    return (IPLContextSettings){.version = STEAMAUDIO_VERSION, .allocateCallback = probe_alloc,
                                .freeCallback = probe_free, .simdLevel = SIMD_LEVEL};
}

static void check_alignment(void)
{
    /* The SDK chooses the callback argument; exercise smaller arguments directly as well. */
    step("synthetic_alignment");
    unsigned char *blocks[9][3];
    for (size_t i = 0, a = 16; i < 9; ++i, a *= 2) {
        blocks[i][0] = probe_alloc(0, a);
        blocks[i][1] = probe_alloc(0, a);
        blocks[i][2] = probe_alloc(33, a);
        for (size_t j = 0; j < 3; ++j) {
            CHECK(blocks[i][j] && (uintptr_t)blocks[i][j] % a == 0);
            memset(blocks[i][j], (int)(3 * i + j + 1), j == 2 ? 33 : 1);
        }
    }
    for (size_t i = 0; i < 9; ++i) {
        for (size_t j = 0; j < 3; ++j) {
            for (size_t k = 0; k < (j == 2 ? 33u : 1u); ++k)
                CHECK(blocks[i][j][k] == 3 * i + j + 1);
            probe_free(blocks[i][j]);
        }
    }
    probe_free(NULL);
    summary(1);
}

#define MAX_FRAMES 1024
#define MAX_EFFECTS 64
#define BLOCKS 400

static uint64_t hash_sample(uint64_t hash, float sample)
{
    uint32_t bits;
    memcpy(&bits, &sample, sizeof(bits));
    return (hash ^ bits) * UINT64_C(1099511628211);
}

static void effects(int rate, int frames, int count, int use_direct)
{
    IPLContextSettings cs = context_settings();
    IPLContext context = NULL;
    IPLHRTF hrtf = NULL;
    IPLBinauralEffect effects[MAX_EFFECTS] = {0};
    IPLDirectEffect direct = NULL;
    IPLAudioSettings as = {.samplingRate = rate, .frameSize = frames};
    IPLHRTFSettings hs = {.type = IPL_HRTFTYPE_DEFAULT, .volume = 1};
    IPLDirectEffectSettings ds = {.numChannels = 1};
    step("context_create");
    CREATE(iplContextCreate(&cs, &context), context);
    step("hrtf_create");
    CREATE(iplHRTFCreate(context, &as, &hs, &hrtf), hrtf);
    IPLBinauralEffectSettings bs = {.hrtf = hrtf};
    step("binaural_create");
    for (int i = 0; i < count; ++i)
        CREATE(iplBinauralEffectCreate(context, &as, &bs, &effects[i]), effects[i]);
    if (use_direct) {
        step("direct_create");
        CREATE(iplDirectEffectCreate(context, &as, &ds, &direct), direct);
    }

    float in[MAX_FRAMES], d[MAX_FRAMES], l[MAX_FRAMES], r[MAX_FRAMES];
    float *ich[] = {in}, *dch[] = {d}, *bch[] = {l, r};
    IPLAudioBuffer ib = {.numChannels = 1, .numSamples = frames, .data = ich};
    IPLAudioBuffer db = {.numChannels = 1, .numSamples = frames, .data = dch};
    IPLAudioBuffer bb = {.numChannels = 2, .numSamples = frames, .data = bch};
    IPLDirectEffectParams dp = {.flags = IPL_DIRECTEFFECTFLAGS_APPLYDISTANCEATTENUATION,
                                .distanceAttenuation = 0.5f};
    IPLBinauralEffectParams bp = {.direction = {1, 0, 0}, .interpolation = IPL_HRTFINTERPOLATION_BILINEAR,
                                  .spatialBlend = 1, .hrtf = hrtf};
    uint64_t binaural_hash = UINT64_C(14695981039346656037), direct_hash = binaural_hash;
    double left_energy = 0, right_energy = 0, difference = 0;
    enter();
    const size_t before_calls = calls, before_frees = frees, before_null_frees = null_frees;
    leave();
    if (direct) {
        step("direct_apply");
        for (int block = 0; block < BLOCKS; ++block) {
            for (int i = 0; i < frames; ++i) {
                in[i] = ((block * frames + i) % 109 - 54) * (1.0f / 128);
                d[i] = NAN;
            }
            CHECK(iplDirectEffectApply(direct, &dp, &ib, &db) == IPL_AUDIOEFFECTSTATE_TAILCOMPLETE);
            for (int i = 0; i < frames; ++i) {
                CHECK(isfinite(d[i]) && (!block || fabsf(d[i] - 0.5f * in[i]) <= 1e-6f));
                direct_hash = hash_sample(direct_hash, d[i]);
            }
        }
    }
    step("binaural_apply");
    for (int block = 0; block < BLOCKS; ++block) {
        for (int i = 0; i < frames; ++i)
            in[i] = ((block * frames + i) % 109 - 54) * (1.0f / 128);
        for (int v = 0; v < count; ++v) {
            for (int i = 0; i < frames; ++i) l[i] = r[i] = NAN;
            const IPLAudioEffectState state = iplBinauralEffectApply(effects[v], &bp, &ib, &bb);
            CHECK(state == IPL_AUDIOEFFECTSTATE_TAILCOMPLETE || state == IPL_AUDIOEFFECTSTATE_TAILREMAINING);
            for (int i = 0; i < frames; ++i) {
                CHECK(isfinite(l[i]) && isfinite(r[i]));
                left_energy += (double)l[i] * l[i];
                right_energy += (double)r[i] * r[i];
                difference += fabs((double)l[i] - r[i]);
                binaural_hash = hash_sample(hash_sample(binaural_hash, l[i]), r[i]);
            }
        }
    }
    CHECK(left_energy > 0 && right_energy > 0 && difference > 0);
    enter();
    CHECK(calls == before_calls && frees == before_frees && null_frees == before_null_frees);
    leave();
    printf("pcm rate=%d frames=%d voices=%d blocks=%d binaural=%016llx direct=%016llx\n",
           rate, frames, count, BLOCKS, (unsigned long long)binaural_hash, (unsigned long long)direct_hash);
    step("effect_release");
    if (direct) iplDirectEffectRelease(&direct);
    for (int i = count - 1; i >= 0; --i) {
        iplBinauralEffectRelease(&effects[i]);
        CHECK(!effects[i]);
    }
    iplHRTFRelease(&hrtf);
    iplContextRelease(&context);
    summary(!direct && !hrtf && !context);
}

static IPLCoordinateSpace3 pose(float x, float z)
{
    return (IPLCoordinateSpace3){.right = {1, 0, 0}, .up = {0, 1, 0},
                                 .ahead = {0, 0, -1}, .origin = {x, 0, z}};
}

static void simulator(void)
{
    IPLContextSettings cs = context_settings();
    const IPLSimulationFlags flags = IPL_SIMULATIONFLAGS_DIRECT | IPL_SIMULATIONFLAGS_REFLECTIONS;
    IPLSimulationSettings ss = {
        .flags = flags, .sceneType = IPL_SCENETYPE_DEFAULT,
        .reflectionType = IPL_REFLECTIONEFFECTTYPE_CONVOLUTION,
        .maxNumOcclusionSamples = 8, .maxNumRays = 128, .numDiffuseSamples = 32,
        .maxDuration = 0.25f, .maxOrder = 1, .maxNumSources = 1,
        .numThreads = 4, .rayBatchSize = 1, .samplingRate = 48000, .frameSize = 512,
    };
    IPLSceneSettings scs = {.type = IPL_SCENETYPE_DEFAULT};
    IPLVector3 vertices[] = {{-10, -10, 0}, {10, -10, 0}, {10, 10, 0}, {-10, 10, 0}};
    IPLTriangle triangles[] = {{{0, 1, 2}}, {{0, 2, 3}}};
    IPLint32 indices[] = {0, 0};
    IPLMaterial material = {.absorption = {0.1f, 0.2f, 0.3f}, .scattering = 0.5f,
                            .transmission = {0.1f, 0.1f, 0.1f}};
    IPLStaticMeshSettings ms = {
        .numVertices = 4, .numTriangles = 2, .numMaterials = 1, .vertices = vertices,
        .triangles = triangles, .materialIndices = indices, .materials = &material,
    };
    IPLSourceSettings sources = {.flags = flags};
    IPLSimulationSharedInputs shared = {
        .listener = pose(0, 1), .numRays = 128, .numBounces = 4, .duration = 0.25f,
        .order = 1, .irradianceMinDistance = 1,
    };
    IPLSimulationInputs inputs = {
        .flags = flags, .directFlags = IPL_DIRECTSIMULATIONFLAGS_OCCLUSION |
                                      IPL_DIRECTSIMULATIONFLAGS_TRANSMISSION,
        .source = pose(1, -1), .occlusionType = IPL_OCCLUSIONTYPE_VOLUMETRIC,
        .occlusionRadius = 0.1f, .numOcclusionSamples = 8, .numTransmissionRays = 2,
        .reverbScale = {1, 1, 1},
    };
    IPLContext context = NULL;
    IPLSimulator sim = NULL;
    IPLScene scene = NULL;
    IPLStaticMesh mesh = NULL;
    IPLSource source = NULL;
    step("context_create");
    CREATE(iplContextCreate(&cs, &context), context);
    step("simulator_create");
    CREATE(iplSimulatorCreate(context, &ss, &sim), sim);
    step("scene_create");
    CREATE(iplSceneCreate(context, &scs, &scene), scene);
    step("static_mesh_create");
    CREATE(iplStaticMeshCreate(scene, &ms, &mesh), mesh);
    step("static_mesh_add");
    iplStaticMeshAdd(mesh, scene);
    step("scene_commit");
    iplSceneCommit(scene);
    step("set_scene");
    iplSimulatorSetScene(sim, scene);
    step("source_create");
    CREATE(iplSourceCreate(sim, &sources, &source), source);
    step("source_add");
    iplSourceAdd(source, sim);
    step("simulator_commit");
    iplSimulatorCommit(sim);
    step("set_inputs");
    iplSimulatorSetSharedInputs(sim, flags, &shared);
    iplSourceSetInputs(source, flags, &inputs);
    for (int tick = 0; tick < 5; ++tick) {
        step(tick ? "direct_repeat" : "direct_first");
        iplSimulatorRunDirect(sim);
        step(tick ? "reflections_repeat" : "reflections_first");
        iplSimulatorRunReflections(sim);
        step("get_outputs");
        IPLSimulationOutputs out = {0};
        iplSourceGetOutputs(source, flags, &out);
        CHECK(out.direct.occlusion == 0 && fabsf(out.direct.transmission[0] - 0.1f) < 1e-6f);
        CHECK(out.reflections.ir && out.reflections.numChannels == 4 && out.reflections.irSize == 12000);
        printf("output tick=%d occlusion=%a transmission=%a channels=%d ir_samples=%d\n",
               tick, (double)out.direct.occlusion, (double)out.direct.transmission[0],
               out.reflections.numChannels, out.reflections.irSize);
    }
    step("source_remove");
    iplSourceRemove(source, sim);
    step("simulator_commit_detach");
    iplSimulatorCommit(sim);
    step("static_mesh_remove");
    iplStaticMeshRemove(mesh, scene);
    step("scene_commit_detach");
    iplSceneCommit(scene);
    step("source_release");
    iplSourceRelease(&source);
    step("simulator_release");
    iplSimulatorRelease(&sim);
    step("mesh_release");
    iplStaticMeshRelease(&mesh);
    step("scene_release");
    iplSceneRelease(&scene);
    step("context_release");
    iplContextRelease(&context);
    summary(!source && !sim && !mesh && !scene && !context);
}

static size_t number(const char *arg, size_t max)
{
    char *end;
    const unsigned long long value = strtoull(arg, &end, 10);
    CHECK(arg[0] >= '0' && arg[0] <= '9' && *end == '\0' && value <= max);
    return (size_t)value;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(argc >= 2);
    printf("owner=%u sdk=%x\n", tid(), STEAMAUDIO_VERSION);
    if (!strcmp(argv[1], "alignment")) {
        CHECK(argc == 3);
        base = storage + 1;
        capacity = number(argv[2], sizeof(storage) - 1);
        check_alignment();
    } else if (!strcmp(argv[1], "effects")) {
        CHECK(argc == 8);
        const int rate = (int)number(argv[2], 48000);
        const int frames = (int)number(argv[3], MAX_FRAMES);
        const int count = (int)number(argv[4], MAX_EFFECTS);
        const int direct = (int)number(argv[5], 1);
        min_alignment = number(argv[6], 4096);
        capacity = number(argv[7], sizeof(storage));
        CHECK(rate > 0 && frames > 0 && count > 0 && min_alignment && !(min_alignment & (min_alignment - 1)));
        if (min_alignment > 1) {
            base = storage + 1;
            if (capacity == sizeof(storage)) --capacity;
        }
        effects(rate, frames, count, direct);
    } else if (!strcmp(argv[1], "simulator")) {
        CHECK(argc == 4);
        capacity = number(argv[2], sizeof(storage));
        deny_on_miss = !strcmp(argv[3], "null");
        fail_spill = !strcmp(argv[3], "malloc-fail");
        CHECK(deny_on_miss || fail_spill || !strcmp(argv[3], "spill"));
        simulator();
    } else if (!strcmp(argv[1], "init-null")) {
        CHECK(argc == 3);
        capacity = number(argv[2], sizeof(storage));
        deny_on_miss = 1;
        IPLContextSettings cs = context_settings();
        IPLContext context = NULL;
        step("context_create");
        const IPLerror result = iplContextCreate(&cs, &context);
        printf("init status=%d handle=%d pending=%zu\n", (int)result, !!context, allocations - frees);
        CHECK(result == IPL_STATUS_OUTOFMEMORY && !context && misses > 0);
    } else {
        CHECK(0 && "unknown probe mode");
    }
    return 0;
}
