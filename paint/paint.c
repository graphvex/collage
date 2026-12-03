/** paint/paint.c -- Rect-First forward GPU painter over graphvex Graphics_*. */

#include "vex.h"
#include "paint/paint_internal.h"
#include "nio/graphvex_memory.h"

#include <math.h>
#include <string.h>

#define RECT_BATCH_DEFAULT_CAP 64u
#define ID_COLLAGE_RECT_BATCH  0x0154u
#define ID_COLLAGE_RECT_PRIMS  0x0155u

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
private RectPrim *RectBatch_items(RectBatch b)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).items;
}

;;SETTER
private fn RectBatch_setItems(RectBatch b, RectPrim *v)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).items = v;
}

;;GETTER
private u32 RectBatch_countField(RectBatch b)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).count;
}

;;SETTER
private fn RectBatch_setCountField(RectBatch b, u32 v)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).count = v;
}

;;GETTER
private u32 RectBatch_capacityField(RectBatch b)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).capacity;
}

;;SETTER
private fn RectBatch_setCapacityField(RectBatch b, u32 v)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).capacity = v;
}

;;GETTER
private CollageClip RectBatch_clipField(RectBatch b)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return CollageClip_0();

    return (*x).activeClip;
}

;;SETTER
private fn RectBatch_setClipField(RectBatch b, CollageClip clip)
{
    RectBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).activeClip = clip;
}

/** ---------------------------------------------------------------- Lifecycle */

private RectPrim *RectBatch_initItems(u32 cap)
{
    return (RectPrim*) MemoryArena_alloc(Graphvex_arena(), 0, (bytes) cap * sizeof(RectPrim));
}

;;DECONSTRUCT
private fn RectBatch_items_destroy(RectPrim *items)
{
    if (items)
        MemoryArena_free(Graphvex_arena(), items);
}

private RectBatch RectBatch_init(u32 initialCapacity)
{
    RectBatch empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    u32 cap = initialCapacity > 0u ? initialCapacity : RECT_BATCH_DEFAULT_CAP;
    RectBatchData *data = (RectBatchData*) MemoryArena_alloc(Graphvex_arena(), TYPE_BYTE_ARRAY, sizeof(RectBatchData));
    if (!data)
        return empty;

    memset(data, 0, sizeof(RectBatchData));
    RectBatch b;
    b.id = TYPE_BYTE_ARRAY;
    b.pointer = data;

    RectPrim *items = RectBatch_initItems(cap);
    if (!items) {
        RectBatch_destroy(&b);
        return empty;
    }
    RectBatch_setItems(b, items);
    RectBatch_setCountField(b, 0u);
    RectBatch_setCapacityField(b, cap);
    return b;
}

;;CONSTRUCTOR
RectBatch RectBatch_1(u32 initialCapacity)
{
    return RectBatch_init(initialCapacity);
}

;;DECONSTRUCT
fn RectBatch_destroy(RectBatch *batch)
{
    if (!batch)
        return;

    RectBatch handle = *batch;
    if (!handle.pointer || handle.pointer == FREED)
        return;

    RectBatch_items_destroy(RectBatch_items(handle));
    Object_free(*batch);
}

fn RectBatch_reset(RectBatch batch)
{
    if (!batch.pointer || batch.pointer == FREED)
        return;

    RectBatch_setCountField(batch, 0u);
    RectBatch_setClipField(batch, CollageClip_0());
}

fn RectBatch_setClip(RectBatch batch, CollageClip clip)
{
    RectBatch_setClipField(batch, clip);
}

fn RectBatch_clearClip(RectBatch batch)
{
    RectBatch_setClipField(batch, CollageClip_0());
}

u32 RectBatch_count(RectBatch batch)
{
    return RectBatch_countField(batch);
}

/** ---------------------------------------------------------------- Builders */

