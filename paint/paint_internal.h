#ifndef COLLAGE_PAINT_INTERNAL_H
#define COLLAGE_PAINT_INTERNAL_H

#include "paint/paint.h"

/**
 * Opaque RectBatch backing storage.
 *
 * RectPrim *items        - arena-allocated array of rect primitives
 * u32 count              - active primitive count
 * u32 capacity           - allocated primitive slots
 * u32 _pad               - alignment padding
 * CollageClip activeClip - active clip state applied to pushed rects
 */
struct RectBatchData {
    RectPrim *items;
    u32 count;
    u32 capacity;
    u32 _pad;
    CollageClip activeClip;
};

#endif
