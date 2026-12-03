#ifndef COLLAGE_SOURCE_INTERNAL_H
#define COLLAGE_SOURCE_INTERNAL_H

/**
 * source/source_internal.h -- private AnimatedImage frame ring storage.
 */

#include "vex.h"
#include "source/source.h"

/**
 * Multi-frame decoded animated image sequence stored in Compositor_arena().
 *
 * GraphicsImage *frames - owned array of uploaded ImageArena frame textures
 * u32 *delaysMs         - owned per-frame delay array in milliseconds
 * u32 frameCount        - number of frames in sequence
 * u32 width             - logical frame width in pixels
 * u32 height            - logical frame height in pixels
 */
struct AnimatedImageData {
    GraphicsImage *frames;
    u32 *delaysMs;
    u32 frameCount;
    u32 width;
    u32 height;
};

#endif
