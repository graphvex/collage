/** rect/rect.c, Rect, RectI and native pixel mapping. */

#include "vex.h"
#include "rect/rect.h"
#include <string.h>

;;DEFINITION
/**
 * Floating-point Rect, integer RectI, and PixelMapping scale conversion
 * primitives for compositor layout, clipping, and native pixel quantization.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASSES: Rect, RectI, PixelMapping (compositor/rect/rect.c)
 * ============================================================================
 * Core 2D rectangle math and backing-scale pixel mapping helpers.
 *
 * FUNCTION REGISTRY:
 *   - Rect_0 / Rect_4 / contains / union / intersect / expand
 *   - RectI_0 / RectI_4 / expand / union
 *   - PixelMapping_1 / backingScaleFactor / toNativeRectI
 * ============================================================================
 */

Rect Rect_4(f32 x, f32 y, f32 width, f32 height) {
    if (width < 0.0f)
        width = 0.0f;
    if (height < 0.0f)
        height = 0.0f;
    return (Rect){ .x = x, .y = y, .width = width, .height = height, ._pad = { 0 } };
}

Rect Rect_0() {
    return Rect_4(0.0f, 0.0f, 0.0f, 0.0f);
}

bool Rect_contains(Rect self, f32 px, f32 py) {
    return px >= self.x && px < (self.x + self.width) &&
           py >= self.y && py < (self.y + self.height);
}

Rect Rect_union(Rect a, Rect b) {
    if (a.width <= 0.0f || a.height <= 0.0f)
        return b;
    if (b.width <= 0.0f || b.height <= 0.0f)
        return a;
    f32 x0 = (a.x < b.x) ? a.x : b.x;
    f32 y0 = (a.y < b.y) ? a.y : b.y;
    f32 ax1 = a.x + a.width,  bx1 = b.x + b.width;
    f32 ay1 = a.y + a.height, by1 = b.y + b.height;
    f32 x1 = (ax1 > bx1) ? ax1 : bx1;
    f32 y1 = (ay1 > by1) ? ay1 : by1;
    return Rect_4(x0, y0, x1 - x0, y1 - y0);
}

Rect Rect_intersect(Rect a, Rect b) {
    f32 x0 = (a.x > b.x) ? a.x : b.x;
    f32 y0 = (a.y > b.y) ? a.y : b.y;
    f32 ax1 = a.x + a.width,  bx1 = b.x + b.width;
    f32 ay1 = a.y + a.height, by1 = b.y + b.height;
    f32 x1 = (ax1 < bx1) ? ax1 : bx1;
    f32 y1 = (ay1 < by1) ? ay1 : by1;
    if (x1 <= x0 || y1 <= y0)
        return Rect_0();
    return Rect_4(x0, y0, x1 - x0, y1 - y0);
}

Rect Rect_expand(Rect self, f32 halo) {
    if (halo < 0.0f)
        halo = 0.0f;
    return Rect_4(self.x - halo, self.y - halo,
                  self.width + 2.0f * halo, self.height + 2.0f * halo);
}

RectI RectI_4(i32 x, i32 y, i32 width, i32 height) {
    if (width < 0)
        width = 0;
    if (height < 0)
        height = 0;
    return (RectI){ .x = x, .y = y, .width = width, .height = height, ._pad = { 0 } };
}

RectI RectI_0() {
    return RectI_4(0, 0, 0, 0);
}

RectI RectI_expand(RectI self, i32 radius) {
    if (radius < 0)
        radius = 0;
    return RectI_4(self.x - radius, self.y - radius,
                   self.width + 2 * radius, self.height + 2 * radius);
}

RectI RectI_union(RectI a, RectI b) {
    if (a.width <= 0 || a.height <= 0)
        return b;
    if (b.width <= 0 || b.height <= 0)
        return a;
    i32 x0 = (a.x < b.x) ? a.x : b.x;
    i32 y0 = (a.y < b.y) ? a.y : b.y;
    i32 ax1 = a.x + a.width,  bx1 = b.x + b.width;
    i32 ay1 = a.y + a.height, by1 = b.y + b.height;
    i32 x1 = (ax1 > bx1) ? ax1 : bx1;
    i32 y1 = (ay1 > by1) ? ay1 : by1;
    return RectI_4(x0, y0, x1 - x0, y1 - y0);
}

