#ifndef COMPOSITOR_TEST_EDGE_MATRIX_VECTORS_H
#define COMPOSITOR_TEST_EDGE_MATRIX_VECTORS_H

#include "vex.h"

#define EDGE_COMPOSITOR_PAIRWISE_COUNT 39u

/**
 * Generated t=2 pairwise covering array for preset 'compositor'.
 * Full (2+e)^k space: 2500 | 2^k core: 32 | pairwise vectors: 39.
 *
 * u8 elementGeomMode - 0=off_valid, 1=on_transformed, 2=zero_size, 3=nan_pos, 4=inf_scale
 * u8 damageRectMode  - 0=off_empty, 1=on_dirty_merge, 2=neg_rect, 3=nan_rect, 4=overflow_union
 * u8 groupTreeMode   - 0=off_flat, 1=on_nested, 2=self_parent_cycle, 3=null_child
 * u8 scheduleDtMode  - 0=off_16ms, 1=on_60hz, 2=zero_dt, 3=neg_dt, 4=nan_dt
 * u8 textRunMode     - 0=off_empty, 1=on_ascii, 2=nullptr, 3=invalid_utf8, 4=zero_font_size
 */
typedef struct CompositorEdgeVector {
    u8 elementGeomMode;
    u8 damageRectMode;
    u8 groupTreeMode;
    u8 scheduleDtMode;
    u8 textRunMode;
} CompositorEdgeVector;

/**
 * Covering array of 39 t=2 pairwise vectors for preset 'compositor'.
 */
static const CompositorEdgeVector g_compositorEdgePairwise[EDGE_COMPOSITOR_PAIRWISE_COUNT] = {
    { 3, 3, 0, 4, 0 },
    { 2, 0, 3, 4, 4 },
    { 4, 4, 2, 3, 1 },
    { 2, 1, 1, 0, 3 },
    { 3, 2, 3, 3, 2 },
    { 0, 4, 0, 1, 3 },
    { 1, 3, 2, 1, 2 },
    { 1, 1, 0, 0, 1 },
    { 0, 2, 1, 1, 0 },
    { 4, 1, 3, 2, 0 },
    { 3, 2, 2, 0, 4 },
    { 1, 3, 1, 2, 1 },
    { 0, 1, 1, 4, 2 },
    { 1, 0, 2, 2, 3 },
    { 0, 0, 0, 3, 0 },
    { 0, 1, 1, 3, 4 },
    { 2, 3, 0, 0, 2 },
    { 3, 4, 0, 2, 2 },
    { 1, 3, 3, 4, 3 },
    { 2, 0, 3, 1, 1 },
    { 4, 4, 3, 0, 0 },
    { 0, 2, 3, 2, 1 },
    { 4, 1, 1, 1, 2 },
    { 4, 3, 0, 2, 4 },
    { 4, 2, 1, 4, 3 },
    { 0, 4, 2, 4, 4 },
    { 2, 4, 2, 4, 0 },
    { 3, 0, 2, 0, 1 },
    { 1, 4, 1, 4, 1 },
    { 3, 1, 1, 1, 4 },
    { 1, 2, 1, 3, 4 },
    { 0, 3, 2, 3, 3 },
    { 2, 0, 1, 0, 2 },
    { 2, 2, 0, 2, 1 },
    { 4, 0, 0, 0, 2 },
    { 1, 1, 2, 3, 0 },
    { 0, 4, 2, 0, 1 },
    { 3, 3, 2, 4, 3 },
    { 2, 0, 3, 3, 0 }
};

#endif
