/** paint/paint.c -- Rect-First forward GPU painter over graphvex Graphics_*. */

#include "vex.h"
#include "paint/paint.h"
#include "nio/graphvex_memory.h"

#include <math.h>
#include <string.h>

#define RECT_BATCH_DEFAULT_CAP 64u
#define ID_COLLAGE_RECT_BATCH  0x0154u
#define ID_COLLAGE_RECT_PRIMS  0x0155u

/**
 * Opaque RectBatch backing storage.
 * RectPrim *items - arena-allocated array of rect primitives
 * u32 count - active primitive count
 * u32 capacity - allocated primitive slots
 * u32 _pad - alignment padding
 */
struct RectBatch {
    RectPrim *items;
    u32 count;
    u32 capacity;
    u32 _pad;
};

;;DEFINITION
/**
 * Rect-First forward GPU painter queuing analytic rounded-rect, circle,
 * border, and soft-shadow primitives and rendering them in one pass via
 * collage_rect.metal or the linear-light software-uma fallback.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASS: RectBatch (compositor/paint/paint.c)
 * ============================================================================
 * Growable batch of RectPrim records rendered into a GraphicsImage target.
 *
 * FUNCTION REGISTRY:
 *   - RectBatch_1(initialCapacity) / RectBatch_destroy / RectBatch_reset / RectBatch_count
 *   - RectBatch_push / pushRect / pushShadow / pushCircle / render
 * ============================================================================
 */

/** ---------------------------------------------------------------- Internal accessors */

;;GETTER
static RectPrim *RectBatch_items(const RectBatch *b)
{
    return b ? (*b).items : nullptr;
}
;;SETTER
static fn RectBatch_setItems(RectBatch *b, RectPrim *v)
{
    if (b)
        (*b).items = v;
}
;;GETTER
static u32 RectBatch_countField(const RectBatch *b)
{
    return b ? (*b).count : 0u;
}
;;SETTER
static fn RectBatch_setCountField(RectBatch *b, u32 v)
{
    if (b)
        (*b).count = v;
}
;;GETTER
static u32 RectBatch_capacityField(const RectBatch *b)
{
    return b ? (*b).capacity : 0u;
}
;;SETTER
static fn RectBatch_setCapacityField(RectBatch *b, u32 v)
{
    if (b)
        (*b).capacity = v;
}

/** ---------------------------------------------------------------- Lifecycle */

static RectPrim *RectBatch_initItems(u32 cap) {
    return (RectPrim*) MemoryArena_alloc(Graphvex_arena(), 0, (bytes) cap * sizeof(RectPrim));
}

;;DECONSTRUCT
static fn RectBatch_items_destroy(RectPrim *items) {
    if (items)
        MemoryArena_free(Graphvex_arena(), items);
}

static RectBatch *RectBatch_init(u32 initialCapacity) {
    u32 cap = initialCapacity > 0u ? initialCapacity : RECT_BATCH_DEFAULT_CAP;
    RectBatch *b = (RectBatch*) MemoryArena_alloc(Graphvex_arena(), 0, sizeof(RectBatch));
    if (!b)
        return nullptr;
    memset(b, 0, sizeof(RectBatch));
    RectPrim *items = RectBatch_initItems(cap);
    if (!items) {
        RectBatch_destroy(b);
        return nullptr;
    }
    RectBatch_setItems(b, items);
    RectBatch_setCountField(b, 0u);
    RectBatch_setCapacityField(b, cap);
    return b;
}

;;CONSTRUCTOR
RectBatch *RectBatch_1(u32 initialCapacity) {
    return RectBatch_init(initialCapacity);
}

;;DECONSTRUCT
fn RectBatch_destroy(RectBatch *batch) {
    if (!batch)
        return;
    RectBatch_items_destroy(RectBatch_items(batch));
    MemoryArena_free(Graphvex_arena(), batch);
}

fn RectBatch_reset(RectBatch *batch) {
    if (batch)
        RectBatch_setCountField(batch, 0u);
}

u32 RectBatch_count(const RectBatch *batch) {
    return RectBatch_countField(batch);
}

/** ---------------------------------------------------------------- Builders */

