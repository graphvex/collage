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

static MemoryArena *s_compositorArena = nullptr;
static CompositorPool *s_compositorPool = nullptr;
static CompositorArena *s_compositorAssetArena = nullptr;
static CompositorArena *s_compositorFrameArena = nullptr;

MemoryArena *Compositor_arena()
{
    if (s_compositorArena == nullptr)
        s_compositorArena = MemoryArena();

    return s_compositorArena;
}

CompositorPool *Compositor_pool()
{
    if (s_compositorPool == nullptr)
        s_compositorPool = ImagePool(COMPOSITOR_POOL_SLAB_BYTES);

    return s_compositorPool;
}

CompositorArena *Compositor_assetArena()
{
    if (s_compositorAssetArena == nullptr) {
        CompositorPool *pool = Compositor_pool();
        if (pool != nullptr)
            s_compositorAssetArena = ImageArena(pool, IMAGE_MEMORY_SHARED, 0u);
    }
    return s_compositorAssetArena;
}

CompositorArena *Compositor_frameArena()
{
    if (s_compositorFrameArena == nullptr) {
        CompositorPool *pool = Compositor_pool();
        if (pool != nullptr)
            s_compositorFrameArena = ImageArena(pool, IMAGE_MEMORY_SHARED, 0u);
    }
    return s_compositorFrameArena;
}

bool Compositor_bindGraphics(Graphics *g)
{
    if (g == nullptr)
        return false;

    CompositorPool *pool = Compositor_pool();
    if (pool == nullptr)
        return false;

    return Graphics_attachPool(g, pool);
}

fn Compositor_arenaShutdown()
{
    if (s_compositorFrameArena != nullptr) {
        ImageArena_destroy(s_compositorFrameArena);
        s_compositorFrameArena = nullptr;
    }
    if (s_compositorAssetArena != nullptr) {
        ImageArena_destroy(s_compositorAssetArena);
        s_compositorAssetArena = nullptr;
    }
    if (s_compositorPool != nullptr) {
        ImagePool_destroy(s_compositorPool);
        s_compositorPool = nullptr;
    }
    if (s_compositorArena != nullptr) {
        MemoryArena_destroy(s_compositorArena);
        s_compositorArena = nullptr;
    }
}