private bool rectBatchGrow(RectBatch batch, u32 needed) {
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

static RectPrim rectApplyActiveClip(RectPrim p, CollageClip clip)
{
    if ((clip.flags & COLLAGE_CLIP_ACTIVE) == 0u)
        return p;

    if ((clip.flags & (COLLAGE_CLIP_ROUNDED | COLLAGE_CLIP_MATRIX)) == 0u)
        return p;

    p.clipLocalX = clip.bounds.x;
    p.clipLocalY = clip.bounds.y;
    p.clipLocalW = clip.bounds.width;
    p.clipLocalH = clip.bounds.height;
    p.clipRadiusTL = clip.radius.topLeft;
    p.clipRadiusTR = clip.radius.topRight;
    p.clipRadiusBR = clip.radius.bottomRight;
    p.clipRadiusBL = clip.radius.bottomLeft;
    if ((clip.flags & COLLAGE_CLIP_ROUNDED) != 0u)
        p.flags |= RECT_PRIM_CLIP_ROUNDED;

    if ((clip.flags & COLLAGE_CLIP_MATRIX) != 0u) {
        p.flags |= RECT_PRIM_CLIP_MATRIX;
        for (u32 i = 0u; i < 9u; i++)
            p.clipInvH[i] = clip.invH[i];
    }
    return p;
}

bool RectBatch_push(RectBatch batch, RectPrim prim)
{
    if (!batch.pointer || batch.pointer == FREED)
        return false;

    u32 count = RectBatch_countField(batch);
    if (!rectBatchGrow(batch, count + 1u))
        return false;

    RectPrim *items = RectBatch_items(batch);
    items[count] = rectApplyActiveClip(prim, RectBatch_clipField(batch));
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

Gradient Gradient_linear(f32 angleDeg, u32 c0, u32 c1)
{
    Gradient g;
    memset(&g, 0, sizeof(Gradient));
    g.kind = GRADIENT_LINEAR;
    g.stopCount = 2u;
    g.colors[0] = c0;
    g.colors[1] = c1;
    g.positions[0] = 0.0f;
    g.positions[1] = 1.0f;
    g.angleRad = angleDeg * (3.1415926535f / 180.0f);
    g.centerX = 0.5f;
    g.centerY = 0.5f;
    g.radius = 0.5f;

    return g;
}

Gradient Gradient_radial(f32 centerX, f32 centerY, f32 radius, u32 c0, u32 c1)
{
    Gradient g;
    memset(&g, 0, sizeof(Gradient));
    g.kind = GRADIENT_RADIAL;
    g.stopCount = 2u;
    g.colors[0] = c0;
    g.colors[1] = c1;
    g.positions[0] = 0.0f;
    g.positions[1] = 1.0f;
    g.centerX = centerX;
    g.centerY = centerY;
    g.radius = radius > 1e-4f ? radius : 0.5f;

    return g;
}

Gradient Gradient_conic(f32 centerX, f32 centerY, f32 angleDeg, u32 c0, u32 c1)
{
    Gradient g;
    memset(&g, 0, sizeof(Gradient));
    g.kind = GRADIENT_CONIC;
    g.stopCount = 2u;
    g.colors[0] = c0;
    g.colors[1] = c1;
    g.positions[0] = 0.0f;
    g.positions[1] = 1.0f;
    g.angleRad = angleDeg * (3.1415926535f / 180.0f);
    g.centerX = centerX;
    g.centerY = centerY;
    g.radius = 0.5f;

    return g;
}

Gradient Gradient_addStop(Gradient grad, f32 position, u32 colorRGBA)
{
    if (grad.stopCount >= 4u)
        return grad;

    f32 pos = position < 0.0f ? 0.0f : (position > 1.0f ? 1.0f : position);
    u32 idx = grad.stopCount;
    while (idx > 0u && grad.positions[idx - 1u] > pos) {
        grad.positions[idx] = grad.positions[idx - 1u];
        grad.colors[idx] = grad.colors[idx - 1u];
        idx = idx - 1u;
    }
    grad.positions[idx] = pos;
    grad.colors[idx] = colorRGBA;
    grad.stopCount = grad.stopCount + 1u;

    return grad;
}

bool RectBatch_pushRectMatrix(RectBatch batch, Rect bounds, CornerRadius radius,
                              u32 fillRGBA, const Gradient *grad, u32 borderRGBA,
                              f32 borderTop, f32 borderRight,
                              f32 borderBottom, f32 borderLeft,
                              const f32 h[9], Rect clip)
{
    RectPrim p;
    memset(&p, 0, sizeof(RectPrim));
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
    f32 bt = borderTop > 0.0f ? borderTop : 0.0f;
    f32 br = borderRight > 0.0f ? borderRight : 0.0f;
    f32 bb = borderBottom > 0.0f ? borderBottom : 0.0f;
    f32 bl = borderLeft > 0.0f ? borderLeft : 0.0f;
    f32 maxB = bt > br ? bt : br;
    if (bb > maxB)
        maxB = bb;
    if (bl > maxB)
        maxB = bl;
    p.borderWidth = maxB;
    p.borderTop = bt;
    p.borderRight = br;
    p.borderBottom = bb;
    p.borderLeft = bl;
    p.flags = RECT_PRIM_NONE;
    if (h) {
        p.flags |= RECT_PRIM_MATRIX;
        for (u32 i = 0u; i < 9u; i++)
            p.h[i] = h[i];
    }
    if (grad) {
        Gradient g = *grad;
        if (g.kind != GRADIENT_NONE && g.stopCount > 0u) {
            p.flags |= RECT_PRIM_GRADIENT;
            p.gradType = (u32) g.kind;
            p.gradStopCount = g.stopCount > 4u ? 4u : g.stopCount;
            for (u32 i = 0u; i < p.gradStopCount; i++) {
                p.gradColors[i] = g.colors[i];
                p.gradPositions[i] = g.positions[i];
            }
            p.gradAngleRad = g.angleRad;
            p.gradCenterX = g.centerX;
            p.gradCenterY = g.centerY;
            p.gradRadius = g.radius;
        }
    }

    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushShadowMatrix(RectBatch batch, Rect bounds, CornerRadius radius,
                                u32 shadowRGBA, f32 blurRadius,
                                const f32 h[9], Rect clip)
{
    RectPrim p;
    memset(&p, 0, sizeof(RectPrim));
    p.x = bounds.x;
    p.y = bounds.y;
    p.width = bounds.width;
    p.height = bounds.height;
    p.radiusTL = radius.topLeft;
    p.radiusTR = radius.topRight;
    p.radiusBR = radius.bottomRight;
    p.radiusBL = radius.bottomLeft;
    p.fillRGBA = shadowRGBA;
    p.shadowBlur = blurRadius;
    p.flags = RECT_PRIM_SHADOW;
    if (h) {
        p.flags |= RECT_PRIM_MATRIX;
        for (u32 i = 0u; i < 9u; i++)
            p.h[i] = h[i];
    }

    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushRectTransform(RectBatch batch, Rect bounds, CornerRadius radius,
                                 u32 fillRGBA, u32 borderRGBA,
                                 f32 borderTop, f32 borderRight,
                                 f32 borderBottom, f32 borderLeft,
                                 f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                 f32 perspective, f32 pivotX, f32 pivotY, Rect clip) {
    RectPrim p;
    memset(&p, 0, sizeof(RectPrim));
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
    f32 bt = borderTop > 0.0f ? borderTop : 0.0f;
    f32 br = borderRight > 0.0f ? borderRight : 0.0f;
    f32 bb = borderBottom > 0.0f ? borderBottom : 0.0f;
    f32 bl = borderLeft > 0.0f ? borderLeft : 0.0f;
    f32 maxB = bt > br ? bt : br;
    if (bb > maxB)
        maxB = bb;
    if (bl > maxB)
        maxB = bl;
    p.borderWidth = maxB;
    p.borderTop = bt;
    p.borderRight = br;
    p.borderBottom = bb;
    p.borderLeft = bl;
    p.shadowBlur = 0.0f;
    p.flags = RECT_PRIM_NONE;
    p.rotationRad = rotZRad;
    p.pivotX = pivotX;
    p.pivotY = pivotY;
    p.rotXRad = rotXRad;
    p.rotYRad = rotYRad;
    p.perspective = perspective;
    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushRectBorderEdges(RectBatch batch, Rect bounds, CornerRadius radius,
                                   u32 fillRGBA, u32 borderRGBA,
                                   f32 borderTop, f32 borderRight,
                                   f32 borderBottom, f32 borderLeft,
                                   f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip) {
    return RectBatch_pushRectTransform(batch, bounds, radius, fillRGBA, borderRGBA,
                                       borderTop, borderRight, borderBottom, borderLeft,
                                       0.0f, 0.0f, rotationRad, 0.0f, pivotX, pivotY, clip);
}

bool RectBatch_pushRectRotated(RectBatch batch, Rect bounds, CornerRadius radius,
                               u32 fillRGBA, u32 borderRGBA, f32 borderWidth,
                               f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip) {
    return RectBatch_pushRectBorderEdges(batch, bounds, radius, fillRGBA, borderRGBA,
                                         borderWidth, borderWidth, borderWidth, borderWidth,
                                         rotationRad, pivotX, pivotY, clip);
}

bool RectBatch_pushRect(RectBatch batch, Rect bounds, CornerRadius radius,
                        u32 fillRGBA, u32 borderRGBA, f32 borderWidth, Rect clip) {
    return RectBatch_pushRectRotated(batch, bounds, radius, fillRGBA, borderRGBA,
                                     borderWidth, 0.0f, 0.0f, 0.0f, clip);
}

bool RectBatch_pushShadowTransform(RectBatch batch, Rect bounds, CornerRadius radius,
                                   u32 shadowRGBA, f32 blurRadius,
                                   f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                   f32 perspective, f32 pivotX, f32 pivotY, Rect clip) {
    RectPrim p;
    memset(&p, 0, sizeof(RectPrim));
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
    p.rotationRad = rotZRad;
    p.pivotX = pivotX;
    p.pivotY = pivotY;
    p.rotXRad = rotXRad;
    p.rotYRad = rotYRad;
    p.perspective = perspective;
    return RectBatch_push(batch, rectWithClip(p, clip));
}

bool RectBatch_pushShadowRotated(RectBatch batch, Rect bounds, CornerRadius radius,
                                 u32 shadowRGBA, f32 blurRadius,
                                 f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip) {
    return RectBatch_pushShadowTransform(batch, bounds, radius, shadowRGBA, blurRadius,
                                         0.0f, 0.0f, rotationRad, 0.0f, pivotX, pivotY, clip);
}

bool RectBatch_pushShadow(RectBatch batch, Rect bounds, CornerRadius radius,
                          u32 shadowRGBA, f32 blurRadius, Rect clip) {
    return RectBatch_pushShadowRotated(batch, bounds, radius, shadowRGBA, blurRadius,
                                       0.0f, 0.0f, 0.0f, clip);
}

bool RectBatch_pushCircle(RectBatch batch, f32 cx, f32 cy, f32 radius,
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

static bool rectInvertH3(const f32 h[9], f32 inv[9])
{
    f32 c00 = h[4] * h[8] - h[5] * h[7];
    f32 c01 = h[5] * h[6] - h[3] * h[8];
    f32 c02 = h[3] * h[7] - h[4] * h[6];
    f32 det = h[0] * c00 + h[1] * c01 + h[2] * c02;
    if (fabsf(det) < 1e-7f)
        return false;

    f32 invDet = 1.0f / det;
    inv[0] = c00 * invDet;
    inv[1] = (h[2] * h[7] - h[1] * h[8]) * invDet;
    inv[2] = (h[1] * h[5] - h[2] * h[4]) * invDet;
    inv[3] = c01 * invDet;
    inv[4] = (h[0] * h[8] - h[2] * h[6]) * invDet;
    inv[5] = (h[2] * h[3] - h[0] * h[5]) * invDet;
    inv[6] = c02 * invDet;
    inv[7] = (h[1] * h[6] - h[0] * h[7]) * invDet;
    inv[8] = (h[0] * h[4] - h[1] * h[3]) * invDet;

    return true;
}

static fn rectBlendGradient(f32 acc[4], RectPrim r, f32 u, f32 v, f32 coverage)
{
    u32 n = r.gradStopCount;
    if (n == 0u)
        return;

    if (n > 4u)
        n = 4u;

    if (n == 1u) {
        rectBlendColor(acc, r.gradColors[0], coverage);
        return;
    }

    f32 t = 0.0f;
    if (r.gradType == 1u) {
        f32 ca = cosf(r.gradAngleRad);
        f32 sa = sinf(r.gradAngleRad);
        t = (u - 0.5f) * ca + (v - 0.5f) * sa + 0.5f;
    } else if (r.gradType == 2u) {
        f32 rad = r.gradRadius > 1e-4f ? r.gradRadius : 0.5f;
        f32 dx = u - r.gradCenterX;
        f32 dy = v - r.gradCenterY;
        t = sqrtf(dx * dx + dy * dy) / rad;
    } else if (r.gradType == 3u) {
        f32 dx = u - r.gradCenterX;
        f32 dy = v - r.gradCenterY;
        f32 a = atan2f(dy, dx) - r.gradAngleRad;
        f32 twoPi = 6.283185307f;
        t = fmodf(a, twoPi) / twoPi;
        if (t < 0.0f)
            t += 1.0f;
    }
    t = rectClamp(t, 0.0f, 1.0f);

    u32 c0 = r.gradColors[0];
    u32 c1 = r.gradColors[n - 1u];
    f32 f = 0.0f;
    if (t <= r.gradPositions[0]) {
        rectBlendColor(acc, c0, coverage);
        return;
    }
    bool found = false;
    for (u32 i = 1u; i < n; i++) {
        if (t <= r.gradPositions[i]) {
            f32 span = r.gradPositions[i] - r.gradPositions[i - 1u];
            if (span < 1e-5f)
                span = 1e-5f;
            f = rectClamp((t - r.gradPositions[i - 1u]) / span, 0.0f, 1.0f);
            c0 = r.gradColors[i - 1u];
            c1 = r.gradColors[i];
            found = true;
            break;
        }
    }
    if (!found) {
        rectBlendColor(acc, c1, coverage);
        return;
    }

    f32 a0 = (f32) (c0 & 0xFFu) / 255.0f;
    f32 r0 = rectSrgbToLinear((f32) ((c0 >> 24) & 0xFFu) / 255.0f) * a0;
    f32 g0 = rectSrgbToLinear((f32) ((c0 >> 16) & 0xFFu) / 255.0f) * a0;
    f32 b0 = rectSrgbToLinear((f32) ((c0 >> 8) & 0xFFu) / 255.0f) * a0;

    f32 a1 = (f32) (c1 & 0xFFu) / 255.0f;
    f32 r1 = rectSrgbToLinear((f32) ((c1 >> 24) & 0xFFu) / 255.0f) * a1;
    f32 g1 = rectSrgbToLinear((f32) ((c1 >> 16) & 0xFFu) / 255.0f) * a1;
    f32 b1 = rectSrgbToLinear((f32) ((c1 >> 8) & 0xFFu) / 255.0f) * a1;

    f32 sr = (r0 + (r1 - r0) * f) * coverage;
    f32 sg = (g0 + (g1 - g0) * f) * coverage;
    f32 sb = (b0 + (b1 - b0) * f) * coverage;
    f32 sa = (a0 + (a1 - a0) * f) * coverage;
    if (sa <= 0.0f)
        return;

    f32 invA = 1.0f - sa;
    acc[0] = sr + acc[0] * invA;
    acc[1] = sg + acc[1] * invA;
    acc[2] = sb + acc[2] * invA;
    acc[3] = sa + acc[3] * invA;
}

static fn rectExpandBounds(f32 x, f32 y, bool *hasAny,
                           f32 *minX, f32 *minY, f32 *maxX, f32 *maxY)
{
    if (!(*hasAny)) {
        *minX = x;
        *maxX = x;
        *minY = y;
        *maxY = y;
        *hasAny = true;
        return;
    }
    if (x < *minX)
        *minX = x;
    if (x > *maxX)
        *maxX = x;
    if (y < *minY)
        *minY = y;
    if (y > *maxY)
        *maxY = y;
}

private bool rectSwRenderPass(ImagePool pool, const Image *target,
                              const RectPrim *prims, u32 count)
{
    const GraphicsImage *gi = Image_asGraphicsConst(target);
    if (!gi)
        return false;

    u8 *dst = (u8*) ImageMemory_map(pool, GraphicsImage_data(gi));
    if (!dst)
        return false;

    u32 w = Image_width(target);
    u32 h = Image_height(target);
    u32 stride = Image_strideBytes(target);

    for (u32 i = 0u; i < count; i++) {
        RectPrim r = prims[i];
        if (r.width <= 0.0f || r.height <= 0.0f)
            continue;

        bool isShadow = (r.flags & RECT_PRIM_SHADOW) != 0u;
        bool hasMatrix = (r.flags & RECT_PRIM_MATRIX) != 0u;
        bool hasRot3d = !hasMatrix && (fabsf(r.rotXRad) > 1e-5f || fabsf(r.rotYRad) > 1e-5f);
        bool hasRot2d = !hasMatrix && !hasRot3d && fabsf(r.rotationRad) > 1e-5f;

        f32 invH[9];
        f32 r00 = 1.0f;
        f32 r01 = 0.0f;
        f32 r02 = 0.0f;
        f32 r10 = 0.0f;
        f32 r11 = 1.0f;
        f32 r12 = 0.0f;
        f32 r20 = 0.0f;
        f32 r21 = 0.0f;
        f32 r22 = 1.0f;
        f32 perspD = 900.0f;
        f32 cosNeg = 1.0f;
        f32 sinNeg = 0.0f;

        if (hasMatrix) {
            if (!rectInvertH3(r.h, invH))
                continue;
        } else if (hasRot3d) {
            f32 cx = cosf(r.rotXRad);
            f32 sx = sinf(r.rotXRad);
            f32 cy = cosf(r.rotYRad);
            f32 sy = sinf(r.rotYRad);
            f32 cz = cosf(r.rotationRad);
            f32 sz = sinf(r.rotationRad);
            r00 = cy * cz;
            r01 = sx * sy * cz - cx * sz;
            r02 = cx * sy * cz + sx * sz;
            r10 = cy * sz;
            r11 = sx * sy * sz + cx * cz;
            r12 = cx * sy * sz - sx * cz;
            r20 = -sy;
            r21 = sx * cy;
            r22 = cx * cy;
            perspD = r.perspective > 1.0f ? r.perspective : 900.0f;
        } else if (hasRot2d) {
            cosNeg = cosf(-r.rotationRad);
            sinNeg = sinf(-r.rotationRad);
        }

        f32 pad = isShadow
            ? (r.shadowBlur * 2.5f > 2.0f ? r.shadowBlur * 2.5f : 2.0f)
            : 1.5f;

        f32 bx0 = 0.0f;
        f32 by0 = 0.0f;
        f32 bx1 = (f32) w;
        f32 by1 = (f32) h;

        if (!hasMatrix && !hasRot3d && !hasRot2d) {
            bx0 = r.x - pad;
            by0 = r.y - pad;
            bx1 = r.x + r.width + pad;
            by1 = r.y + r.height + pad;
        } else if (hasMatrix) {
            f32 xs[4] = { r.x - pad, r.x + r.width + pad, r.x + r.width + pad, r.x - pad };
            f32 ys[4] = { r.y - pad, r.y - pad, r.y + r.height + pad, r.y + r.height + pad };
            bool allPos = true;
            bool anyPt = false;
            f32 mnX = 0.0f;
            f32 mnY = 0.0f;
            f32 mxX = 0.0f;
            f32 mxY = 0.0f;
            for (u32 c = 0u; c < 4u; c++) {
                f32 hw = r.h[6] * xs[c] + r.h[7] * ys[c] + r.h[8];
                if (hw <= 1e-4f) {
                    allPos = false;
                    break;
                }
                f32 hx = (r.h[0] * xs[c] + r.h[1] * ys[c] + r.h[2]) / hw;
                f32 hy = (r.h[3] * xs[c] + r.h[4] * ys[c] + r.h[5]) / hw;
                rectExpandBounds(hx, hy, &anyPt, &mnX, &mnY, &mxX, &mxY);
            }
            if (allPos && anyPt) {
                bx0 = mnX - 1.0f;
                by0 = mnY - 1.0f;
                bx1 = mxX + 1.0f;
                by1 = mxY + 1.0f;
            }
        } else if (hasRot2d) {
            f32 cf = cosf(r.rotationRad);
            f32 sf = sinf(r.rotationRad);
            f32 xs[4] = { r.x - pad, r.x + r.width + pad, r.x + r.width + pad, r.x - pad };
            f32 ys[4] = { r.y - pad, r.y - pad, r.y + r.height + pad, r.y + r.height + pad };
            bool anyPt = false;
            f32 mnX = 0.0f;
            f32 mnY = 0.0f;
            f32 mxX = 0.0f;
            f32 mxY = 0.0f;
            for (u32 c = 0u; c < 4u; c++) {
                f32 dx = xs[c] - r.pivotX;
                f32 dy = ys[c] - r.pivotY;
                f32 rx = r.pivotX + dx * cf - dy * sf;
                f32 ry = r.pivotY + dx * sf + dy * cf;
                rectExpandBounds(rx, ry, &anyPt, &mnX, &mnY, &mxX, &mxY);
            }
            if (anyPt) {
                bx0 = mnX - 1.0f;
                by0 = mnY - 1.0f;
                bx1 = mxX + 1.0f;
                by1 = mxY + 1.0f;
            }
        }

        bool hasClip = (r.clipX1 > r.clipX0 && r.clipY1 > r.clipY0);
        if (hasClip) {
            if (r.clipX0 > bx0)
                bx0 = r.clipX0;
            if (r.clipY0 > by0)
                by0 = r.clipY0;
            if (r.clipX1 < bx1)
                bx1 = r.clipX1;
            if (r.clipY1 < by1)
                by1 = r.clipY1;
        }

        if (bx0 < 0.0f)
            bx0 = 0.0f;
        if (by0 < 0.0f)
            by0 = 0.0f;
        if (bx1 > (f32) w)
            bx1 = (f32) w;
        if (by1 > (f32) h)
            by1 = (f32) h;
        if (bx1 <= bx0 || by1 <= by0)
            continue;

        u32 x0 = (u32) floorf(bx0);
        u32 y0 = (u32) floorf(by0);
        u32 x1 = (u32) ceilf(bx1);
        u32 y1 = (u32) ceilf(by1);
        if (x1 > w)
            x1 = w;
        if (y1 > h)
            y1 = h;

        f32 hx = r.width * 0.5f;
        f32 hy = r.height * 0.5f;
        f32 cxRect = r.x + hx;
        f32 cyRect = r.y + hy;

        f32 bt = r.borderTop;
        f32 br = r.borderRight;
        f32 bb = r.borderBottom;
        f32 bl = r.borderLeft;
        if (bt <= 0.0f && br <= 0.0f && bb <= 0.0f && bl <= 0.0f && r.borderWidth > 0.0f) {
            bt = r.borderWidth;
            br = r.borderWidth;
            bb = r.borderWidth;
            bl = r.borderWidth;
        }
        bool anyBorder = (bt > 0.0f || br > 0.0f || bb > 0.0f || bl > 0.0f) && ((r.borderRGBA & 0xFFu) != 0u);
        bool hasGrad = ((r.flags & RECT_PRIM_GRADIENT) != 0u) && r.gradType != 0u && r.gradStopCount > 0u;
        bool hasSolidFill = !hasGrad && ((r.fillRGBA & 0xFFu) != 0u);
        bool fillOpaque = hasSolidFill && ((r.fillRGBA & 0xFFu) == 0xFFu);
        u8 fillR = (u8) ((r.fillRGBA >> 24) & 0xFFu);
        u8 fillG = (u8) ((r.fillRGBA >> 16) & 0xFFu);
        u8 fillB = (u8) ((r.fillRGBA >> 8) & 0xFFu);
        f32 sigma = r.shadowBlur * 0.5f > 0.5f ? r.shadowBlur * 0.5f : 0.5f;
        f32 invTwoSigmaSq = 1.0f / (2.0f * sigma * sigma);
        f32 invW = 1.0f / (r.width > 1e-4f ? r.width : 1e-4f);
        f32 invHRect = 1.0f / (r.height > 1e-4f ? r.height : 1e-4f);

        for (u32 y = y0; y < y1; y++) {
            f32 py = (f32) y + 0.5f;
            if (hasClip && (py < r.clipY0 || py > r.clipY1))
                continue;

            bytes rowOff = (bytes) y * (bytes) stride;
            for (u32 x = x0; x < x1; x++) {
                f32 px = (f32) x + 0.5f;
                if (hasClip && (px < r.clipX0 || px > r.clipX1))
                    continue;

                f32 clipCov = 1.0f;
                if ((r.flags & (RECT_PRIM_CLIP_ROUNDED | RECT_PRIM_CLIP_MATRIX)) != 0u &&
                    r.clipLocalW > 0.0f && r.clipLocalH > 0.0f) {
                    f32 clx = px;
                    f32 cly = py;
                    if ((r.flags & RECT_PRIM_CLIP_MATRIX) != 0u) {
                        f32 chw = r.clipInvH[6] * px + r.clipInvH[7] * py + r.clipInvH[8];
                        if (fabsf(chw) < 1e-5f)
                            continue;
                        clx = (r.clipInvH[0] * px + r.clipInvH[1] * py + r.clipInvH[2]) / chw;
                        cly = (r.clipInvH[3] * px + r.clipInvH[4] * py + r.clipInvH[5]) / chw;
                    }
                    f32 chx = r.clipLocalW * 0.5f;
                    f32 chy = r.clipLocalH * 0.5f;
                    f32 cdist = rectSdRoundedBox(clx - (r.clipLocalX + chx), cly - (r.clipLocalY + chy),
                                                 chx, chy,
                                                 r.clipRadiusTL, r.clipRadiusTR,
                                                 r.clipRadiusBR, r.clipRadiusBL);
                    clipCov = rectClamp(0.5f - cdist, 0.0f, 1.0f);
                    if (clipCov <= 1e-4f)
                        continue;
                }

                f32 lx = px;
                f32 ly = py;
                if (hasMatrix) {
                    f32 hxP = invH[0] * px + invH[1] * py + invH[2];
                    f32 hyP = invH[3] * px + invH[4] * py + invH[5];
                    f32 hwP = invH[6] * px + invH[7] * py + invH[8];
                    if (fabsf(hwP) < 1e-5f)
                        continue;
                    lx = hxP / hwP;
                    ly = hyP / hwP;
                } else if (hasRot3d) {
                    f32 u = px - r.pivotX;
                    f32 v = py - r.pivotY;
                    f32 denom = r22 * perspD - r02 * u - r12 * v;
                    if (fabsf(denom) < 1e-4f)
                        continue;
                    f32 t = (r22 * perspD) / denom;
                    if (t <= 0.0f)
                        continue;
                    f32 wx = t * u;
                    f32 wy = t * v;
                    f32 wz = perspD * (1.0f - t);
                    lx = r.pivotX + r00 * wx + r10 * wy + r20 * wz;
                    ly = r.pivotY + r01 * wx + r11 * wy + r21 * wz;
                } else if (hasRot2d) {
                    f32 dx = px - r.pivotX;
                    f32 dy = py - r.pivotY;
                    lx = r.pivotX + dx * cosNeg - dy * sinNeg;
                    ly = r.pivotY + dx * sinNeg + dy * cosNeg;
                }

                if (lx < r.x - pad || lx > r.x + r.width + pad ||
                    ly < r.y - pad || ly > r.y + r.height + pad) {
                    continue;
                }

                f32 dist = rectSdRoundedBox(lx - cxRect, ly - cyRect, hx, hy,
                                            r.radiusTL, r.radiusTR, r.radiusBR, r.radiusBL);
                bytes off = rowOff + (bytes) x * 4u;

                if (isShadow) {
                    f32 cov = (dist <= 0.0f ? 1.0f : expf(-(dist * dist) * invTwoSigmaSq)) * clipCov;
                    if (cov <= 1e-4f)
                        continue;
                    f32 da = (f32) dst[off + 3u] / 255.0f;
                    f32 acc[4] = {
                        rectSrgbToLinear((f32) dst[off + 0u] / 255.0f) * da,
                        rectSrgbToLinear((f32) dst[off + 1u] / 255.0f) * da,
                        rectSrgbToLinear((f32) dst[off + 2u] / 255.0f) * da,
                        da,
                    };
                    rectBlendColor(acc, r.fillRGBA, cov);
                    f32 a = rectClamp(acc[3], 0.0f, 1.0f);
                    f32 invA = a > 1e-6f ? 1.0f / a : 0.0f;
                    dst[off + 0u] = rectFloatToU8(rectLinearToSrgb(acc[0] * invA));
                    dst[off + 1u] = rectFloatToU8(rectLinearToSrgb(acc[1] * invA));
                    dst[off + 2u] = rectFloatToU8(rectLinearToSrgb(acc[2] * invA));
                    dst[off + 3u] = rectFloatToU8(a);
                    continue;
                }

                f32 outerCov = rectClamp(0.5f - dist, 0.0f, 1.0f) * clipCov;
                if (outerCov <= 0.0f)
                    continue;

                if (!anyBorder && fillOpaque && outerCov >= 1.0f) {
                    dst[off + 0u] = fillR;
                    dst[off + 1u] = fillG;
                    dst[off + 2u] = fillB;
                    dst[off + 3u] = 255u;
                    continue;
                }

                f32 da = (f32) dst[off + 3u] / 255.0f;
                f32 acc[4] = {
                    rectSrgbToLinear((f32) dst[off + 0u] / 255.0f) * da,
                    rectSrgbToLinear((f32) dst[off + 1u] / 255.0f) * da,
                    rectSrgbToLinear((f32) dst[off + 2u] / 255.0f) * da,
                    da,
                };

                if (anyBorder) {
                    f32 iw = r.width - bl - br;
                    f32 ih = r.height - bt - bb;
                    f32 innerCov = 0.0f;
                    if (iw > 0.0f && ih > 0.0f) {
                        f32 ihx = iw * 0.5f;
                        f32 ihy = ih * 0.5f;
                        f32 icx = r.x + bl + ihx;
                        f32 icy = r.y + bt + ihy;
                        f32 rtl = r.radiusTL - (bl > bt ? bl : bt);
                        f32 rtr = r.radiusTR - (br > bt ? br : bt);
                        f32 rbr = r.radiusBR - (br > bb ? br : bb);
                        f32 rbl = r.radiusBL - (bl > bb ? bl : bb);
                        f32 innerDist = rectSdRoundedBox(lx - icx, ly - icy, ihx, ihy,
                                                         rtl > 0.0f ? rtl : 0.0f,
                                                         rtr > 0.0f ? rtr : 0.0f,
                                                         rbr > 0.0f ? rbr : 0.0f,
                                                         rbl > 0.0f ? rbl : 0.0f);
                        innerCov = rectClamp(0.5f - innerDist, 0.0f, 1.0f);
                    }
                    f32 borderCov = rectClamp(outerCov - innerCov, 0.0f, 1.0f);
                    if (hasGrad)
                        rectBlendGradient(acc, r, (lx - r.x) * invW, (ly - r.y) * invHRect, outerCov);
                    else if (hasSolidFill)
                        rectBlendColor(acc, r.fillRGBA, outerCov);
                    if (borderCov > 0.0f)
                        rectBlendColor(acc, r.borderRGBA, borderCov);
                } else if (hasGrad) {
                    rectBlendGradient(acc, r, (lx - r.x) * invW, (ly - r.y) * invHRect, outerCov);
                } else if (hasSolidFill) {
                    rectBlendColor(acc, r.fillRGBA, outerCov);
                }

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

private any s_cachedGraphicsPtr = nullptr;
private u32 s_cachedRectShader = 0u;

/**
 * Returns true when the active Graphics driver is the CPU software-uma fallback.
 * @param g active Graphics context
 * @return true if driver name starts with "soft", false on GPU drivers
 */
private bool rectIsSoftwareDriver(Graphics g)
{
    string name = Graphics_driverName(g);
    return name != nullptr && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

/**
 * Registers the collage_rect.metal hardware render pipeline once per Graphics
 * context and returns the cached shader ID on all subsequent frames.
 * @param g active Graphics context
 * @return non-zero render shader ID on success, or 0 on registration failure
 */
private u32 rectEnsureShader(Graphics g)
{
    if (s_cachedGraphicsPtr == g.pointer && s_cachedRectShader != 0u)
        return s_cachedRectShader;

    private string paths[4] = {
        "vex/graphvex/compositor/shader/msl/collage_rect.metal",
        "worktree/vex/graphvex/compositor/shader/msl/collage_rect.metal",
        "shader/msl/collage_rect.metal",
        "/Users/vexgraph/~v/worktree/vex/graphvex/compositor/shader/msl/collage_rect.metal"
    };
    u32 id = 0u;
    for (u32 i = 0u; i < 4u && id == 0u; i++)
        id = Graphics_registerRender(g, paths[i], "collage_rect_vert:collage_rect_frag");

    if (id != 0u) {
        s_cachedGraphicsPtr = g.pointer;
        s_cachedRectShader = id;
    }
    return id;
}

/**
 * Renders all queued RectPrim instances into target in painter order.
 * On Metal this uploads the primitive array once and issues a single instanced
 * GPU quad draw via collage_rect.metal (shader cached once per Graphics context);
 * on software-uma it falls back to rectSwRenderPass.
 * @param batch  queued RectBatch to render
 * @param g      active Graphics context
 * @param arena  per-frame ImageArena for primitive and uniform uploads
 * @param target destination RGBA8 GraphicsImage
 * @return true on success, false on validation, upload, or draw failure
 */
bool RectBatch_render(RectBatch batch, Graphics g, CompositorArena arena,
                      Image *target)
{
    if (!batch.pointer || batch.pointer == FREED ||
        !g.pointer || g.pointer == FREED ||
        !arena.pointer || arena.pointer == FREED ||
        !Image_isValid(target)) {
        return false;
    }

    u32 count = RectBatch_countField(batch);
    if (count == 0u)
        return true;

    ImagePool arenaPool = ImageArena_pool(arena);
    if (rectIsSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;

        ImagePool tPool = ImageMemory_contains(arenaPool, GraphicsImage_data(Image_asGraphicsConst(target)), 1u)
            ? arenaPool
            : Graphics_pool(g);
        return rectSwRenderPass(tPool, target, RectBatch_items(batch), count);
    }

    u32 shaderId = rectEnsureShader(g);
    if (shaderId == 0u)
        return false;

    (discard) Graphics_attachPool(g, arenaPool);

    bytes primBytes = (bytes) count * sizeof(RectPrim);
    vpointer primAddr = ImageArena_alloc(arena, primBytes, 32u);
    if (primAddr == 0u || !ImageMemory_write(arenaPool, primAddr, RectBatch_items(batch), primBytes))
        return false;

    CollageRectPassUniform u;
    memset(&u, 0, sizeof(CollageRectPassUniform));
    u.dstWidth = Image_width(target);
    u.dstHeight = Image_height(target);
    u.dstStrideBytes = Image_strideBytes(target);
    u.rectCount = count;

    vpointer uAddr = ImageArena_alloc(arena, sizeof u, 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof u))
        return false;

    Graphics_setTarget(g, target);
    return Graphics_draw(g, shaderId, primAddr, 0u, count, uAddr, sizeof u);
}