static bool rectBatchGrow(RectBatch *batch, u32 needed) {
    u32 cap = RectBatch_capacityField(batch);
    if (needed <= cap)
        return true;
    u32 nextCap = cap > 0u ? cap * 2u : RECT_BATCH_DEFAULT_CAP;
    while (nextCap < needed)
       nextCap *= 2u;
    RectPrim *next = RectBatch_initItems(nextCap);
    if (!next)
        return false;
    RectPrim *old = RectBatch_items(batch);
    u32 count = RectBatch_countField(batch);
    if (old && count > 0u)
        memcpy(next, old, (bytes) count * sizeof(RectPrim));
    RectBatch_items_destroy(old);
    RectBatch_setItems(batch, next);
    RectBatch_setCapacityField(batch, nextCap);
    return true;
}

bool RectBatch_push(RectBatch *batch, RectPrim prim) {
    if (!batch)
        return false;
    u32 count = RectBatch_countField(batch);
    if (!rectBatchGrow(batch, count + 1u))
        return false;
    RectPrim *items = RectBatch_items(batch);
    items[count] = prim;
    RectBatch_setCountField(batch, count + 1u);
    return true;
}

static RectPrim rectWithClip(RectPrim p, Rect clip) {
    if (clip.width > 0.0f && clip.height > 0.0f) {
        p.clipX0 = clip.x;
        p.clipY0 = clip.y;
        p.clipX1 = clip.x + clip.width;
        p.clipY1 = clip.y + clip.height;
    } else {
        p.clipX0 = 0.0f;
        p.clipY0 = 0.0f;
        p.clipX1 = 0.0f;
        p.clipY1 = 0.0f;
    }
    return p;
}