;;CONSTRUCTOR
/**
 * Constructs a CornerRadius with explicit per-corner radii.
 * @param topLeft     top-left radius
 * @param topRight    top-right radius
 * @param bottomRight bottom-right radius
 * @param bottomLeft  bottom-left radius
 * @return initialized CornerRadius
 */
CornerRadius CornerRadius_4(f32 topLeft, f32 topRight, f32 bottomRight, f32 bottomLeft)
{
    CornerRadius cr;
    cr.topLeft = topLeft < 0.0f ? 0.0f : topLeft;
    cr.topRight = topRight < 0.0f ? 0.0f : topRight;
    cr.bottomRight = bottomRight < 0.0f ? 0.0f : bottomRight;
    cr.bottomLeft = bottomLeft < 0.0f ? 0.0f : bottomLeft;
    cr._pad[0] = 0u;
    cr._pad[1] = 0u;
    cr._pad[2] = 0u;
    cr._pad[3] = 0u;
    return cr;
}

;;CONSTRUCTOR
/**
 * Constructs a uniform CornerRadius with all four corners set to radius.
 * @param radius uniform corner radius
 * @return initialized CornerRadius
 */
CornerRadius CornerRadius_1(f32 radius)
{
    return CornerRadius_4(radius, radius, radius, radius);
}

;;CONSTRUCTOR
/**
 * Constructs a zero CornerRadius.
 * @return zeroed CornerRadius
 */
CornerRadius CornerRadius_0()
{
    return CornerRadius_4(0.0f, 0.0f, 0.0f, 0.0f);
}

PixelMapping PixelMapping_1(f32 backingScaleFactor) {
    if (backingScaleFactor <= 0.0f)
        backingScaleFactor = 1.0f;
    return (PixelMapping){ .backingScaleFactor = backingScaleFactor, ._pad = { 0 } };
}

;;GETTER
f32 PixelMapping_backingScaleFactor(const PixelMapping *self) {
    return self ? (*self).backingScaleFactor : 1.0f;
}

RectI PixelMapping_toNativeRectI(const PixelMapping *self, Rect logicalRect) {
    f32 scale = PixelMapping_backingScaleFactor(self);
    i32 x0 = (i32) floorf(logicalRect.x * scale);
    i32 y0 = (i32) floorf(logicalRect.y * scale);
    i32 x1 = (i32) ceilf((logicalRect.x + logicalRect.width) * scale);
    i32 y1 = (i32) ceilf((logicalRect.y + logicalRect.height) * scale);
    return RectI_4(x0, y0, x1 - x0, y1 - y0);
}

CollageClip CollageClip_0()
{
    CollageClip c;
    memset(&c, 0, sizeof(CollageClip));
    return c;
}

CollageClip CollageClip_rect(Rect bounds)
{
    CollageClip c = CollageClip_0();
    if (bounds.width <= 0.0f || bounds.height <= 0.0f)
        return c;

    c.bounds = bounds;
    c.flags = COLLAGE_CLIP_ACTIVE;
    return c;
}

CollageClip CollageClip_rounded(Rect bounds, CornerRadius radius)
{
    CollageClip c = CollageClip_rect(bounds);
    if ((c.flags & COLLAGE_CLIP_ACTIVE) == 0u)
        return c;

    c.radius = radius;
    if (radius.topLeft > 0.0f || radius.topRight > 0.0f ||
        radius.bottomRight > 0.0f || radius.bottomLeft > 0.0f) {
        c.flags |= COLLAGE_CLIP_ROUNDED;
    }
    return c;
}

CollageClip CollageClip_oriented(Rect bounds, CornerRadius radius, const f32 invH[9])
{
    CollageClip c = CollageClip_rounded(bounds, radius);
    if ((c.flags & COLLAGE_CLIP_ACTIVE) == 0u || !invH)
        return c;

    for (u32 i = 0u; i < 9u; i++)
        c.invH[i] = invH[i];

    c.flags |= COLLAGE_CLIP_MATRIX;
    return c;
}
