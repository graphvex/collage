#include "vex.h"
#include "nio/compositor_memory.h"

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: CompositorMemory (graphvex/compositor/nio/compositor_memory.c)
 * ============================================================================
 * Per-library CPU MemoryArena and standalone GPU CompositorPool /
 * CompositorArena owners for collage (rect/text batches, glyph atlases,
 * shader uniforms, and filter scratch).
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: CompositorMemory (nio/compositor_memory)
 * ============================================================================
 * Lazily creates, binds, and tears down collage's CPU and GPU domain pools.
 *
 * --FUNCTIONS----------------------------
 * public   Compositor_arena           lazy CPU MemoryArena for collage
 * public   Compositor_pool            lazy standalone GPU CompositorPool
 * public   Compositor_assetArena      lazy persistent GPU asset CompositorArena
 * public   Compositor_frameArena      lazy per-frame GPU scratch CompositorArena
 * public   Compositor_bindGraphics    attaches CompositorPool to a Graphics context
 * public   Compositor_arenaShutdown   destroys GPU arenas, pool, and CPU arena
 * ============================================================================
 */

private MemoryArena *s_compositorArena = nullptr;
private CompositorPool s_compositorPool = { 0u, nullptr };
private CompositorArena s_compositorAssetArena = { 0u, nullptr };
private CompositorArena s_compositorFrameArena = { 0u, nullptr };

MemoryArena *Compositor_arena()
{
    if (!s_compositorArena)
        s_compositorArena = MemoryArena();

    return s_compositorArena;
}

CompositorPool Compositor_pool()
{
    if (!s_compositorPool.pointer || s_compositorPool.pointer == FREED)
        s_compositorPool = ImagePool(COMPOSITOR_POOL_SLAB_BYTES);

    return s_compositorPool;
}

CompositorArena Compositor_assetArena()
{
    if (!s_compositorAssetArena.pointer || s_compositorAssetArena.pointer == FREED) {
        CompositorPool pool = Compositor_pool();
        if (pool.pointer && pool.pointer != FREED)
            s_compositorAssetArena = ImageArena(pool, IMAGE_MEMORY_SHARED, 0u);
    }

    return s_compositorAssetArena;
}

CompositorArena Compositor_frameArena()
{
    if (!s_compositorFrameArena.pointer || s_compositorFrameArena.pointer == FREED) {
        CompositorPool pool = Compositor_pool();
        if (pool.pointer && pool.pointer != FREED)
            s_compositorFrameArena = ImageArena(pool, IMAGE_MEMORY_SHARED, 0u);
    }

    return s_compositorFrameArena;
}

bool Compositor_bindGraphics(Graphics g)
{
    if (!g.pointer || g.pointer == FREED)
        return false;

    CompositorPool pool = Compositor_pool();
    if (!pool.pointer || pool.pointer == FREED)
        return false;

    return Graphics_attachPool(g, pool);
}

fn Compositor_arenaShutdown()
{
    if (s_compositorFrameArena.pointer && s_compositorFrameArena.pointer != FREED)
        ImageArena_destroy(&s_compositorFrameArena);

    if (s_compositorAssetArena.pointer && s_compositorAssetArena.pointer != FREED)
        ImageArena_destroy(&s_compositorAssetArena);

    if (s_compositorPool.pointer && s_compositorPool.pointer != FREED)
        ImagePool_destroy(&s_compositorPool);

    if (s_compositorArena) {
        MemoryArena_destroy(s_compositorArena);
        s_compositorArena = nullptr;
    }
}