bool RectBatch_pushRect(RectBatch *batch, Rect bounds, CornerRadius radius,
                        u32 fillRGBA, u32 borderRGBA, f32 borderWidth, Rect clip) {
    RectPrim p = { 0 };
    p.x = bounds.x;
    p.y = bounds.y;
    p.width = bounds.width;
    p.height = bounds.height;
    p.radiusTL = radius.topLeft;
    p.radiusTR = radius.topRight;
    p.radiusBR = radius.bottomRight;
    p.radiusBL = radius.bottomLeft;
    p.fillRGBA = fillRGBA;
    p.borderRGBA = borderRGBA;
    p.borderWidth = borderWidth;
    p.shadowBlur = 0.0f;
    p.flags = RECT_PRIM_NONE;
    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushShadow(RectBatch *batch, Rect bounds, CornerRadius radius,
                          u32 shadowRGBA, f32 blurRadius, Rect clip) {
    RectPrim p = { 0 };
    p.x = bounds.x;
    p.y = bounds.y;
    p.width = bounds.width;
    p.height = bounds.height;
    p.radiusTL = radius.topLeft;
    p.radiusTR = radius.topRight;
    p.radiusBR = radius.bottomRight;
    p.radiusBL = radius.bottomLeft;
    p.fillRGBA = shadowRGBA;
    p.borderRGBA = 0u;
    p.borderWidth = 0.0f;
    p.shadowBlur = blurRadius;
    p.flags = RECT_PRIM_SHADOW;
    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushCircle(RectBatch *batch, f32 cx, f32 cy, f32 radius,
                          u32 fillRGBA, u32 borderRGBA, f32 borderWidth, Rect clip) {
    Rect bounds = Rect(cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    CornerRadius cr = CornerRadius(radius);
    return RectBatch_pushRect(batch, bounds, cr, fillRGBA, borderRGBA, borderWidth, clip);
}

/** ---------------------------------------------------------------- Linear-light UMA reference pass */

static f32 rectSrgbToLinear(f32 c) {
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static f32 rectLinearToSrgb(f32 c) {
    if (c < 0.0f)
        c = 0.0f;
    if (c > 1.0f)
        c = 1.0f;
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static u8 rectFloatToU8(f32 v) {
    if (v <= 0.0f)
        return 0u;
    if (v >= 1.0f)
        return 255u;
    return (u8) (v * 255.0f + 0.5f);
}

static f32 rectClamp(f32 v, f32 lo, f32 hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static f32 rectSdRoundedBox(f32 px, f32 py, f32 bx, f32 by,
                            f32 tl, f32 tr, f32 br, f32 bl) {
    f32 r = (px > 0.0f) ? ((py > 0.0f) ? br : tr) : ((py > 0.0f) ? bl : tl);
    f32 maxR = bx < by ? bx : by;
    r = rectClamp(r, 0.0f, maxR);
    f32 qx = fabsf(px) - bx + r;
    f32 qy = fabsf(py) - by + r;
    f32 mx = qx > 0.0f ? qx : 0.0f;
    f32 my = qy > 0.0f ? qy : 0.0f;
    f32 inside = qx > qy ? qx : qy;
    if (inside > 0.0f)
        inside = 0.0f;
    return inside + sqrtf(mx * mx + my * my) - r;
}

static fn rectBlendColor(f32 acc[4], u32 rgba, f32 coverage) {
    f32 a = ((f32) (rgba & 0xFFu) / 255.0f) * coverage;
    if (a <= 0.0f)
        return;
    f32 sr = rectSrgbToLinear((f32) ((rgba >> 24) & 0xFFu) / 255.0f) * a;
    f32 sg = rectSrgbToLinear((f32) ((rgba >> 16) & 0xFFu) / 255.0f) * a;
    f32 sb = rectSrgbToLinear((f32) ((rgba >> 8) & 0xFFu) / 255.0f) * a;
    f32 invA = 1.0f - a;
    acc[0] = sr + acc[0] * invA;
    acc[1] = sg + acc[1] * invA;
    acc[2] = sb + acc[2] * invA;
    acc[3] = a + acc[3] * invA;
}

static bool rectSwRenderPass(const VideoPool *pool, const GraphicsImage *target,
                             const RectPrim *prims, u32 count) {
    u8 *dst = (u8*) VideoMemory_map(pool, GraphicsImage_data(target));
    if (!dst)
        return false;
    u32 w = GraphicsImage_width(target);
    u32 h = GraphicsImage_height(target);
    u32 stride = GraphicsImage_strideBytes(target);

    for (u32 y = 0u; y < h; y++) {
        f32 py = (f32) y + 0.5f;
        for (u32 x = 0u; x < w; x++) {
            f32 px = (f32) x + 0.5f;
            bytes off = (bytes) y * (bytes) stride + (bytes) x * 4u;
            f32 da = (f32) dst[off + 3u] / 255.0f;
            f32 acc[4] = {
                rectSrgbToLinear((f32) dst[off + 0u] / 255.0f) * da,
                rectSrgbToLinear((f32) dst[off + 1u] / 255.0f) * da,
                rectSrgbToLinear((f32) dst[off + 2u] / 255.0f) * da,
                da,
            };
            bool touched = false;
            for (u32 i = 0u; i < count; i++) {
                RectPrim r = prims[i];
                if (r.width <= 0.0f || r.height <= 0.0f)
                    continue;
                if (r.clipX1 > r.clipX0 && r.clipY1 > r.clipY0) {
                    if (px < r.clipX0 || px > r.clipX1 || py < r.clipY0 || py > r.clipY1)
                        continue;
                }
                f32 pad = (r.flags & RECT_PRIM_SHADOW) != 0u
                    ? (r.shadowBlur * 2.5f > 2.0f ? r.shadowBlur * 2.5f : 2.0f)
                    : 1.5f;
                if (px < r.x - pad || px > r.x + r.width + pad ||
                    py < r.y - pad || py > r.y + r.height + pad) {
                    continue;
                }
                f32 hx = r.width * 0.5f;
                f32 hy = r.height * 0.5f;
                f32 dist = rectSdRoundedBox(px - (r.x + hx), py - (r.y + hy), hx, hy,
                                            r.radiusTL, r.radiusTR, r.radiusBR, r.radiusBL);
                if ((r.flags & RECT_PRIM_SHADOW) != 0u) {
                    f32 sigma = r.shadowBlur * 0.5f > 0.5f ? r.shadowBlur * 0.5f : 0.5f;
                    f32 cov = dist <= 0.0f ? 1.0f : expf(-(dist * dist) / (2.0f * sigma * sigma));
                    if (cov > 1e-4f) {
                        rectBlendColor(acc, r.fillRGBA, cov);
                        touched = true;
                    }
                    continue;
                }
                f32 outerCov = rectClamp(0.5f - dist, 0.0f, 1.0f);
                if (outerCov <= 0.0f)
                    continue;
                touched = true;
                if (r.borderWidth > 0.0f && (r.borderRGBA & 0xFFu) != 0u) {
                    f32 innerCov = rectClamp(0.5f - (dist + r.borderWidth), 0.0f, 1.0f);
                    f32 borderCov = rectClamp(outerCov - innerCov, 0.0f, 1.0f);
                    if ((r.fillRGBA & 0xFFu) != 0u)
                        rectBlendColor(acc, r.fillRGBA, outerCov);
                    if (borderCov > 0.0f)
                        rectBlendColor(acc, r.borderRGBA, borderCov);
                } else if ((r.fillRGBA & 0xFFu) != 0u) {
                    rectBlendColor(acc, r.fillRGBA, outerCov);
                }
            }
            if (touched) {
                f32 a = rectClamp(acc[3], 0.0f, 1.0f);
                f32 invA = a > 1e-6f ? 1.0f / a : 0.0f;
                dst[off + 0u] = rectFloatToU8(rectLinearToSrgb(acc[0] * invA));
                dst[off + 1u] = rectFloatToU8(rectLinearToSrgb(acc[1] * invA));
                dst[off + 2u] = rectFloatToU8(rectLinearToSrgb(acc[2] * invA));
                dst[off + 3u] = rectFloatToU8(a);
            }
        }
    }
    return true;
}

/** ---------------------------------------------------------------- GPU dispatch with per-Graphics shader cache */

static Graphics *s_cachedGraphics = nullptr;
static u32 s_cachedRectShader = 0u;

static bool rectIsSoftwareDriver(const Graphics *g) {
    string name = Graphics_driverName(g);
    return name != nullptr && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

static u32 rectEnsureShader(Graphics *g) {
    if (s_cachedGraphics == g && s_cachedRectShader != 0u)
        return s_cachedRectShader;
    u32 id = Graphics_registerRender(g, "vex/graphvex/api/shader/msl/collage_rect.metal",
                                     "collage_rect_vert:collage_rect_frag");
    if (id == 0u) {
        id = Graphics_registerRender(g, "shader/msl/collage_rect.metal",
                                     "collage_rect_vert:collage_rect_frag");
    }
    if (id != 0u) {
        s_cachedGraphics = g;
        s_cachedRectShader = id;
    }
    return id;
}

bool RectBatch_render(const RectBatch *batch, Graphics *g, VideoArena *arena,
                      GraphicsImage *target) {
    if (!batch || !g || !arena || !GraphicsImage_isValid(target))
        return false;
    u32 count = RectBatch_countField(batch);
    if (count == 0u)
        return true;

    if (rectIsSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        return rectSwRenderPass(Graphics_pool(g), target, RectBatch_items(batch), count);
    }

    u32 shaderId = rectEnsureShader(g);
    if (shaderId == 0u)
        return false;

    bytes primBytes = (bytes) count * sizeof(RectPrim);
    vpointer primAddr = VideoArena_alloc(arena, primBytes, 32u);
    if (primAddr == 0u || !VideoMemory_write(Graphics_pool(g), primAddr, RectBatch_items(batch), primBytes))
        return false;

    CollageRectPassUniform u = {
        .dstWidth = GraphicsImage_width(target),
        .dstHeight = GraphicsImage_height(target),
        .dstStrideBytes = GraphicsImage_strideBytes(target),
        .rectCount = count,
    };
    vpointer uAddr = VideoArena_alloc(arena, sizeof u, 32u);
    if (uAddr == 0u || !VideoMemory_write(Graphics_pool(g), uAddr, &u, sizeof u))
        return false;

    Graphics_setTarget(g, target);
    return Graphics_draw(g, shaderId, primAddr, 0u, count, uAddr, sizeof u);
}
