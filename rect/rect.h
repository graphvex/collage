#ifndef COLLAGE_RECT_H
#define COLLAGE_RECT_H

/** rect/rect.h, Rect, RectI, CornerRadius and PixelMapping (Rect-First Law). */

#include "vex.h"

;;CLASSNAME("Rect")

typedef struct Rect {
    f32 x;
    f32 y;
    f32 width;
    f32 height;
    u32 _pad[4];
} Rect;

_Static_assert(sizeof(Rect) == 32, "Rect obeys 32-byte floor");

Rect Rect_0();
Rect Rect_4(f32 x, f32 y, f32 width, f32 height);
#define Rect(...) CONSTRUCTOR_DISPATCH(Rect, __VA_ARGS__)

bool Rect_contains(Rect self, f32 px, f32 py);
Rect Rect_union(Rect a, Rect b);
Rect Rect_intersect(Rect a, Rect b);
Rect Rect_expand(Rect self, f32 halo);

;;CLASSNAME("RectI")

typedef struct RectI {
    i32 x;
    i32 y;
    i32 width;
    i32 height;
    u32 _pad[4];
} RectI;

_Static_assert(sizeof(RectI) == 32, "RectI obeys 32-byte floor");

RectI RectI_0();
RectI RectI_4(i32 x, i32 y, i32 width, i32 height);
#define RectI(...) CONSTRUCTOR_DISPATCH(RectI, __VA_ARGS__)

RectI RectI_expand(RectI self, i32 radius);
RectI RectI_union(RectI a, RectI b);

;;CLASSNAME("CornerRadius")

typedef struct CornerRadius {
    f32 topLeft;
    f32 topRight;
    f32 bottomRight;
    f32 bottomLeft;
    u32 _pad[4];
} CornerRadius;

_Static_assert(sizeof(CornerRadius) == 32, "CornerRadius obeys 32-byte floor");

CornerRadius CornerRadius_0();
CornerRadius CornerRadius_1(f32 radius);
CornerRadius CornerRadius_4(f32 topLeft, f32 topRight, f32 bottomRight, f32 bottomLeft);
#define CornerRadius(...) CONSTRUCTOR_DISPATCH(CornerRadius, __VA_ARGS__)

;;CLASSNAME("PixelMapping")

typedef struct PixelMapping {
    f32 backingScaleFactor;
    u32 _pad[7];
} PixelMapping;

_Static_assert(sizeof(PixelMapping) == 32, "PixelMapping obeys 32-byte floor");

PixelMapping PixelMapping_1(f32 backingScaleFactor);
#define PixelMapping(...) CONSTRUCTOR_DISPATCH(PixelMapping, __VA_ARGS__)
RectI PixelMapping_toNativeRectI(const PixelMapping *self, Rect logicalRect);


;;CLASSNAME("CollageClip")

typedef enum CollageClipFlags {
    COLLAGE_CLIP_NONE    = 0u,
    COLLAGE_CLIP_ACTIVE  = 1u << 0,
    COLLAGE_CLIP_ROUNDED = 1u << 1,
    COLLAGE_CLIP_MATRIX  = 1u << 2
} CollageClipFlags;

/**
 * Rounded and optionally matrix-oriented clipping volume in target pixels.
 *
 * Rect bounds         - local clip rect (or screen rect when axis-aligned)
 * CornerRadius radius - per-corner clip radii in clip-local pixels
 * f32 invH[9]         - screen-to-clip-local inverse homography when MATRIX set
 * u32 flags           - CollageClipFlags bitmask
 * u32 _pad[6]         - alignment padding to 128 bytes
 */
typedef struct CollageClip {
    Rect bounds;
    CornerRadius radius;
    f32 invH[9];
    u32 flags;
    u32 _pad[6];
} CollageClip;

_Static_assert(sizeof(CollageClip) == 128, "CollageClip obeys 32-byte multiple (128B)");

CollageClip CollageClip_0();
CollageClip CollageClip_rect(Rect bounds);
CollageClip CollageClip_rounded(Rect bounds, CornerRadius radius);
CollageClip CollageClip_oriented(Rect bounds, CornerRadius radius, const f32 invH[9]);

#endif
