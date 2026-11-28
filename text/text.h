#ifndef COLLAGE_TEXT_H
#define COLLAGE_TEXT_H

/**
 * text/text.h -- GPU glyph-atlas text rendering for collage.
 *
 * Owns Font, TextAtlas (CoreText-rasterized RGBA8 alpha atlas in ImageArena),
 * GlyphPrim (64-byte instanced quad primitive), and TextBatch (forward GPU
 * instanced draw via Graphics_drawWithSource + collage_text.metal).
 */

#include "graphvex.h"
#include "nio/compositor_memory.h"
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
    u32 pageIndex;
} GlyphMetrics;

_Static_assert(sizeof(GlyphMetrics) == 32, "GlyphMetrics obeys 32-byte floor");

;;CLASSNAME("ShapedGlyph")
/**
 * Shaped glyph output emitted by CoreText (or fallback shaper) for one run.
 *
 * u32 glyphId      - font-specific glyph ID (CGGlyph on macOS)
 * u32 clusterIndex - byte offset into source UTF-8 string
 * f32 xPos         - shaped horizontal pen position relative to run start
 * f32 yPos         - shaped vertical baseline offset
 * f32 advanceX     - horizontal advance width in pixels
 * u32 _pad[3]      - alignment padding to 32 bytes
 */
typedef struct ShapedGlyph {
    u32 glyphId;
    u32 clusterIndex;
    f32 xPos;
    f32 yPos;
    f32 advanceX;
    u32 _pad[3];
} ShapedGlyph;

_Static_assert(sizeof(ShapedGlyph) == 32, "ShapedGlyph obeys 32-byte floor");

;;CLASSNAME("GlyphPrim")

#define GLYPH_PRIM_MATRIX       (1u << 0)
#define GLYPH_PRIM_CLIP_ROUNDED (1u << 1)
#define GLYPH_PRIM_CLIP_MATRIX  (1u << 2)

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
    u32 pageIndex;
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
    u32 _pad[1];
} GlyphPrim;

_Static_assert(sizeof(GlyphPrim) == 192, "GlyphPrim obeys 32-byte multiple (192B)");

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
 * Creates a chained 512x512 R8 glyph atlas in ImageArena for the requested font.
 * @param g           active Graphics context
 * @param arena       backing ImageArena for chained 512x512 atlas pages
 * @param family      font family name
 * @param pixelHeight glyph height in pixels
 * @param bold        true for bold face
 * @return newly allocated TextAtlas or nullptr
 */
TextAtlas *TextAtlas_5(Graphics *g, CompositorArena *arena,
                       string family, f32 pixelHeight, bool bold);
#define TextAtlas(...) CONSTRUCTOR_DISPATCH(TextAtlas, __VA_ARGS__)
fn TextAtlas_destroy(TextAtlas *atlas);
const GraphicsImage *TextAtlas_image(const TextAtlas *atlas);
const GraphicsImage *TextAtlas_pageImage(const TextAtlas *atlas, u32 pageIndex);
u32 TextAtlas_pageCount(const TextAtlas *atlas);
f32 TextAtlas_ascent(const TextAtlas *atlas);
f32 TextAtlas_descent(const TextAtlas *atlas);
f32 TextAtlas_lineHeight(const TextAtlas *atlas);
f32 TextAtlas_glyphAdvance(const TextAtlas *atlas, utf8 ch);
f32 TextAtlas_measureRange(const TextAtlas *atlas, string text, bytes start, bytes end);
bytes TextAtlas_hitIndex(const TextAtlas *atlas, string text, bytes start, bytes end, f32 x);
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
fn TextBatch_setClip(TextBatch *batch, CollageClip clip);
fn TextBatch_clearClip(TextBatch *batch);
u32 TextBatch_count(const TextBatch *batch);
bool TextBatch_pushTextRange(TextBatch *batch, TextAtlas *atlas,
                             f32 x, f32 y, string text, bytes start, bytes end,
                             bool ligatures, u32 colorRGBA, Rect clip);
bool TextBatch_pushTextRangeRotated(TextBatch *batch, TextAtlas *atlas,
                                    f32 x, f32 y, string text, bytes start, bytes end,
                                    bool ligatures, u32 colorRGBA,
                                    f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip);
bool TextBatch_pushTextRangeTransform(TextBatch *batch, TextAtlas *atlas,
                                      f32 x, f32 y, string text, bytes start, bytes end,
                                      bool ligatures, u32 colorRGBA,
                                      f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                      f32 perspective, f32 pivotX, f32 pivotY, Rect clip);
bool TextBatch_pushTextRangeMatrix(TextBatch *batch, TextAtlas *atlas,
                                   f32 x, f32 y, string text, bytes start, bytes end,
                                   bool ligatures, u32 colorRGBA,
                                   const f32 h[9], Rect clip);
bool TextBatch_pushText(TextBatch *batch, TextAtlas *atlas,
                        f32 x, f32 y, string text, u32 colorRGBA, Rect clip);
bool TextBatch_render(const TextBatch *batch, const TextAtlas *atlas,
                      Graphics *g, CompositorArena *arena, Image *target);

/** Platform CoreText hooks implemented in text_cocoa.m on Apple platforms. */
any Compositor_textFontCreate(string family, f32 pixelHeight, bool bold,
                              f32 *outAscent, f32 *outDescent, f32 *outLineHeight);
fn Compositor_textFontDestroy(any fontHandle);
bool Compositor_textFillAsciiAdvances(any fontHandle, GlyphMetrics outGlyphs[95]);
bool Compositor_textRasterizeGlyphId(any fontHandle, u32 glyphId,
                                     u8 *outAlpha, u32 maxW, u32 maxH,
                                     u32 *outW, u32 *outH,
                                     f32 *outBearingX, f32 *outBearingY,
                                     f32 *outAdvanceX);
u32 Compositor_textShapeRun(any fontHandle, string text, bytes start, bytes end,
                            bool ligatures, ShapedGlyph *outGlyphs, u32 maxGlyphs);
bool Compositor_textRasterizeAscii(string family, f32 pixelHeight, bool bold,
                                   u8 *outAlpha, u32 atlasW, u32 atlasH, u32 strideBytes,
                                   GlyphMetrics outGlyphs[95],
                                   f32 *outAscent, f32 *outDescent, f32 *outLineHeight);

#endif
