#ifndef COLLAGE_SOURCE_H
#define COLLAGE_SOURCE_H

/**
 * source/source.h -- rect sources (Solid, Image, Glyph, Vector, SceneSource),
 * disk image decoding, and GPU textured-quad image rendering.
 */

#include "rect/rect.h"
#include "graphvex.h"
#include "nio/compositor_memory.h"

;;CLASSNAME("SourceKind")

typedef enum SourceKind {
    SOURCE_SOLID  = 0,
    SOURCE_IMAGE  = 1,
    SOURCE_GLYPH  = 2,
    SOURCE_VECTOR = 3,
    SOURCE_SCENE  = 4
} SourceKind;

;;CLASSNAME("SceneSource")

typedef struct SceneSource {
    const Image *sceneImage;
    u64 sceneVersion;
    Rect eventRect;
    u64 _pad[2];
} SceneSource;

_Static_assert(sizeof(SceneSource) == 64, "SceneSource obeys 32-byte multiple (64B)");

;;CLASSNAME("AnimatedImage")

typedef struct AnimatedImage AnimatedImage;

;;CLASSNAME("ImagePrim")

/**
 * Instanced GPU textured-quad primitive for collage_image.metal.
 *
 * f32 x / y / width / height       - destination quad rectangle in target pixels
 * f32 uvX / uvY / uvW / uvH        - normalized source UV sub-rectangle [0, 1]
 * f32 radiusTL / TR / BR / BL      - per-corner rounded SDF clip radii in pixels
 * f32 clipX0 / Y0 / X1 / Y1        - outer clip rectangle in target pixels
 * f32 opacity                      - alpha multiplier in [0, 1]
 * f32 rotationRad                  - clockwise Z rotation in radians around pivot
 * f32 pivotX / pivotY              - rotation pivot in target pixels
 * f32 rotXRad / rotYRad            - 3D perspective X/Y tilt in radians
 * f32 perspective                  - perspective distance in pixels (default 900)
 * u32 _pad0                        - alignment padding to 96 bytes
 */
#define IMAGE_PRIM_MATRIX       (1u << 0)
#define IMAGE_PRIM_CLIP_ROUNDED (1u << 1)
#define IMAGE_PRIM_CLIP_MATRIX  (1u << 2)

typedef struct ImagePrim {
    f32 x;
    f32 y;
    f32 width;
    f32 height;
    f32 uvX;
    f32 uvY;
    f32 uvW;
    f32 uvH;
    f32 radiusTL;
    f32 radiusTR;
    f32 radiusBR;
    f32 radiusBL;
    f32 clipX0;
    f32 clipY0;
    f32 clipX1;
    f32 clipY1;
    f32 opacity;
    f32 rotationRad;
    f32 pivotX;
    f32 pivotY;
    f32 rotXRad;
    f32 rotYRad;
    f32 perspective;
    f32 h[9];
    u32 flags;
    f32 clipLocalX;
    f32 clipLocalY;
    f32 clipLocalW;
    f32 clipLocalH;
    f32 clipRadiusTL;
    f32 clipRadiusTR;
    f32 clipRadiusBR;
    f32 clipRadiusBL;
    f32 clipInvH[9];
    u32 _pad[6];
} ImagePrim;

_Static_assert(sizeof(ImagePrim) == 224, "ImagePrim obeys 32-byte multiple (224B)");

/**
 * Uniform block uploaded for collage_image.metal textured-quad passes.
 *
 * u32 dstWidth / dstHeight / dstStrideBytes - destination target layout
 * u32 srcWidth / srcHeight / srcStrideBytes - source image layout
 * u32 _pad0 / _pad1                         - alignment padding to 32 bytes
 */
typedef struct ImagePassUniform {
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    u32 srcWidth;
    u32 srcHeight;
    u32 srcStrideBytes;
    u32 srcFormat;
    u32 _pad1;
} ImagePassUniform;

_Static_assert(sizeof(ImagePassUniform) == 32, "ImagePassUniform obeys 32-byte floor");

SceneSource SceneSource_3(const Image *sceneImage, u64 sceneVersion, Rect eventRect);
#define SceneSource(...) CONSTRUCTOR_DISPATCH(SceneSource, __VA_ARGS__)

/** Decodes an image file (PNG/JPEG/WebP) from disk into an ImageArena GraphicsImage. */
bool Compositor_loadImageFile(Graphics *g, ImageArena *arena, string path,
                              u32 maxDimension, GraphicsImage *outImage);

/** Decodes an animated GIF/multi-frame image from disk into ImageArena frames. */
AnimatedImage *Compositor_loadAnimatedImageFile(Graphics *g, ImageArena *arena,
                                                string path, u32 maxDimension);
AnimatedImage *Compositor_proceduralAnimatedImage(Graphics *g, ImageArena *arena,
                                                    u32 width, u32 height, u32 frameCount);
fn AnimatedImage_destroy(AnimatedImage *anim);
u32 AnimatedImage_frameCount(const AnimatedImage *anim);
u32 AnimatedImage_frameDelayMs(const AnimatedImage *anim, u32 index);
GraphicsImage AnimatedImage_frame(const AnimatedImage *anim, u32 index);
u32 AnimatedImage_width(const AnimatedImage *anim);
u32 AnimatedImage_height(const AnimatedImage *anim);

/**
 * Draws src (GraphicsImage or GraphicsBackingImage) into target (Image) with
 * bilinear scaling, fit mode (0=native, 1=contain, 2=cover, 3=stretch),
 * rounded-corner SDF clipping, opacity, and rotation.
 */
bool Compositor_drawImage(Graphics *g, CompositorArena *arena, Image *target,
                          const Image *src, Rect bounds, CornerRadius radius,
                          f32 opacity, f32 rotationRad, f32 pivotX, f32 pivotY,
                          Rect clip, u32 fitMode);
bool Compositor_drawImageTransform(Graphics *g, CompositorArena *arena, Image *target,
                                   const Image *src, Rect bounds, CornerRadius radius,
                                   f32 opacity, f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                   f32 perspective, f32 pivotX, f32 pivotY,
                                   Rect clip, u32 fitMode);
bool Compositor_drawImageMatrix(Graphics *g, CompositorArena *arena, Image *target,
                                const Image *src, Rect bounds, CornerRadius radius,
                                f32 opacity, const f32 h[9], Rect clip, u32 fitMode);
bool Compositor_drawImageClipped(Graphics *g, CompositorArena *arena, Image *target,
                                 const Image *src, Rect bounds, CornerRadius radius,
                                 f32 opacity, const f32 h[9], Rect clip,
                                 CollageClip roundedClip, u32 fitMode);

/** Platform image decode hooks implemented in source_cocoa.m on Apple platforms. */
bool Compositor_decodeImageRgba8(string path, u32 maxDimension,
                                 u8 **outPixels, u32 *outWidth, u32 *outHeight);
fn Compositor_freeDecodedRgba8(u8 *pixels);
bool Compositor_decodeGifFrames(string path, u32 maxDimension,
                                u8 ***outFrames, u32 **outDelaysMs,
                                u32 *outCount, u32 *outWidth, u32 *outHeight);
fn Compositor_freeDecodedGifFrames(u8 **frames, u32 *delaysMs, u32 count);

#endif
