#ifndef COLLAGE_TEXT_H
#define COLLAGE_TEXT_H

/**
 * text/text.h -- GPU glyph-atlas text rendering for collage.
 *
 * Owns Font, TextAtlas (CoreText-rasterized RGBA8 alpha atlas in VideoArena),
 * GlyphPrim (64-byte instanced quad primitive), and TextBatch (forward GPU
 * instanced draw via Graphics_drawWithSource + collage_text.metal).
 */

#include "graphvex.h"
#include "rect/rect.h"

;;CLASSNAME("Font")

typedef struct Font {
    string family;
    u32 atlasBindlessSlot;
    f32 bakePixelHeight;
    u64 _pad[2];
} Font;

_Static_assert(sizeof(Font) == 32, "Font obeys 32-byte floor");

;;CLASSNAME("GlyphMetrics")

typedef struct GlyphMetrics {
    f32 u0;
    f32 v0;
    f32 width;
    f32 height;
    f32 bearingX;
    f32 bearingY;
    f32 advanceX;
    f32 _pad;
} GlyphMetrics;

_Static_assert(sizeof(GlyphMetrics) == 32, "GlyphMetrics obeys 32-byte floor");

;;CLASSNAME("GlyphPrim")

typedef struct GlyphPrim {
    f32 x;
    f32 y;
    f32 width;
    f32 height;
    f32 uvX;
    f32 uvY;
    f32 uvW;
    f32 uvH;
    f32 clipX0;
    f32 clipY0;
    f32 clipX1;
    f32 clipY1;
    u32 colorRGBA;
    u32 _pad[3];
} GlyphPrim;

_Static_assert(sizeof(GlyphPrim) == 64, "GlyphPrim obeys 32-byte multiple (64B)");

;;CLASSNAME("TextAtlas")

/**
 * Uniform block uploaded for the instanced glyph-atlas text pass.
 * u32 dstWidth - target image width in pixels
 * u32 dstHeight - target image height in pixels
 * u32 dstStrideBytes - target image row stride in bytes
 * u32 glyphCount - number of GlyphPrim instances
 * u32 atlasWidth - glyph atlas width in pixels
 * u32 atlasHeight - glyph atlas height in pixels
 * u32 atlasStrideBytes - glyph atlas row stride in bytes
 * u32 _pad0 - alignment padding
 */
typedef struct TextPassUniform {
    u32 dstWidth;
    u32 dstHeight;
    u32 dstStrideBytes;
    u32 glyphCount;
    u32 atlasWidth;
    u32 atlasHeight;
    u32 atlasStrideBytes;
    u32 _pad0;
} TextPassUniform;

typedef struct TextAtlas TextAtlas;

/**
 * Rasterizes an ASCII glyph atlas into VideoArena for the requested font.
 * @param g           active Graphics context
 * @param arena       backing VideoArena for atlas storage
 * @param family      font family name
 * @param pixelHeight glyph height in pixels
 * @param bold        true for bold face
 * @return newly allocated TextAtlas or nullptr
 */
TextAtlas *TextAtlas_5(Graphics *g, VideoArena *arena,
                       string family, f32 pixelHeight, bool bold);
#define TextAtlas(...) CONSTRUCTOR_DISPATCH(TextAtlas, __VA_ARGS__)
fn TextAtlas_destroy(TextAtlas *atlas);
const GraphicsImage *TextAtlas_image(const TextAtlas *atlas);
f32 TextAtlas_ascent(const TextAtlas *atlas);
f32 TextAtlas_descent(const TextAtlas *atlas);
f32 TextAtlas_lineHeight(const TextAtlas *atlas);
fn TextAtlas_measure(const TextAtlas *atlas, string text, f32 *outW, f32 *outH);

;;CLASSNAME("TextBatch")

typedef struct TextBatch TextBatch;

/**
 * Allocates a TextBatch with the requested initial glyph capacity.
 * @param initialCapacity initial GlyphPrim slot count (0 uses default)
 * @return newly allocated TextBatch or nullptr
 */
TextBatch *TextBatch_1(u32 initialCapacity);
#define TextBatch(...) CONSTRUCTOR_DISPATCH(TextBatch, __VA_ARGS__)
fn TextBatch_destroy(TextBatch *batch);
fn TextBatch_reset(TextBatch *batch);
u32 TextBatch_count(const TextBatch *batch);
bool TextBatch_pushText(TextBatch *batch, const TextAtlas *atlas,
                        f32 x, f32 y, string text, u32 colorRGBA, Rect clip);
bool TextBatch_render(const TextBatch *batch, const TextAtlas *atlas,
                      Graphics *g, VideoArena *arena, GraphicsImage *target);

/** Platform rasterizer hook implemented in text_cocoa.m on Apple platforms. */
bool collageTextRasterizeAscii(string family, f32 pixelHeight, bool bold,
                               u8 *outAlpha, u32 atlasW, u32 atlasH, u32 strideBytes,
                               GlyphMetrics outGlyphs[95],
                               f32 *outAscent, f32 *outDescent, f32 *outLineHeight);

#endif
