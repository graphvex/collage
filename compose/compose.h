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
#include "nio/compositor_memory.h"
#include "rect/rect.h"
#include "filter/filter.h"

;;CLASSNAME("CompositorScopeKind")

/**
 * Filter application scope for CompositorScope_render.
 *
 * COMPOSITOR_SCOPE_BACKDROP   - blurs the baseline behind the decoration rect
 * COMPOSITOR_SCOPE_FOREGROUND - blurs the content layer above the decoration
 * COMPOSITOR_SCOPE_ELEMENT    - blurs decoration and content together as a group
 */
typedef enum CompositorScopeKind {
    COMPOSITOR_SCOPE_BACKDROP   = 0,
    COMPOSITOR_SCOPE_FOREGROUND = 1,
    COMPOSITOR_SCOPE_ELEMENT    = 2
} CompositorScopeKind;

;;CLASSNAME("CompositorImage")

/**
 * Positioned image handle pairing an integer world origin with a GraphicsImage.
 *
 * i32 originX          - world-space left origin in pixels
 * i32 originY          - world-space top origin in pixels
 * u64 _pad0[3]         - 32-byte alignment padding
 * GraphicsImage image  - backing GPU/UMA image slice
 */
typedef struct CompositorImage {
    i32 originX;
    i32 originY;
    u64 _pad0[3];
    GraphicsImage image;
} CompositorImage;

_Static_assert(sizeof(CompositorImage) == 96, "CompositorImage obeys 32-byte multiple (96B)");

;;CLASSNAME("Compositor")

/**
 * Rect-first forward compositor state and backing pixel scale mapping.
 *
 * u32 maxDrawRects          - soft per-frame rect budget
 * u32 currentDrawRects      - active rect count in the current frame
 * PixelMapping pixelMapping - logical-to-native physical pixel mapping
 * u64 _pad[3]               - 32-byte alignment padding
 */
typedef struct Compositor {
    u32 maxDrawRects;
    u32 currentDrawRects;
    PixelMapping pixelMapping;
    u64 _pad[3];
} Compositor;

_Static_assert(sizeof(Compositor) == 64, "Compositor obeys 32-byte multiple (64B)");

/**
 * Uniform block for separable box-blur compute passes.
 *
 * u32 srcWidth       - source image width in pixels
 * u32 srcHeight      - source image height in pixels
 * u32 srcStrideBytes - source image stride in bytes
 * u32 dstWidth       - destination image width in pixels
 * u32 dstHeight      - destination image height in pixels
 * u32 dstStrideBytes - destination image stride in bytes
 * i32 offsetX        - horizontal source origin offset
 * i32 offsetY        - vertical source origin offset
 * i32 radius         - blur kernel radius in pixels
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
 *
 * u32 dstWidth       - destination image width in pixels
 * u32 dstHeight      - destination image height in pixels
 * u32 dstStrideBytes - destination image stride in bytes
 * u32 srcWidth       - source image width in pixels
 * u32 srcHeight      - source image height in pixels
 * u32 srcStrideBytes - source image stride in bytes
 * i32 dstX           - destination X placement offset
 * i32 dstY           - destination Y placement offset
 * i32 clipX0         - clip rect left edge
 * i32 clipY0         - clip rect top edge
 * i32 clipX1         - clip rect right edge
 * i32 clipY1         - clip rect bottom edge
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

;;CLASSNAME("CompositorBlurMode")

/**
 * Blur kernel mode for Compositor_runBlur, backdrop, and layer filters.
 *
 * COMPOSITOR_BLUR_DUAL_KAWASE - multi-level downsample/upsample Kawase pyramid
 * COMPOSITOR_BLUR_GAUSSIAN    - separable 1D Gaussian convolution
 * COMPOSITOR_BLUR_KAWASE      - single-resolution multi-pass diagonal Kawase
 * COMPOSITOR_BLUR_BOX         - uniform separable box blur
 */
typedef enum CompositorBlurMode {
    COMPOSITOR_BLUR_DUAL_KAWASE = 0,
    COMPOSITOR_BLUR_GAUSSIAN    = 1,
    COMPOSITOR_BLUR_KAWASE      = 2,
    COMPOSITOR_BLUR_BOX         = 3
} CompositorBlurMode;

;;CLASSNAME("CompositorFilterParams")

/**
 * Full 8-parameter CSS visual filter specification matching darling ElementFilter.
 *
 * f32 blurRadius - blur radius in pixels
 * f32 brightness - brightness multiplier (1.0 = identity)
 * f32 contrast   - contrast multiplier (1.0 = identity)
 * f32 saturation - saturation multiplier (1.0 = identity)
 * f32 grayscale  - grayscale blend [0.0, 1.0]
 * f32 hueRotate  - hue rotation in degrees
 * f32 invert     - color inversion blend [0.0, 1.0]
 * f32 sepia      - sepia tone blend [0.0, 1.0]
 * u32 blurMode   - CompositorBlurMode (0=DualKawase, 1=Gaussian, 2=Kawase, 3=Box)
 * u32 _pad[7]    - alignment padding to 64 bytes
 */
typedef struct CompositorFilterParams {
    f32 blurRadius;
    f32 brightness;
    f32 contrast;
    f32 saturation;
    f32 grayscale;
    f32 hueRotate;
    f32 invert;
    f32 sepia;
    u32 blurMode;
    u32 _pad[7];
} CompositorFilterParams;

_Static_assert(sizeof(CompositorFilterParams) == 64, "CompositorFilterParams obeys 32-byte multiple (64B)");

