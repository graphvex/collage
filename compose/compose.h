#ifndef COLLAGE_COMPOSE_H
#define COLLAGE_COMPOSE_H

/**
 * compose/compose.h -- CompositorImage, Compositor, and CompositorScope_render.
 *
 * Ordered Filter & Gather Composition Law: linear-light premultiplied RGBA
 * accumulation over vpointer-backed GraphicsImage buffers; expanded filter
 * allocations translate world origin by -radius and never stretch results back
 * into event rectangles. Zero Vulkan or Metal headers leak here.
 */

#include "graphvex.h"
#include "rect/rect.h"
#include "filter/filter.h"

;;CLASSNAME("CompositorScopeKind")

typedef enum CompositorScopeKind {
    COMPOSITOR_SCOPE_BACKDROP   = 0,
    COMPOSITOR_SCOPE_FOREGROUND = 1,
    COMPOSITOR_SCOPE_ELEMENT    = 2
} CompositorScopeKind;

;;CLASSNAME("CompositorImage")

typedef struct CompositorImage {
    i32 originX;
    i32 originY;
    u64 _pad0[3];
    GraphicsImage image;
} CompositorImage;

_Static_assert(sizeof(CompositorImage) == 64, "CompositorImage obeys 32-byte multiple (64B)");

;;CLASSNAME("Compositor")

typedef struct Compositor {
    u32 maxDrawRects;
    u32 currentDrawRects;
    PixelMapping pixelMapping;
    u64 _pad[3];
} Compositor;

_Static_assert(sizeof(Compositor) == 64, "Compositor obeys 32-byte multiple (64B)");

/**
 * Uniform block for separable box-blur compute passes.
 * u32 srcWidth - source image width in pixels
 * u32 srcHeight - source image height in pixels
 * u32 srcStrideBytes - source image stride in bytes
 * u32 dstWidth - destination image width in pixels
 * u32 dstHeight - destination image height in pixels
 * u32 dstStrideBytes - destination image stride in bytes
 * i32 offsetX - horizontal source origin offset
 * i32 offsetY - vertical source origin offset
 * i32 radius - blur kernel radius in pixels
 */
typedef struct CollageBlurUniform {
    u32 srcWidth;
    u32 srcHeight;
    u32 srcStrideBytes;
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    i32 offsetX;
    i32 offsetY;
    i32 radius;
} CollageBlurUniform;

/**
 * Uniform block for linear-light premultiplied blend-over passes.
 * u32 dstWidth - destination image width in pixels
 * u32 dstHeight - destination image height in pixels
 * u32 dstStrideBytes - destination image stride in bytes
 * u32 srcWidth - source image width in pixels
 * u32 srcHeight - source image height in pixels
 * u32 srcStrideBytes - source image stride in bytes
 * i32 dstX - destination X placement offset
 * i32 dstY - destination Y placement offset
 * i32 clipX0 - clip rect left edge
 * i32 clipY0 - clip rect top edge
 * i32 clipX1 - clip rect right edge
 * i32 clipY1 - clip rect bottom edge
 */
typedef struct CollageBlendUniform {
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    u32 srcWidth;
    u32 srcHeight;
    u32 srcStrideBytes;
    i32 dstX;
    i32 dstY;
    i32 clipX0;
    i32 clipY0;
    i32 clipX1;
    i32 clipY1;
} CollageBlendUniform;

Compositor Compositor_0();
Compositor Compositor_1(f32 backingScaleFactor);
#define Compositor(...) CONSTRUCTOR_DISPATCH(Compositor, __VA_ARGS__)

/**
 * Computes expanded integer allocation support for a group after its FilterStack.
 * Translates origin by -totalBlurRadius and expands width/height by 2*totalBlurRadius.
 */
RectI Compositor_expandedSupport(RectI baseSupport, const FilterStack *stack);

/**
 * Renders one backdrop, foreground, or whole-element filter scope over
 * vpointer-backed GraphicsImage buffers using graphvex Graphics_* commands.
 */
bool CompositorScope_render(Graphics *g, VideoArena *arena,
                            CompositorScopeKind scope,
                            const GraphicsImage *baseline,
                            const GraphicsImage *decoration, i32 decX, i32 decY,
                            const GraphicsImage *content, i32 contentX, i32 contentY,
                            u32 blurRadius,
                            GraphicsImage *outImage);

#endif
