#ifndef NIO_COMPOSITOR_MEMORY_H
#define NIO_COMPOSITOR_MEMORY_H

#include "vex.h"
#include "nio/mem.h"

MemoryArena *Compositor_arena();
fn Compositor_arenaShutdown();

#endif