/**
 * Uniform block for Dual Kawase / Kawase compute passes.
 *
 * u32 srcWidth / srcHeight / srcStrideBytes - source image layout
 * u32 dstWidth / dstHeight / dstStrideBytes - destination image layout
 * f32 offset                                - sample offset in source pixels
 * u32 clampEdge                             - non-zero clamps UV to edge
 */
typedef struct CollageKawaseUniform {
    u32 srcWidth;
    u32 srcHeight;
    u32 srcStrideBytes;
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    f32 offset;
    u32 clampEdge;
} CollageKawaseUniform;

_Static_assert(sizeof(CollageKawaseUniform) == 32, "CollageKawaseUniform obeys 32-byte floor");

/**
 * Uniform block for collage_color_filter_rgba8 compute passes.
 *
 * u32 width / height                 - image pixel dimensions
 * u32 srcStrideBytes / dstStrideBytes - source and destination row strides
 * f32 brightness / contrast / saturation / grayscale / hueRotate / invert / sepia - filter ops
 * f32 _pad0                          - alignment padding
 */
typedef struct CollageColorFilterUniform {
    u32 width;
    u32 height;
    u32 srcStrideBytes;
    u32 dstStrideBytes;
    f32 brightness;
    f32 contrast;
    f32 saturation;
    f32 grayscale;
    f32 hueRotate;
    f32 invert;
    f32 sepia;
    f32 _pad0;
} CollageColorFilterUniform;

/**
 * Uniform block for collage_blend_mode_rgba8 (all 17 W3C blend modes + rounded SDF mask).
 *
 * u32 dstWidth / dstHeight / dstStrideBytes - destination target layout
 * u32 srcWidth / srcHeight / srcStrideBytes - source layer layout
 * i32 dstX / dstY                           - destination placement origin
 * i32 clipX0 / Y0 / X1 / Y1                 - optional outer clip rect
 * u32 blendMode                             - W3C blend mode enum (0..16)
 * f32 rectX / Y / W / H                     - optional rounded mask box in dst pixels
 * f32 radiusTL / TR / BR / BL               - per-corner mask radii in dst pixels
 * u32 replaceMode                           - non-zero writes filtered backdrop directly
 * u32 _pad0 / _pad1                         - alignment padding
 */
typedef struct CollageBlendModeUniform {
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
    u32 blendMode;
    f32 rectX;
    f32 rectY;
    f32 rectW;
    f32 rectH;
    f32 radiusTL;
    f32 radiusTR;
    f32 radiusBR;
    f32 radiusBL;
    u32 replaceMode;
    u32 _pad0;
    u32 _pad1;
} CollageBlendModeUniform;

/**
 * Constructs a Compositor with a 1.0 backing scale factor.
 * @return initialized Compositor value
 */
Compositor Compositor_0();

/**
 * Constructs a Compositor with the requested backing scale factor.
 * @param backingScaleFactor physical-to-logical pixel scale factor
 * @return initialized Compositor value
 */
Compositor Compositor_1(f32 backingScaleFactor);
#define Compositor(...) CONSTRUCTOR_DISPATCH(Compositor, __VA_ARGS__)

/**
 * Computes expanded integer allocation support for a group after its FilterStack.
 * Translates origin by -totalBlurRadius and expands width and height by
 * 2 * totalBlurRadius.
 * @param baseSupport unexpanded integer bounds
 * @param stack       filter stack whose blur radii expand the support
 * @return expanded integer bounds
 */
RectI Compositor_expandedSupport(RectI baseSupport, const FilterStack *stack);

/**
 * Renders one backdrop, foreground, or whole-element filter scope over
 * vpointer-backed GraphicsImage buffers using graphvex Graphics_* commands.
 * On Metal this runs GPU compute kernels from collage_scope.metal (cached once
 * per Graphics context); on software-uma it falls back to CPU reference passes.
 * @param g          active Graphics context
 * @param arena      per-frame ImageArena for intermediate buffers and uniforms
 * @param scope      backdrop, foreground, or whole-element filter scope
 * @param baseline   background image beneath the element
 * @param decoration element decoration image
 * @param decX       decoration X placement offset in pixels
 * @param decY       decoration Y placement offset in pixels
 * @param content    element foreground content image
 * @param contentX   content X placement offset in pixels
 * @param contentY   content Y placement offset in pixels
 * @param blurRadius separable box-blur radius in pixels
 * @param outImage   output composed GraphicsImage handle
 * @return true on success, false on validation or GPU submission failure
 */
bool CompositorScope_render(Graphics *g, CompositorArena *arena,
                            CompositorScopeKind scope,
                            const GraphicsImage *baseline,
                            const GraphicsImage *decoration, i32 decX, i32 decY,
                            const GraphicsImage *content, i32 contentX, i32 contentY,
                            u32 blurRadius,
                            GraphicsImage *outImage);

/**
 * Applies a live backdrop ElementFilter (blur + all 7 color ops) directly to
 * pixels already rendered in target inside the rounded-rect region.
 */
bool Compositor_applyBackdropFilter(Graphics *g, CompositorArena *arena,
                                    GraphicsImage *target, Rect region,
                                    CornerRadius radius, Rect clip,
                                    CompositorFilterParams filter);

/**
 * Applies an optional ElementFilter (blur + color ops) to src and composites it
 * onto dst using any of the 17 W3C blend modes (0..16) and optional rounded mask.
 */
bool Compositor_compositeLayer(Graphics *g, CompositorArena *arena,
                               GraphicsImage *dst, const GraphicsImage *src,
                               i32 dstX, i32 dstY, Rect maskRect,
                               CornerRadius radius, Rect clip,
                               u32 blendMode, CompositorFilterParams filter);

#endif
