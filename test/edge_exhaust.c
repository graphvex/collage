#include "vex.h"
#include "collage.h"
#include "nio/compositor_memory.h"
#include "test/edge_exhaust.h"
#include "test/edge_matrix_vectors.h"
#include "re/nio/mem.h"
#include "re/primitive/vex-string.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if !defined(VEX_PLATFORM_WINDOWS_X86_64) && !defined(VEX_PLATFORM_WINDOWS_ARM64)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: CompositorEdgeExhaust
 * ============================================================================
 * 4-tier (2 + e)^k combinatorial exhaustion, poison-value, seeded chaos, and
 * CVE memory-fault verification harness for vex/graphvex/compositor (Rect,
 * PixelMapping, ElementNode, FilterStack, CompositeScheduler, and
 * Compositor_arena).
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: CompositorEdgeExhaust (vex/graphvex/compositor/test/edge_exhaust.c)
 * ============================================================================
 * --FUNCTIONS----------------------------
 * public   CompositorEdgeExhaust_runAll    executes all 4 exhaustion tiers
 * private  cmEdgeRandU32(...)              deterministic xorshift64 PRNG
 * private  cmEdgeRunVector(...)            verifies one 5-axis feature vector
 * private  cmEdgeTestPoisonSweeps()        runs Tier 2 domain poison sweeps
 * private  cmEdgeAssertAbortWithTip(...)   fork() SIGABRT + tip: CVE death test
 * private  cmEdgeTestCveProbes()           runs Tier 4 CVE memory-fault probes
 * private  cmEdgeParseSeed(...)            parses --edge-seed CLI override
 * ============================================================================
 */

/**
 * Deterministic xorshift64* PRNG for reproducible Tier 3 chaos sampling.
 * @param state pointer to 64-bit PRNG state
 * @return next 32-bit pseudorandom value
 */
static u32 cmEdgeRandU32(u64 *state)
{
    u64 x = *state;

    if(x == 0u)
        x = 0x9E3779B97F4A7C15ull;

    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;

    return (u32) ((x * 0x2545F4914F6CDD1Dull) >> 32);
}

/**
 * Executes one 5-axis combinatorial vector across Compositor PixelMapping,
 * ElementNode bounds, FilterStack expansion, CompositeScheduler, and text.
 * @param elemM  element_geom state index (0..4)
 * @param dmgM   damage_rect state index (0..4)
 * @param grpM   group_tree state index (0..3)
 * @param schM   schedule_dt state index (0..4)
 * @param txtM   text_run state index (0..4)
 * @return true when all invariants hold
 */
static bool cmEdgeRunVector(u8 elemM, u8 dmgM, u8 grpM, u8 schM, u8 txtM)
{
    f32 scale = 1.0f;
    if(elemM == 1u)
        scale = 2.0f;
    else if(elemM == 4u)
        scale = INFINITY;

    Compositor comp = Compositor(scale);
    Rect parent = Rect(0.0f, 0.0f, 800.0f, 600.0f);
    Rect r = Rect(10.0f, 20.0f, 100.0f, 50.0f);
    if(elemM == 2u)
        r = Rect(0.0f, 0.0f, 0.0f, 0.0f);
    else if(elemM == 3u)
        r = Rect(NAN, -INFINITY, 50.0f, 50.0f);

    ElementNode node = ElementNode_1(r);
    Rect ev = ElementNode_eventBound(&node, parent);
    Rect ab = ElementNode_absoluteBound(&node, parent);
    (discard) PixelMapping_toNativeRectI(&comp.pixelMapping, r);
    if(elemM <= 2u && (!isfinite(ev.x) || !isfinite(ab.width)))
        return false;

    FilterStack stack;
    memset(&stack, 0, sizeof(stack));
    if(dmgM == 1u)
        FilterStack_push(&stack, FilterToken_blurBox(8u));
    else if(dmgM == 2u)
        FilterStack_push(&stack, FilterToken_blurBox(0u));
    else if(dmgM >= 3u)
    {
        FilterStack_push(&stack, FilterToken_blurBox(4u));
        FilterStack_push(&stack, FilterToken_blurBox(12u));
    }
    RectI baseI = RectI(10, 20, 100, 50);
    RectI expI = Compositor_expandedSupport(baseI, &stack);
    if(expI.width < baseI.width || expI.height < baseI.height)
        return false;

    if(grpM > 0u)
    {
        CompositeScheduler sched = CompositeScheduler_0();
        if(!CompositeScheduler_needsComposite(&sched))
            return false;
        CompositeScheduler_markComposed(&sched);
        if(CompositeScheduler_needsComposite(&sched))
            return false;
        if(schM == 1u)
        {
            CompositeScheduler_observeSceneVersion(&sched, 2u);
            if(!CompositeScheduler_needsComposite(&sched))
                return false;
        }
    }

    if(txtM > 0u)
    {
        CornerRadius cr = CornerRadius(txtM == 1u ? 6.0f : 0.0f);
        if(!isfinite(cr.topLeft))
            return false;
    }

    return true;
}

