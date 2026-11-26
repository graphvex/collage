#ifndef COLLAGE_PAINT_H
#define COLLAGE_PAINT_H

/**
 * paint/paint.h -- Brush, Stroke, Shape, RectPrim, and RectBatch.
 *
 * Rect-First Law: shapes are evaluated analytically inside a rect (rounded
 * rect, circle, inner border stroke, soft shadow, clip rect) in one forward
 * GPU pass without triangle tessellation. Zero Vulkan or Metal headers here.
 */

#include "graphvex.h"
#include "rect/rect.h"

;;CLASSNAME("Brush")

typedef struct Brush {
    u32 colorRGBA;
    f32 opacity;
    u32 _pad[6];
} Brush;

_Static_assert(sizeof(Brush) == 32, "Brush obeys 32-byte floor");

;;CLASSNAME("Stroke")

typedef struct Stroke {
    u32 colorRGBA;
    f32 width;
    u32 _pad[6];
} Stroke;

_Static_assert(sizeof(Stroke) == 32, "Stroke obeys 32-byte floor");

;;CLASSNAME("Shape")

typedef enum ShapeKind {
    SHAPE_RECT         = 0,
    SHAPE_ROUNDED_RECT = 1,
    SHAPE_CIRCLE       = 2,
    SHAPE_SDF_ATLAS    = 3
} ShapeKind;

typedef struct Shape {
    ShapeKind kind;
    u32 sdfAtlasSlot;
    Rect bounds;
    CornerRadius radius;
    u32 _pad[6];
} Shape;

_Static_assert(sizeof(Shape) == 96, "Shape obeys 32-byte multiple (96B)");

;;CLASSNAME("RectPrim")

typedef enum RectPrimFlags {
    RECT_PRIM_NONE   = 0u,
    RECT_PRIM_SHADOW = 1u << 0
} RectPrimFlags;

typedef struct RectPrim {
    f32 x;
    f32 y;
    f32 width;
    f32 height;
    f32 radiusTL;
    f32 radiusTR;
    f32 radiusBR;
    f32 radiusBL;
    f32 clipX0;
    f32 clipY0;
    f32 clipX1;
    f32 clipY1;
    u32 fillRGBA;
    u32 borderRGBA;
    f32 borderWidth;
    f32 shadowBlur;
    u32 flags;
    f32 rotationRad;
    f32 pivotX;
    f32 pivotY;
    f32 borderTop;
    f32 borderRight;
    f32 borderBottom;
    f32 borderLeft;
    f32 rotXRad;
    f32 rotYRad;
    f32 perspective;
    u32 _pad[5];
} RectPrim;

_Static_assert(sizeof(RectPrim) == 128, "RectPrim obeys 32-byte multiple (128B)");

;;CLASSNAME("RectBatch")

/**
 * Uniform block uploaded for the forward RectBatch GPU pass.
 * u32 dstWidth - target image width in pixels
 * u32 dstHeight - target image height in pixels
 * u32 dstStrideBytes - target image row stride in bytes
 * u32 rectCount - number of RectPrim instances in the pass
 */
typedef struct CollageRectPassUniform {
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    u32 rectCount;
} CollageRectPassUniform;

typedef struct RectBatch RectBatch;

/**
 * Allocates a RectBatch with the requested initial primitive capacity.
 * @param initialCapacity initial number of RectPrim slots (0 uses default)
 * @return newly allocated RectBatch or nullptr
 */
RectBatch *RectBatch_1(u32 initialCapacity);
#define RectBatch(...) CONSTRUCTOR_DISPATCH(RectBatch, __VA_ARGS__)
fn RectBatch_destroy(RectBatch *batch);
fn RectBatch_reset(RectBatch *batch);
u32 RectBatch_count(const RectBatch *batch);

bool RectBatch_push(RectBatch *batch, RectPrim prim);
bool RectBatch_pushRect(RectBatch *batch, Rect bounds, CornerRadius radius,
                        u32 fillRGBA, u32 borderRGBA, f32 borderWidth, Rect clip);
bool RectBatch_pushRectRotated(RectBatch *batch, Rect bounds, CornerRadius radius,
                               u32 fillRGBA, u32 borderRGBA, f32 borderWidth,
                               f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip);
bool RectBatch_pushRectBorderEdges(RectBatch *batch, Rect bounds, CornerRadius radius,
                                   u32 fillRGBA, u32 borderRGBA,
                                   f32 borderTop, f32 borderRight,
                                   f32 borderBottom, f32 borderLeft,
                                   f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip);
bool RectBatch_pushRectTransform(RectBatch *batch, Rect bounds, CornerRadius radius,
                                 u32 fillRGBA, u32 borderRGBA,
                                 f32 borderTop, f32 borderRight,
                                 f32 borderBottom, f32 borderLeft,
                                 f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                 f32 perspective, f32 pivotX, f32 pivotY, Rect clip);
bool RectBatch_pushShadow(RectBatch *batch, Rect bounds, CornerRadius radius,
                          u32 shadowRGBA, f32 blurRadius, Rect clip);
bool RectBatch_pushShadowRotated(RectBatch *batch, Rect bounds, CornerRadius radius,
                                 u32 shadowRGBA, f32 blurRadius,
                                 f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip);
bool RectBatch_pushShadowTransform(RectBatch *batch, Rect bounds, CornerRadius radius,
                                   u32 shadowRGBA, f32 blurRadius,
                                   f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                   f32 perspective, f32 pivotX, f32 pivotY, Rect clip);
bool RectBatch_pushCircle(RectBatch *batch, f32 cx, f32 cy, f32 radius,
                          u32 fillRGBA, u32 borderRGBA, f32 borderWidth, Rect clip);

/**
 * Executes all queued painter-order rects in one forward GPU pass into target
 * (Metal compute via collage_rect.metal or linear-light software-uma fallback).
 */
bool RectBatch_render(const RectBatch *batch, Graphics *g, VideoArena *arena,
                      GraphicsImage *target);

#endif
