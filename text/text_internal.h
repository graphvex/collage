#ifndef COLLAGE_TEXT_INTERNAL_H
#define COLLAGE_TEXT_INTERNAL_H

#include "text/text.h"

#define TEXT_DEFAULT_CAP       64u
#define TEXT_ATLAS_PAGE_SIZE   512u
#define TEXT_ATLAS_SHELF_PAD   2u
#define TEXT_GLYPH_CACHE_CAP   512u
#define TEXT_GLYPH_SCRATCH_MAX 256u
#define TEXT_SHAPE_MAX_RUN     256u

/**
 * One 512x512 R8_UNORM shelf page in a TextAtlas chunked-list chain.
 *
 * GraphicsImage image          - 512x512 R8_UNORM backing image in ImageArena
 * u8 *pixels                   - mapped CPU pointer into image storage
 * u32 penX                     - current shelf horizontal cursor
 * u32 penY                     - current shelf vertical cursor
 * u32 rowH                     - tallest glyph in current shelf row
 * u32 pageIndex                - 0-based index in the page chain
 * struct TextAtlasPage *next   - next chained 512x512 page (or nullptr)
 */
struct TextAtlasPage {
    GraphicsImage image;
    u8 *pixels;
    u32 penX;
    u32 penY;
    u32 rowH;
    u32 pageIndex;
    struct TextAtlasPage *next;
};

/**
 * Open-addressed cache entry mapping a CoreText glyphId to its packed
 * GlyphMetrics (including chained pageIndex).
 *
 * u32 glyphId          - font-specific glyph ID
 * bool occupied        - true when slot holds a cached glyph
 * GlyphMetrics metrics - packed UV + bearing + advance + pageIndex
 */
struct TextGlyphCacheEntry {
    u32 glyphId;
    bool occupied;
    GlyphMetrics metrics;
};

/**
 * Opaque TextAtlas backing state.
 *
 * Graphics graphics                       - borrowed Graphics context for chaining pages
 * CompositorArena arena                   - borrowed ImageArena for chaining 512x512 pages
 * any platformFont                        - retained CoreText CTFontRef (nullptr if unavailable)
 * struct TextAtlasPage *firstPage         - head of chained 512x512 R8 page list
 * struct TextAtlasPage *lastPage          - tail of chained 512x512 R8 page list
 * u32 pageCount                           - number of chained 512x512 pages
 * GlyphMetrics glyphs[95]                 - printable ASCII metrics table (32..126)
 * struct TextGlyphCacheEntry cache[512]   - CoreText glyphId cache across chained pages
 * f32 ascent                              - font ascent in pixels
 * f32 descent                             - font descent in pixels
 * f32 lineHeight                          - font line height in pixels
 */
struct TextAtlasData {
    Graphics graphics;
    CompositorArena arena;
    any platformFont;
    struct TextAtlasPage *firstPage;
    struct TextAtlasPage *lastPage;
    u32 pageCount;
    GlyphMetrics glyphs[95];
    struct TextGlyphCacheEntry cache[TEXT_GLYPH_CACHE_CAP];
    f32 ascent;
    f32 descent;
    f32 lineHeight;
};

/**
 * Opaque TextBatch backing storage.
 *
 * GlyphPrim *items       - arena-allocated glyph primitive array
 * u32 count              - active glyph count
 * u32 capacity           - allocated glyph slots
 * CollageClip activeClip - active clip state applied to pushed glyphs
 */
struct TextBatchData {
    GlyphPrim *items;
    u32 count;
    u32 capacity;
    CollageClip activeClip;
};

#endif