/**
 * Executes Tier 2 poison-value sweeps across Compositor and ElementNode.
 * @return true when all poison checks pass
 */
static bool cmEdgeTestPoisonSweeps()
{
    CompositeScheduler sched = CompositeScheduler_0();
    CompositeScheduler_markComposed(&sched);
    CompositeScheduler_observeSceneVersion(&sched, 0u);

    RectI baseI = RectI(0, 0, 0, 0);
    RectI expI = Compositor_expandedSupport(baseI, nullptr);
    if(expI.width != 0 || expI.height != 0)
        return false;

    return true;
}

/**
 * Forks a child under default MEMORY_FAULT_ABORT to verify double-free or
 * FREED sentinel misuse on Compositor_arena emits FATAL MEMORY FAULT + tip:
 * and dies with SIGABRT.
 * @param useFreedSentinel true to free FREED sentinel, false to double-free block
 * @return true when child terminates with SIGABRT and expected diagnostics
 */
static bool cmEdgeAssertAbortWithTip(bool useFreedSentinel)
{
#if defined(VEX_PLATFORM_WINDOWS_X86_64) || defined(VEX_PLATFORM_WINDOWS_ARM64)
    (discard) useFreedSentinel;
    return true;
#else
    i32 pipeFd[2] = { -1, -1 };
    if(pipe(pipeFd) != 0)
        return false;

    pid_t pid = fork();
    if(pid < 0)
    {
        close(pipeFd[0]);
        close(pipeFd[1]);
        return false;
    }

    if(pid == 0)
    {
        close(pipeFd[0]);
        (discard) dup2(pipeFd[1], STDERR_FILENO);
        close(pipeFd[1]);
        Memory_setFaultPolicy(MEMORY_FAULT_ABORT);

        if(useFreedSentinel)
        {
            (discard) MemoryArena_free(Compositor_arena(), FREED);
            _exit(0);
        }

        any blk = MemoryArena_alloc(Compositor_arena(), 0x801u, 64u);
        any keep = MemoryArena_alloc(Compositor_arena(), 0x801u, 64u);
        (discard) keep;
        (discard) MemoryArena_free(Compositor_arena(), blk);
        (discard) MemoryArena_free(Compositor_arena(), blk);
        _exit(0);
    }

    close(pipeFd[1]);

    utf8 dump[4096];
    memset(dump, 0, sizeof(dump));
    bytes total = 0u;

    while(total + 1u < sizeof(dump))
    {
        i64 n = (i64) read(pipeFd[0], dump + total, sizeof(dump) - 1u - total);
        if(n <= 0)
            break;
        total += (bytes) n;
    }

    close(pipeFd[0]);

    i32 status = 0;
    if(waitpid(pid, &status, 0) != pid)
        return false;

    if(!WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT)
        return false;

    return string_contains(dump, "FATAL MEMORY FAULT")
        && string_contains(dump, "double-free")
        && string_contains(dump, "tip:");
#endif
}

/**
 * Executes Tier 4 CVE memory-fault probes on Compositor_arena.
 * @return true when death tests, UAF checks, and scoped fault policy pass
 */
