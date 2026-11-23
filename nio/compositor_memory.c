#include "vex.h"
#include "nio/compositor_memory.h"

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: CompositorMemory (graphvex/compositor/nio/compositor_memory.c)
 * ============================================================================
 * Per-library MemoryArena owner for Graphvex Compositor, backed by Relational
 * Engine's MemoryPool. Starts at zero OS pages and grows on demand until OOM.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: CompositorMemory (nio/compositor_memory)
 * ============================================================================
 * Lazily creates and shuts down Compositor's dedicated MemoryArena.
 * ============================================================================
 */

static MemoryArena *s_compositorArena = nullptr;

/** Lazily create and return Compositor's page-pooled MemoryArena. */
MemoryArena *Compositor_arena() {
    if (s_compositorArena == nullptr)
        s_compositorArena = MemoryArena();
    return s_compositorArena;
}

/** Destroy Compositor's MemoryArena and return all pages to MemoryPool. */
fn Compositor_arenaShutdown() {
    if (s_compositorArena != nullptr) {
        MemoryArena_destroy(s_compositorArena);
        s_compositorArena = nullptr;
    }
}
