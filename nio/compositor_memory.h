#ifndef NIO_COMPOSITOR_MEMORY_H
#define NIO_COMPOSITOR_MEMORY_H

/**
 * nio/compositor_memory.h -- CPU MemoryArena and standalone GPU
 * CompositorPool / CompositorArena owners for collage.
 */

#include "vex.h"
#include "nio/mem.h"
#include "graphvex.h"

#define COMPOSITOR_POOL_SLAB_BYTES (4u * 1024u * 1024u)

typedef ImagePool  CompositorPool;
typedef ImageArena CompositorArena;

MemoryArena *Compositor_arena();
CompositorPool *Compositor_pool();
CompositorArena *Compositor_assetArena();
CompositorArena *Compositor_frameArena();
bool Compositor_bindGraphics(Graphics *g);
fn Compositor_arenaShutdown();

#endif