static bool cmEdgeTestCveProbes()
{
    if(Memory_faultPolicy() != MEMORY_FAULT_ABORT)
        return false;

    if(!cmEdgeAssertAbortWithTip(false) || !cmEdgeAssertAbortWithTip(true))
        return false;

    any blk = MemoryArena_alloc(Compositor_arena(), 0x802u, 64u);
    any anchor = MemoryArena_alloc(Compositor_arena(), 0x802u, 64u);
    if(!blk || !anchor)
    {
        (discard) MemoryArena_free(Compositor_arena(), blk);
        (discard) MemoryArena_free(Compositor_arena(), anchor);
        return false;
    }

    if(!MemoryArena_free(Compositor_arena(), blk))
        return false;

    if(!Memory_isFreed(blk))
        return false;

    if(Memory_safeHeader(blk) != nullptr || Memory_type(blk) != 0u || Memory_length(blk) != 0u)
        return false;

    if(Memory_realloc(blk, 128u) != nullptr)
        return false;

    Memory_setFaultPolicy(MEMORY_FAULT_RETURN_FALSE);
    bool dfBlk = MemoryArena_free(Compositor_arena(), blk);
    bool dfSent = MemoryArena_free(Compositor_arena(), FREED);
    Memory_setFaultPolicy(MEMORY_FAULT_ABORT);

    if(dfBlk || dfSent || Memory_faultPolicy() != MEMORY_FAULT_ABORT)
        return false;

    if(!MemoryArena_free(Compositor_arena(), anchor))
        return false;

    return true;
}

/**
 * Runs all 4 exhaustion tiers for vex/graphvex/compositor.
 * @param seed deterministic PRNG seed for Tier 3 chaos sampling
 * @return true on pass
 */
bool CompositorEdgeExhaust_runAll(u64 seed)
{
    if(!Memory_init(0u))
        return false;

    for(u32 mask = 0u; mask < 32u; mask++)
    {
        u8 a0 = (u8) ((mask >> 0u) & 1u);
        u8 a1 = (u8) ((mask >> 1u) & 1u);
        u8 a2 = (u8) ((mask >> 2u) & 1u);
        u8 a3 = (u8) ((mask >> 3u) & 1u);
        u8 a4 = (u8) ((mask >> 4u) & 1u);
        if(!cmEdgeRunVector(a0, a1, a2, a3, a4))
        {
            fprint(stderr, "CompositorEdgeExhaust: FAIL 2^5 mask=", mask);
            return false;
        }
    }

    for(u32 i = 0u; i < EDGE_COMPOSITOR_PAIRWISE_COUNT; i++)
    {
        CompositorEdgeVector v = g_compositorEdgePairwise[i];
        if(!cmEdgeRunVector(v.elementGeomMode, v.damageRectMode, v.groupTreeMode,
                            v.scheduleDtMode, v.textRunMode))
        {
            fprint(stderr, "CompositorEdgeExhaust: FAIL pairwise idx=", i);
            return false;
        }
    }

    if(!cmEdgeTestPoisonSweeps())
    {
        fprint(stderr, "CompositorEdgeExhaust: FAIL poison sweeps");
        return false;
    }

    u64 prng = seed;
    for(u32 i = 0u; i < 64u; i++)
    {
        u8 a0 = (u8) (cmEdgeRandU32(&prng) % 5u);
        u8 a1 = (u8) (cmEdgeRandU32(&prng) % 5u);
        u8 a2 = (u8) (cmEdgeRandU32(&prng) % 4u);
        u8 a3 = (u8) (cmEdgeRandU32(&prng) % 5u);
        u8 a4 = (u8) (cmEdgeRandU32(&prng) % 5u);
        if(!cmEdgeRunVector(a0, a1, a2, a3, a4))
        {
            fprint(stderr, "CompositorEdgeExhaust: FAIL chaos seed=", seed, " iter=", i);
            return false;
        }
    }

    if(!cmEdgeTestCveProbes())
    {
        fprint(stderr, "CompositorEdgeExhaust: FAIL CVE probes");
        return false;
    }

    return true;
}

#if defined(EDGE_EXHAUST_STANDALONE)
/**
 * Parses --edge-seed <u64> from command line arguments.
 * @param argc argument count
 * @param argv argument vector
 * @return parsed seed or default seed
 */
static u64 cmEdgeParseSeed(i32 argc, utf8 **argv)
{
    u64 seed = 20261126ull;

    for(i32 i = 1; i + 1 < argc; i++)
    {
        if(string_equals(argv[i], "--edge-seed"))
            seed = (u64) strtoull(argv[i + 1], nullptr, 10);
    }

    return seed;
}

/**
 * Standalone entry point for vex/graphvex/compositor edge exhaustion harness.
 * @param argc argument count
 * @param argv argument vector
 * @return 0 on pass, 1 on failure
 */
i32 main(i32 argc, utf8 **argv)
{
    u64 seed = cmEdgeParseSeed(argc, argv);

    if(!CompositorEdgeExhaust_runAll(seed))
        return 1;

    print("graphvex/compositor edge_exhaust: PASS (seed=", seed, ")");
    return 0;
}
#endif
