/**
 * text/text.c -- CoreText-first shaped glyph renderer and chained 512x512 R8
 * shelf TextAtlas + instanced TextBatch renderer for collage.
 * Metal path uses hardware-instanced quads via Graphics_drawWithSource + collage_text.metal;
 * software-uma fallback performs linear-light premultiplied blending for headless tests.
 */

#include "type/re_type.h"
#include "vex.h"
#include "text/text_internal.h"
#include "nio/compositor_memory.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * CoreText-first shaped glyph renderer and chained 512x512 R8 shelf TextAtlas
 * with instanced TextBatch rendering for collage. Supports 2- and 3-character
 * ligatures via CTLineCreateWithAttributedString on macOS with automatic ASCII
 * fallback when CoreText is unavailable.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASSES: TextAtlas, TextBatch (compositor/text/text.c)
 * ============================================================================
 * Chained 512x512 R8 glyph atlas, CoreText shaping, and batched GPU rendering.
 *
 * FUNCTION REGISTRY:
 *   - TextAtlas_5 / TextAtlas_destroy / image / pageImage / pageCount / measure
 *   - TextBatch_1 / TextBatch_destroy / reset / count / pushText / render
 * ============================================================================
 */

/** ---------------------------------------------------------------- Internal accessors */

;;GETTER
private Graphics TextAtlas_graphicsField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED) {
        Graphics empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).graphics;
}

;;SETTER
private fn TextAtlas_setGraphicsField(TextAtlas a, Graphics g)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).graphics = g;
}

;;GETTER
private CompositorArena TextAtlas_arenaField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED) {
        CompositorArena empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).arena;
}

;;SETTER
private fn TextAtlas_setArenaField(TextAtlas a, CompositorArena arena)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).arena = arena;
}

;;GETTER
private any TextAtlas_platformFontField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).platformFont;
}

;;SETTER
private fn TextAtlas_setPlatformFontField(TextAtlas a, any f)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).platformFont = f;
}

;;GETTER
private struct TextAtlasPage *TextAtlas_firstPageField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).firstPage;
}

;;SETTER
private fn TextAtlas_setFirstPageField(TextAtlas a, struct TextAtlasPage *p)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).firstPage = p;
}

;;GETTER
private struct TextAtlasPage *TextAtlas_lastPageField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).lastPage;
}

;;SETTER
private fn TextAtlas_setLastPageField(TextAtlas a, struct TextAtlasPage *p)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).lastPage = p;
}

;;GETTER
private u32 TextAtlas_pageCountField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).pageCount;
}

;;SETTER
private fn TextAtlas_setPageCountField(TextAtlas a, u32 n)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).pageCount = n;
}

;;GETTER
private GlyphMetrics *TextAtlas_glyphsMut(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).glyphs;
}

;;GETTER
private GlyphMetrics TextAtlas_glyphAt(TextAtlas a, u32 idx)
{
    GlyphMetrics z;
    memset(&z, 0, sizeof(GlyphMetrics));
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED || idx >= 95u)
        return z;

    return (*x).glyphs[idx];
}

;;GETTER
private struct TextGlyphCacheEntry *TextAtlas_cacheMut(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).cache;
}

;;GETTER
private f32 TextAtlas_ascentField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return 0.0f;

    return (*x).ascent;
}

;;GETTER
private f32 TextAtlas_descentField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return 0.0f;

    return (*x).descent;
}

;;GETTER
private f32 TextAtlas_lineHeightField(TextAtlas a)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return 0.0f;

    return (*x).lineHeight;
}

;;SETTER
private fn TextAtlas_setMetricsFields(TextAtlas a, f32 asc, f32 desc, f32 lh)
{
    TextAtlasData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).ascent = asc;
    (*x).descent = desc;
    (*x).lineHeight = lh;
}

;;GETTER
static const GraphicsImage *TextAtlasPage_imageField(const struct TextAtlasPage *p)
{
    return p ? &(*p).image : nullptr;
}
;;GETTER
static u8 *TextAtlasPage_pixelsField(const struct TextAtlasPage *p)
{
    return p ? (*p).pixels : nullptr;
}
;;GETTER
static u32 TextAtlasPage_penXField(const struct TextAtlasPage *p)
{
    return p ? (*p).penX : 0u;
}
;;GETTER
static u32 TextAtlasPage_penYField(const struct TextAtlasPage *p)
{
    return p ? (*p).penY : 0u;
}
;;GETTER
static u32 TextAtlasPage_rowHField(const struct TextAtlasPage *p)
{
    return p ? (*p).rowH : 0u;
}
;;GETTER
static u32 TextAtlasPage_indexField(const struct TextAtlasPage *p)
{
    return p ? (*p).pageIndex : 0u;
}
;;GETTER
static struct TextAtlasPage *TextAtlasPage_nextField(const struct TextAtlasPage *p)
{
    return p ? (*p).next : nullptr;
}
;;SETTER
static fn TextAtlasPage_setNextField(struct TextAtlasPage *p, struct TextAtlasPage *next)
{
    if (p)
        (*p).next = next;
}
;;SETTER
static fn TextAtlasPage_setCursorFields(struct TextAtlasPage *p, u32 penX, u32 penY, u32 rowH) {
    if (!p)
        return;
    (*p).penX = penX;
    (*p).penY = penY;
    (*p).rowH = rowH;
}
;;SETTER
static fn TextAtlasPage_initFields(struct TextAtlasPage *p, GraphicsImage img, u8 *px, u32 idx) {
    if (!p)
        return;
    (*p).image = img;
    (*p).pixels = px;
    (*p).penX = TEXT_ATLAS_SHELF_PAD;
    (*p).penY = TEXT_ATLAS_SHELF_PAD;
    (*p).rowH = 0u;
    (*p).pageIndex = idx;
    (*p).next = nullptr;
}

;;GETTER
private GlyphPrim *TextBatch_itemsField(TextBatch b)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).items;
}

;;SETTER
private fn TextBatch_setItemsField(TextBatch b, GlyphPrim *p)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).items = p;
}

;;GETTER
private u32 TextBatch_countField(TextBatch b)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).count;
}

;;SETTER
private fn TextBatch_setCountField(TextBatch b, u32 n)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).count = n;
}

;;GETTER
private u32 TextBatch_capField(TextBatch b)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).capacity;
}

;;SETTER
private fn TextBatch_setCapField(TextBatch b, u32 n)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).capacity = n;
}

;;GETTER
private CollageClip TextBatch_clipField(TextBatch b)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return CollageClip_0();

    return (*x).activeClip;
}

;;SETTER
private fn TextBatch_setClipField(TextBatch b, CollageClip clip)
{
    TextBatchData *x = b.pointer;

    if (!x || x == FREED)
        return;

    (*x).activeClip = clip;
}

/** ---------------------------------------------------------------- Chained 512x512 Shelf Pages */

private struct TextAtlasPage *textAtlasAppendPage(TextAtlas atlas) {
    if (!atlas.pointer || atlas.pointer == FREED)
        return nullptr;
    Graphics g = TextAtlas_graphicsField(atlas);
    CompositorArena arena = TextAtlas_arenaField(atlas);
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED)
        return nullptr;

    (discard) Graphics_attachPool(g, ImageArena_pool(arena));
    GraphicsImage img = GraphicsImage(
        g, arena, TEXT_ATLAS_PAGE_SIZE, TEXT_ATLAS_PAGE_SIZE, PIXEL_FORMAT_R8_UNORM);
    if (!GraphicsImage_isValid(&img))
        return nullptr;
    u8 *px = (u8*) ImageMemory_map(ImageArena_pool(arena), GraphicsImage_data(&img));
    if (!px)
        return nullptr;
    memset(px, 0, (bytes) GraphicsImage_strideBytes(&img) * (bytes) GraphicsImage_height(&img));

    struct TextAtlasPage *page = (struct TextAtlasPage*) MemoryArena_alloc(
        Compositor_arena(), 0, sizeof(struct TextAtlasPage));
    if (!page)
        return nullptr;
    u32 idx = TextAtlas_pageCountField(atlas);
    TextAtlasPage_initFields(page, img, px, idx);

    struct TextAtlasPage *last = TextAtlas_lastPageField(atlas);
    if (last)
        TextAtlasPage_setNextField(last, page);
    else
        TextAtlas_setFirstPageField(atlas, page);
    TextAtlas_setLastPageField(atlas, page);
    TextAtlas_setPageCountField(atlas, idx + 1u);
    return page;
}

private bool textAtlasPackBitmap(TextAtlas atlas, const u8 *bitmap, u32 gw, u32 gh,
                                u32 *outX, u32 *outY, u32 *outPageIndex) {
    if (!atlas.pointer || atlas.pointer == FREED || !bitmap || gw == 0u || gh == 0u ||
        gw + TEXT_ATLAS_SHELF_PAD * 2u > TEXT_ATLAS_PAGE_SIZE ||
        gh + TEXT_ATLAS_SHELF_PAD * 2u > TEXT_ATLAS_PAGE_SIZE) {
        return false;
    }

    struct TextAtlasPage *page = TextAtlas_lastPageField(atlas);
    if (!page)
        page = textAtlasAppendPage(atlas);
    if (!page)
        return false;

    u32 penX = TextAtlasPage_penXField(page);
    u32 penY = TextAtlasPage_penYField(page);
    u32 rowH = TextAtlasPage_rowHField(page);

    if (penX + gw + TEXT_ATLAS_SHELF_PAD > TEXT_ATLAS_PAGE_SIZE) {
        penX = TEXT_ATLAS_SHELF_PAD;
        penY += rowH + TEXT_ATLAS_SHELF_PAD;
        rowH = 0u;
    }
    if (penY + gh + TEXT_ATLAS_SHELF_PAD > TEXT_ATLAS_PAGE_SIZE) {
        page = textAtlasAppendPage(atlas);
        if (!page)
            return false;
        penX = TextAtlasPage_penXField(page);
        penY = TextAtlasPage_penYField(page);
        rowH = TextAtlasPage_rowHField(page);
    }

    u8 *dstPx = TextAtlasPage_pixelsField(page);
    const GraphicsImage *img = TextAtlasPage_imageField(page);
    u32 stride = GraphicsImage_strideBytes(img);
    for (u32 y = 0u; y < gh; y++) {
        memcpy(dstPx + (bytes) (penY + y) * (bytes) stride + (bytes) penX,
               bitmap + (bytes) y * (bytes) gw,
               (bytes) gw);
    }

    if (outX)
        *outX = penX;
    if (outY)
        *outY = penY;
    if (outPageIndex)
        *outPageIndex = TextAtlasPage_indexField(page);

    penX += gw + TEXT_ATLAS_SHELF_PAD;
    if (gh > rowH)
        rowH = gh;
    TextAtlasPage_setCursorFields(page, penX, penY, rowH);
    return true;
}

private bool textAtlasResolveGlyphId(TextAtlas atlas, u32 glyphId, GlyphMetrics *outMetrics) {
    if (!atlas.pointer || atlas.pointer == FREED || !outMetrics)
        return false;
    struct TextGlyphCacheEntry *cache = TextAtlas_cacheMut(atlas);
    u32 slot = (glyphId * 2654435761u) & (TEXT_GLYPH_CACHE_CAP - 1u);
    for (u32 probe = 0u; probe < TEXT_GLYPH_CACHE_CAP; probe++) {
        u32 idx = (slot + probe) & (TEXT_GLYPH_CACHE_CAP - 1u);
        if (!cache[idx].occupied) {
            u8 scratch[TEXT_GLYPH_SCRATCH_MAX * TEXT_GLYPH_SCRATCH_MAX];
            u32 gw = 0u;
            u32 gh = 0u;
            f32 bx = 0.0f;
            f32 by = 0.0f;
            f32 adv = 0.0f;
            if (!Compositor_textRasterizeGlyphId(
                    TextAtlas_platformFontField(atlas), glyphId,
                    scratch, TEXT_GLYPH_SCRATCH_MAX, TEXT_GLYPH_SCRATCH_MAX,
                    &gw, &gh, &bx, &by, &adv)) {
                return false;
            }
            GlyphMetrics m;
            memset(&m, 0, sizeof(m));
            m.advanceX = adv;
            if (gw > 0u && gh > 0u) {
                u32 px = 0u;
                u32 py = 0u;
                u32 pIdx = 0u;
                if (!textAtlasPackBitmap(atlas, scratch, gw, gh, &px, &py, &pIdx))
                    return false;
                m.u0 = (f32) px;
                m.v0 = (f32) py;
                m.width = (f32) gw;
                m.height = (f32) gh;
                m.bearingX = bx;
                m.bearingY = by;
                m.pageIndex = pIdx;
            }
            cache[idx].glyphId = glyphId;
            cache[idx].occupied = true;
            cache[idx].metrics = m;
            *outMetrics = m;
            return true;
        }
        if (cache[idx].glyphId == glyphId) {
            *outMetrics = cache[idx].metrics;
            return true;
        }
    }
    return false;
}

/** ---------------------------------------------------------------- TextAtlas */

;;CONSTRUCTOR
TextAtlas TextAtlas_5(Graphics g, CompositorArena arena,
                      string family, f32 pixelHeight, bool bold) {
    TextAtlas empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED)
        return empty;

    TextAtlasData *data = (TextAtlasData*) MemoryArena_alloc(Compositor_arena(), TYPE_BYTE_ARRAY, sizeof(TextAtlasData));
    if (!data)
        return empty;
    memset(data, 0, sizeof(TextAtlasData));
    TextAtlas atlas;
    atlas.id = TYPE_BYTE_ARRAY;
    atlas.pointer = data;
    TextAtlas_setGraphicsField(atlas, g);
    TextAtlas_setArenaField(atlas, arena);

    f32 asc = 0.0f;
    f32 desc = 0.0f;
    f32 lh = 0.0f;
    any fontHandle = Compositor_textFontCreate(family, pixelHeight, bold, &asc, &desc, &lh);
    TextAtlas_setPlatformFontField(atlas, fontHandle);

    if (fontHandle != nullptr) {
        if (!Compositor_textFillAsciiAdvances(fontHandle, TextAtlas_glyphsMut(atlas))) {
            TextAtlas_destroy(&atlas);
            return empty;
        }
        TextAtlas_setMetricsFields(atlas, asc, desc, lh);
        return atlas;
    }

    struct TextAtlasPage *page0 = textAtlasAppendPage(atlas);
    if (!page0) {
        TextAtlas_destroy(&atlas);
        return empty;
    }

    bool ok = Compositor_textRasterizeAscii(
        family, pixelHeight, bold,
        TextAtlasPage_pixelsField(page0),
        TEXT_ATLAS_PAGE_SIZE, TEXT_ATLAS_PAGE_SIZE,
        GraphicsImage_strideBytes(TextAtlasPage_imageField(page0)),
        TextAtlas_glyphsMut(atlas), &asc, &desc, &lh);
    if (!ok) {
        TextAtlas_destroy(&atlas);
        return empty;
    }

    u32 maxBottom = TEXT_ATLAS_SHELF_PAD;
    for (u32 i = 0u; i < 95u; i++) {
        GlyphMetrics gm = TextAtlas_glyphAt(atlas, i);
        if (gm.height > 0.0f) {
            u32 bottom = (u32) (gm.v0 + gm.height) + TEXT_ATLAS_SHELF_PAD;
            if (bottom > maxBottom)
                maxBottom = bottom;
        }
    }
    TextAtlasPage_setCursorFields(page0, TEXT_ATLAS_SHELF_PAD, maxBottom, 0u);
    TextAtlas_setMetricsFields(atlas, asc, desc, lh);
    return atlas;
}

;;DECONSTRUCT
fn TextAtlas_destroy(TextAtlas *atlas) {
    if (!atlas)
        return;
    TextAtlas handle = *atlas;
    if (!handle.pointer || handle.pointer == FREED)
        return;
    any fontHandle = TextAtlas_platformFontField(handle);
    if (fontHandle)
        Compositor_textFontDestroy(fontHandle);
    CompositorArena arena = TextAtlas_arenaField(handle);
    struct TextAtlasPage *cur = TextAtlas_firstPageField(handle);
    while (cur) {
        struct TextAtlasPage *next = TextAtlasPage_nextField(cur);
        const GraphicsImage *img = TextAtlasPage_imageField(cur);
        if (arena.pointer && arena.pointer != FREED && GraphicsImage_isValid(img))
            ImageArena_free(arena, GraphicsImage_data(img));
        MemoryArena_free(Compositor_arena(), cur);
        cur = next;
    }
    Object_free(*atlas);
}

const GraphicsImage *TextAtlas_image(TextAtlas atlas) {
    return TextAtlas_pageImage(atlas, 0u);
}

/**
 * Returns the GraphicsImage for a specific page in the chained 512x512 atlas.
 * @param atlas     TextAtlas instance
 * @param pageIndex 0-based page index
 * @return pointer to page GraphicsImage, or nullptr if out of range
 */
const GraphicsImage *TextAtlas_pageImage(TextAtlas atlas, u32 pageIndex) {
    struct TextAtlasPage *cur = TextAtlas_firstPageField(atlas);
    while (cur) {
        if (TextAtlasPage_indexField(cur) == pageIndex)
            return TextAtlasPage_imageField(cur);
        cur = TextAtlasPage_nextField(cur);
    }
    return nullptr;
}

/**
 * Returns the number of chained 512x512 R8 pages currently allocated by atlas.
 * @param atlas TextAtlas instance
 * @return page count
 */
u32 TextAtlas_pageCount(TextAtlas atlas) {
    return TextAtlas_pageCountField(atlas);
}

f32 TextAtlas_ascent(TextAtlas atlas) {
    return TextAtlas_ascentField(atlas);
}

f32 TextAtlas_descent(TextAtlas atlas) {
    return TextAtlas_descentField(atlas);
}

f32 TextAtlas_lineHeight(TextAtlas atlas) {
    return TextAtlas_lineHeightField(atlas);
}

/**
 * Returns the horizontal advance width of a printable ASCII glyph in pixels.
 * @param atlas baked TextAtlas
 * @param ch    ASCII character
 * @return advance width in pixels, or 0.0 for non-printable characters
 */
f32 TextAtlas_glyphAdvance(TextAtlas atlas, utf8 ch) {
    u8 c = (u8) ch;
    if (!atlas.pointer || atlas.pointer == FREED || c < 32u || c > 126u)
        return 0.0f;
    return TextAtlas_glyphAt(atlas, (u32) (c - 32u)).advanceX;
}

/**
 * Measures the horizontal pixel width of text[start..end).
 * @param atlas baked TextAtlas
 * @param text  source UTF-8/ASCII string
 * @param start inclusive start byte offset
 * @param end   exclusive end byte offset
 * @return total horizontal advance in pixels
 */
f32 TextAtlas_measureRange(TextAtlas atlas, string text, bytes start, bytes end) {
    if (!atlas.pointer || atlas.pointer == FREED || !text || end <= start)
        return 0.0f;
    f32 w = 0.0f;
    for (bytes i = start; i < end && text[i] != '\0'; i++)
        w += TextAtlas_glyphAdvance(atlas, text[i]);
    return w;
}

/**
 * Maps a local X pixel coordinate along text[start..end) to the nearest
 * character boundary index in [start, end] using glyph midpoints.
 * @param atlas baked TextAtlas
 * @param text  source UTF-8/ASCII string
 * @param start inclusive start byte offset
 * @param end   exclusive end byte offset
 * @param x     local X coordinate relative to start of the line
 * @return nearest character byte index in [start, end]
 */
bytes TextAtlas_hitIndex(TextAtlas atlas, string text, bytes start, bytes end, f32 x) {
    if (!atlas.pointer || atlas.pointer == FREED || !text || end <= start || x <= 0.0f)
        return start;
    f32 pen = 0.0f;
    bytes i = start;
    while (i < end && text[i] != '\0') {
        f32 adv = TextAtlas_glyphAdvance(atlas, text[i]);
        if (x < pen + adv * 0.5f)
            return i;
        pen += adv;
        i = i + 1u;
    }
    return i;
}

fn TextAtlas_measure(TextAtlas atlas, string text, f32 *outW, f32 *outH) {
    f32 w = 0.0f;
    f32 h = TextAtlas_lineHeightField(atlas);
    if (atlas.pointer && atlas.pointer != FREED && text) {
        for (bytes i = 0u; text[i] != '\0'; i++)
            w += TextAtlas_glyphAdvance(atlas, text[i]);
    }
    if (outW)
        *outW = w;
    if (outH)
        *outH = h;
}

/** ---------------------------------------------------------------- TextBatch */

;;CONSTRUCTOR
TextBatch TextBatch_1(u32 initialCapacity) {
    TextBatch empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    u32 cap = initialCapacity > 0u ? initialCapacity : TEXT_DEFAULT_CAP;
    TextBatchData *data = (TextBatchData*) MemoryArena_alloc(Compositor_arena(), TYPE_BYTE_ARRAY, sizeof(TextBatchData));
    if (!data)
        return empty;
    memset(data, 0, sizeof(TextBatchData));
    TextBatch b;
    b.id = TYPE_BYTE_ARRAY;
    b.pointer = data;

    GlyphPrim *items = (GlyphPrim*) MemoryArena_alloc(
        Compositor_arena(), 0, (bytes) cap * sizeof(GlyphPrim));
    if (!items) {
        Object_free(b);
        return empty;
    }
    TextBatch_setItemsField(b, items);
    TextBatch_setCapField(b, cap);
    TextBatch_setCountField(b, 0u);
    return b;
}

;;DECONSTRUCT
fn TextBatch_destroy(TextBatch *batch) {
    if (!batch)
        return;
    TextBatch handle = *batch;
    if (!handle.pointer || handle.pointer == FREED)
        return;
    if (TextBatch_itemsField(handle))
        MemoryArena_free(Compositor_arena(), TextBatch_itemsField(handle));
    Object_free(*batch);
}

fn TextBatch_reset(TextBatch batch)
{
    TextBatch_setCountField(batch, 0u);
    TextBatch_setClipField(batch, CollageClip_0());
}

fn TextBatch_setClip(TextBatch batch, CollageClip clip)
{
    TextBatch_setClipField(batch, clip);
}

fn TextBatch_clearClip(TextBatch batch)
{
    TextBatch_setClipField(batch, CollageClip_0());
}

u32 TextBatch_count(TextBatch batch) {
    return TextBatch_countField(batch);
}

private bool textBatchPushPrim(TextBatch batch, GlyphPrim prim) {
    if (!batch.pointer || batch.pointer == FREED)
        return false;
    u32 n = TextBatch_countField(batch);
    u32 cap = TextBatch_capField(batch);
    if (n == cap) {
        u32 nextCap = cap > 0u ? cap * 2u : TEXT_DEFAULT_CAP;
        GlyphPrim *grown = (GlyphPrim*) MemoryArena_realloc(
            Compositor_arena(), TextBatch_itemsField(batch), (bytes) nextCap * sizeof(GlyphPrim));
        if (!grown)
            return false;
        TextBatch_setItemsField(batch, grown);
        TextBatch_setCapField(batch, nextCap);
    }
    CollageClip activeClip = TextBatch_clipField(batch);
    if ((activeClip.flags & COLLAGE_CLIP_ACTIVE) != 0u &&
        (activeClip.flags & (COLLAGE_CLIP_ROUNDED | COLLAGE_CLIP_MATRIX)) != 0u) {
        prim.clipLocalX = activeClip.bounds.x;
        prim.clipLocalY = activeClip.bounds.y;
        prim.clipLocalW = activeClip.bounds.width;
        prim.clipLocalH = activeClip.bounds.height;
        prim.clipRadiusTL = activeClip.radius.topLeft;
        prim.clipRadiusTR = activeClip.radius.topRight;
        prim.clipRadiusBR = activeClip.radius.bottomRight;
        prim.clipRadiusBL = activeClip.radius.bottomLeft;
        if ((activeClip.flags & COLLAGE_CLIP_ROUNDED) != 0u)
            prim.flags |= GLYPH_PRIM_CLIP_ROUNDED;

        if ((activeClip.flags & COLLAGE_CLIP_MATRIX) != 0u) {
            prim.flags |= GLYPH_PRIM_CLIP_MATRIX;
            for (u32 ci = 0u; ci < 9u; ci++)
                prim.clipInvH[ci] = activeClip.invH[ci];
        }
    }
    TextBatch_itemsField(batch)[n] = prim;
    TextBatch_setCountField(batch, n + 1u);
    return true;
}

/**
 * Fallback pair detector used only when CoreText shaping is unavailable.
 * @param a first character
 * @param b second character
 * @return true when (a, b) forms a recognized ligature pair
 */
static bool textIsLigaturePair(utf8 a, utf8 b) {
    if (a == 'f' && (b == 'i' || b == 'l' || b == 'f'))
        return true;
    if ((a == '=' && b == '=') || (a == '!' && b == '=') ||
        (a == '<' && b == '=') || (a == '>' && b == '=') ||
        (a == ':' && b == ':') || (a == '&' && b == '&') ||
        (a == '|' && b == '|')) {
        return true;
    }
    return false;
}

/**
 * Pushes glyph quads for text[start..end) into batch using CoreText shaping
 * first (supporting 2- and 3-character ligatures via CTLineCreateWithAttributedString
 * and packing on-demand glyphs into chained 512x512 R8 shelf pages), falling
 * back to the ASCII table only when CoreText is unavailable.
 * @param batch     destination TextBatch
 * @param atlas     chained TextAtlas
 * @param x         starting X in target pixels
 * @param y         line top Y in target pixels
 * @param text      source string
 * @param start     inclusive start byte offset
 * @param end       exclusive end byte offset
 * @param ligatures true to enable CoreText ligatures (including 3-char ligatures)
 * @param colorRGBA packed RGBA8 text color
 * @param clip      clip rectangle in target pixels (empty disables clip)
 * @return true on success, false on invalid arguments or allocation failure
 */
static bool textPushRangeInternal(TextBatch batch, TextAtlas atlas,
                                f32 x, f32 y, string text, bytes start, bytes end,
                                bool ligatures, u32 colorRGBA,
                                f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                f32 perspective, f32 pivotX, f32 pivotY,
                                const f32 h[9], Rect clip) {
    if (!batch.pointer || batch.pointer == FREED || !atlas.pointer || atlas.pointer == FREED || !text)
        return false;
    if (end <= start)
        return true;

    f32 baselineY = y + TextAtlas_ascentField(atlas);
    f32 cx0 = clip.width > 0.0f ? clip.x : 0.0f;
    f32 cy0 = clip.height > 0.0f ? clip.y : 0.0f;
    f32 cx1 = clip.width > 0.0f ? clip.x + clip.width : 0.0f;
    f32 cy1 = clip.height > 0.0f ? clip.y + clip.height : 0.0f;

    any fontHandle = TextAtlas_platformFontField(atlas);
    if (fontHandle != nullptr) {
        ShapedGlyph shaped[TEXT_SHAPE_MAX_RUN];
        u32 shapedCount = Compositor_textShapeRun(
            fontHandle, text, start, end, ligatures, shaped, TEXT_SHAPE_MAX_RUN);
        if (shapedCount > 0u) {
            for (u32 i = 0u; i < shapedCount; i++) {
                GlyphMetrics m;
                if (!textAtlasResolveGlyphId(atlas, shaped[i].glyphId, &m))
                    continue;
                if (m.width <= 0.0f || m.height <= 0.0f)
                    continue;
                GlyphPrim prim;
                memset(&prim, 0, sizeof(GlyphPrim));
                prim.x = floorf(x + shaped[i].xPos + m.bearingX + 0.5f);
                prim.y = floorf(baselineY - shaped[i].yPos - m.bearingY + 0.5f);
                prim.width = m.width;
                prim.height = m.height;
                prim.uvX = m.u0;
                prim.uvY = m.v0;
                prim.uvW = m.width;
                prim.uvH = m.height;
                prim.clipX0 = cx0;
                prim.clipY0 = cy0;
                prim.clipX1 = cx1;
                prim.clipY1 = cy1;
                prim.colorRGBA = colorRGBA;
                prim.pageIndex = m.pageIndex;
                prim.rotationRad = rotZRad;
                prim.pivotX = pivotX;
                prim.pivotY = pivotY;
                prim.rotXRad = rotXRad;
                prim.rotYRad = rotYRad;
                prim.perspective = perspective;
                if (h) {
                    prim.flags = GLYPH_PRIM_MATRIX;
                    for (u32 k = 0u; k < 9u; k++)
                        prim.h[k] = h[k];
                }
                if (!textBatchPushPrim(batch, prim))
                    return false;
            }
            return true;
        }
    }

    f32 penX = x;
    for (bytes i = start; i < end && text[i] != '\0'; i++) {
        u8 c = (u8) text[i];
        if (c < 32u || c > 126u)
            continue;
        GlyphMetrics m = TextAtlas_glyphAt(atlas, (u32) (c - 32u));
        if (m.width > 0.0f && m.height > 0.0f) {
            GlyphPrim prim;
            memset(&prim, 0, sizeof(GlyphPrim));
            prim.x = floorf(penX + m.bearingX + 0.5f);
            prim.y = floorf(baselineY - m.bearingY + 0.5f);
            prim.width = m.width;
            prim.height = m.height;
            prim.uvX = m.u0;
            prim.uvY = m.v0;
            prim.uvW = m.width;
            prim.uvH = m.height;
            prim.clipX0 = cx0;
            prim.clipY0 = cy0;
            prim.clipX1 = cx1;
            prim.clipY1 = cy1;
            prim.colorRGBA = colorRGBA;
            prim.pageIndex = m.pageIndex;
            prim.rotationRad = rotZRad;
            prim.pivotX = pivotX;
            prim.pivotY = pivotY;
            prim.rotXRad = rotXRad;
            prim.rotYRad = rotYRad;
            prim.perspective = perspective;
            if (h) {
                prim.flags = GLYPH_PRIM_MATRIX;
                for (u32 k = 0u; k < 9u; k++)
                    prim.h[k] = h[k];
            }
            if (!textBatchPushPrim(batch, prim))
                return false;
        }
        f32 adv = m.advanceX;
        if (ligatures && (i + 1u < end) && text[i + 1u] != '\0' &&
            textIsLigaturePair(text[i], text[i + 1u])) {
            adv *= 0.86f;
        }
        penX += adv;
    }
    return true;
}

bool TextBatch_pushTextRangeTransform(TextBatch batch, TextAtlas atlas,
                                      f32 x, f32 y, string text, bytes start, bytes end,
                                      bool ligatures, u32 colorRGBA,
                                      f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                      f32 perspective, f32 pivotX, f32 pivotY, Rect clip) {
    return textPushRangeInternal(batch, atlas, x, y, text, start, end,
                                 ligatures, colorRGBA, rotXRad, rotYRad, rotZRad,
                                 perspective, pivotX, pivotY, nullptr, clip);
}

bool TextBatch_pushTextRangeMatrix(TextBatch batch, TextAtlas atlas,
                                   f32 x, f32 y, string text, bytes start, bytes end,
                                   bool ligatures, u32 colorRGBA,
                                   const f32 h[9], Rect clip) {
    return textPushRangeInternal(batch, atlas, x, y, text, start, end,
                                 ligatures, colorRGBA, 0.0f, 0.0f, 0.0f,
                                 0.0f, 0.0f, 0.0f, h, clip);
}

bool TextBatch_pushTextRangeRotated(TextBatch batch, TextAtlas atlas,
                                    f32 x, f32 y, string text, bytes start, bytes end,
                                    bool ligatures, u32 colorRGBA,
                                    f32 rotationRad, f32 pivotX, f32 pivotY, Rect clip) {
    return TextBatch_pushTextRangeTransform(batch, atlas, x, y, text, start, end,
                                            ligatures, colorRGBA, 0.0f, 0.0f, rotationRad,
                                            0.0f, pivotX, pivotY, clip);
}

bool TextBatch_pushTextRange(TextBatch batch, TextAtlas atlas,
                             f32 x, f32 y, string text, bytes start, bytes end,
                             bool ligatures, u32 colorRGBA, Rect clip) {
    return TextBatch_pushTextRangeRotated(batch, atlas, x, y, text, start, end,
                                          ligatures, colorRGBA, 0.0f, 0.0f, 0.0f, clip);
}

bool TextBatch_pushText(TextBatch batch, TextAtlas atlas,
                        f32 x, f32 y, string text, u32 colorRGBA, Rect clip) {
    if (!text)
        return false;
    return TextBatch_pushTextRange(batch, atlas, x, y, text, 0u, strlen(text), false, colorRGBA, clip);
}

/** ---------------------------------------------------------------- GPU & software-uma render */

static f32 textSrgbToLin(f32 c) {
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static f32 textLinToSrgb(f32 c) {
    if (c < 0.0f)
        c = 0.0f;
    if (c > 1.0f)
        c = 1.0f;
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static u8 textToByte(f32 v) {
    if (v <= 0.0f)
        return 0u;
    if (v >= 1.0f)
        return 255u;
    return (u8) (v * 255.0f + 0.5f);
}

static bool textIsSoftwareDriver(string name) {
    return name && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

static bool textInvertH3(const f32 h[9], f32 inv[9]) {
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

private bool textRenderSoftware(TextBatch batch, TextAtlas atlas,
                                ImagePool dstPool, ImagePool atlasPool,
                                Image *target) {
    const GraphicsImage *dstGi = Image_asGraphicsConst(target);
    if (!dstGi)
        return false;

    u8 *dstPx = (u8*) ImageMemory_map(dstPool, GraphicsImage_data(dstGi));
    if (!dstPx && atlasPool.pointer && atlasPool.pointer != FREED)
        dstPx = (u8*) ImageMemory_map(atlasPool, GraphicsImage_data(dstGi));
    if (!dstPx)
        return false;

    u32 dstW = Image_width(target);
    u32 dstH = Image_height(target);
    u32 dstStride = Image_strideBytes(target);

    u32 count = TextBatch_countField(batch);
    const GlyphPrim *items = TextBatch_itemsField(batch);
    for (u32 i = 0u; i < count; i++) {
        GlyphPrim g = items[i];
        const GraphicsImage *aImg = TextAtlas_pageImage(atlas, g.pageIndex);
        if (!aImg)
            continue;
        ImagePool primaryAtlasPool = (atlasPool.pointer && atlasPool.pointer != FREED) ? atlasPool : dstPool;
        const u8 *atlasPx = (const u8*) ImageMemory_map(primaryAtlasPool, GraphicsImage_data(aImg));
        if (!atlasPx && dstPool.pointer && dstPool.pointer != FREED)
            atlasPx = (const u8*) ImageMemory_map(dstPool, GraphicsImage_data(aImg));
        if (!atlasPx)
            continue;
        u32 atlasW = GraphicsImage_width(aImg);
        u32 atlasH = GraphicsImage_height(aImg);
        u32 atlasStride = GraphicsImage_strideBytes(aImg);

        bool hasMatrix = (g.flags & GLYPH_PRIM_MATRIX) != 0u;
        f32 invH[9];
        if (hasMatrix && !textInvertH3(g.h, invH))
            continue;
        bool has3D = !hasMatrix && (fabsf(g.rotXRad) > 1e-5f || fabsf(g.rotYRad) > 1e-5f);
        bool hasRot = !hasMatrix && (has3D || fabsf(g.rotationRad) > 1e-5f);
        f32 cosR = (!has3D && hasRot) ? cosf(g.rotationRad) : 1.0f;
        f32 sinR = (!has3D && hasRot) ? sinf(g.rotationRad) : 0.0f;
        f32 cx3 = cosf(g.rotXRad);
        f32 sx3 = sinf(g.rotXRad);
        f32 cy3 = cosf(g.rotYRad);
        f32 sy3 = sinf(g.rotYRad);
        f32 cz3 = cosf(g.rotationRad);
        f32 sz3 = sinf(g.rotationRad);
        f32 r00 = cy3 * cz3;
        f32 r01 = sx3 * sy3 * cz3 - cx3 * sz3;
        f32 r02 = cx3 * sy3 * cz3 + sx3 * sz3;
        f32 r10 = cy3 * sz3;
        f32 r11 = sx3 * sy3 * sz3 + cx3 * cz3;
        f32 r12 = cx3 * sy3 * sz3 - sx3 * cz3;
        f32 r20 = -sy3;
        f32 r21 = sx3 * cy3;
        f32 r22 = cx3 * cy3;
        f32 persp = g.perspective > 1.0f ? g.perspective : 900.0f;
        i32 x0 = (i32) floorf(g.x);
        i32 y0 = (i32) floorf(g.y);
        i32 x1 = (i32) ceilf(g.x + g.width);
        i32 y1 = (i32) ceilf(g.y + g.height);
        if (hasMatrix || hasRot) {
            f32 cornersX[4];
            f32 cornersY[4];
            cornersX[0] = g.x;
            cornersY[0] = g.y;
            cornersX[1] = g.x + g.width;
            cornersY[1] = g.y;
            cornersX[2] = g.x + g.width;
            cornersY[2] = g.y + g.height;
            cornersX[3] = g.x;
            cornersY[3] = g.y + g.height;
            f32 minX = 1e9f;
            f32 minY = 1e9f;
            f32 maxX = -1e9f;
            f32 maxY = -1e9f;
            for (u32 c = 0u; c < 4u; c++) {
                f32 wx = cornersX[c];
                f32 wy = cornersY[c];
                if (hasMatrix) {
                    f32 hx = g.h[0] * wx + g.h[1] * wy + g.h[2];
                    f32 hy = g.h[3] * wx + g.h[4] * wy + g.h[5];
                    f32 hw = g.h[6] * wx + g.h[7] * wy + g.h[8];
                    if (hw < 1e-3f)
                        hw = 1e-3f;
                    wx = hx / hw;
                    wy = hy / hw;
                } else {
                    f32 rx = cornersX[c] - g.pivotX;
                    f32 ry = cornersY[c] - g.pivotY;
                    wx = g.pivotX + rx * cosR - ry * sinR;
                    wy = g.pivotY + rx * sinR + ry * cosR;
                    if (has3D) {
                        f32 px3 = r00 * rx + r01 * ry;
                        f32 py3 = r10 * rx + r11 * ry;
                        f32 pz3 = r20 * rx + r21 * ry;
                        f32 denom = persp - pz3;
                        if (denom < 1.0f)
                            denom = 1.0f;
                        f32 invW = persp / denom;
                        wx = g.pivotX + px3 * invW;
                        wy = g.pivotY + py3 * invW;
                    }
                }
                if (wx < minX)
                    minX = wx;
                if (wy < minY)
                    minY = wy;
                if (wx > maxX)
                    maxX = wx;
                if (wy > maxY)
                    maxY = wy;
            }
            x0 = (i32) floorf(minX);
            y0 = (i32) floorf(minY);
            x1 = (i32) ceilf(maxX);
            y1 = (i32) ceilf(maxY);
        }
        if (x0 < 0)
            x0 = 0;
        if (y0 < 0)
            y0 = 0;
        if (x1 > (i32) dstW)
            x1 = (i32) dstW;
        if (y1 > (i32) dstH)
            y1 = (i32) dstH;

        f32 sr = textSrgbToLin((f32) ColorRGBA_red(g.colorRGBA) / 255.0f);
        f32 sg = textSrgbToLin((f32) ColorRGBA_green(g.colorRGBA) / 255.0f);
        f32 sb = textSrgbToLin((f32) ColorRGBA_blue(g.colorRGBA) / 255.0f);
        f32 saBase = (f32) ColorRGBA_alpha(g.colorRGBA) / 255.0f;

        for (i32 py = y0; py < y1; py++) {
            for (i32 px = x0; px < x1; px++) {
                f32 fx = (f32) px + 0.5f;
                f32 fy = (f32) py + 0.5f;
                if (g.clipX1 > g.clipX0 && g.clipY1 > g.clipY0) {
                    if (fx < g.clipX0 || fx > g.clipX1 || fy < g.clipY0 || fy > g.clipY1)
                        continue;
                }
                f32 lx = fx;
                f32 ly = fy;
                if (hasMatrix) {
                    f32 hx = invH[0] * fx + invH[1] * fy + invH[2];
                    f32 hy = invH[3] * fx + invH[4] * fy + invH[5];
                    f32 hw = invH[6] * fx + invH[7] * fy + invH[8];
                    if (fabsf(hw) < 1e-5f)
                        continue;
                    lx = hx / hw;
                    ly = hy / hw;
                } else if (has3D) {
                    f32 u = fx - g.pivotX;
                    f32 v = fy - g.pivotY;
                    f32 denom = r22 * persp - r02 * u - r12 * v;
                    if (fabsf(denom) < 1e-4f)
                        continue;
                    f32 t = (r22 * persp) / denom;
                    if (t <= 0.0f)
                        continue;
                    f32 wx = t * u;
                    f32 wy = t * v;
                    f32 wz = persp * (1.0f - t);
                    lx = g.pivotX + r00 * wx + r10 * wy + r20 * wz;
                    ly = g.pivotY + r01 * wx + r11 * wy + r21 * wz;
                } else if (hasRot) {
                    f32 dx = fx - g.pivotX;
                    f32 dy = fy - g.pivotY;
                    lx = g.pivotX + dx * cosR + dy * sinR;
                    ly = g.pivotY - dx * sinR + dy * cosR;
                }
                if (lx < g.x || lx >= g.x + g.width || ly < g.y || ly >= g.y + g.height)
                    continue;
                i32 ax = (i32) (g.uvX + (lx - g.x));
                i32 ay = (i32) (g.uvY + (ly - g.y));
                if (ax < 0 || ay < 0 || ax >= (i32) atlasW || ay >= (i32) atlasH)
                    continue;

                f32 cov = (f32) atlasPx[(bytes) ay * (bytes) atlasStride + (bytes) ax] / 255.0f;
                f32 sa = saBase * cov;
                if (sa <= 1e-4f)
                    continue;

                u8 *p = dstPx + (bytes) py * (bytes) dstStride + (bytes) px * 4u;
                f32 da = (f32) p[3] / 255.0f;
                f32 dr = textSrgbToLin((f32) p[0] / 255.0f) * da;
                f32 dg = textSrgbToLin((f32) p[1] / 255.0f) * da;
                f32 db = textSrgbToLin((f32) p[2] / 255.0f) * da;

                f32 inv = 1.0f - sa;
                f32 oa = sa + da * inv;
                f32 orr = sr * sa + dr * inv;
                f32 og = sg * sa + dg * inv;
                f32 ob = sb * sa + db * inv;
                f32 invOa = oa > 1e-6f ? 1.0f / oa : 0.0f;

                p[0] = textToByte(textLinToSrgb(orr * invOa));
                p[1] = textToByte(textLinToSrgb(og * invOa));
                p[2] = textToByte(textLinToSrgb(ob * invOa));
                p[3] = textToByte(oa);
            }
        }
    }
    return true;
}

private any s_textShaderOwnerPtr = nullptr;
private u32 s_textShaderId = 0u;

/**
 * Registers the collage_text.metal hardware render pipeline once per Graphics
 * context and returns the cached shader ID on all subsequent frames.
 * @param g active Graphics context
 * @return non-zero render shader ID on success, or 0 on registration failure
 */
private u32 textEnsureShader(Graphics g) {
    if (s_textShaderOwnerPtr == g.pointer && s_textShaderId != 0u)
        return s_textShaderId;
    static string paths[4] = {
        "vex/graphvex/compositor/shader/msl/collage_text.metal",
        "worktree/vex/graphvex/compositor/shader/msl/collage_text.metal",
        "shader/msl/collage_text.metal",
        "/Users/vexgraph/~v/worktree/vex/graphvex/compositor/shader/msl/collage_text.metal"
    };
    u32 sid = 0u;
    for (u32 i = 0u; i < 4u && sid == 0u; i++)
        sid = Graphics_registerRender(g, paths[i], "collage_text_vert:collage_text_frag");
    if (sid != 0u) {
        s_textShaderOwnerPtr = g.pointer;
        s_textShaderId = sid;
    }
    return sid;
}

/**
 * Renders all queued GlyphPrim quads using the chained 512x512 TextAtlas pages
 * into target, grouping contiguous runs by pageIndex so page 0 takes a single
 * instanced draw call.
 * @param batch  queued TextBatch to render
 * @param atlas  chained glyph alpha atlas
 * @param g      active Graphics context
 * @param arena  per-frame ImageArena for glyph primitive and uniform uploads
 * @param target destination RGBA8 GraphicsImage
 * @return true on success, false on validation, upload, or draw failure
 */
bool TextBatch_render(TextBatch batch, TextAtlas atlas,
                      Graphics g, CompositorArena arena, Image *target) {
    if (!batch.pointer || batch.pointer == FREED ||
        !atlas.pointer || atlas.pointer == FREED ||
        !g.pointer || g.pointer == FREED ||
        !arena.pointer || arena.pointer == FREED ||
        !Image_isValid(target)) {
        return false;
    }
    u32 count = TextBatch_countField(batch);
    if (count == 0u)
        return true;

    ImagePool arenaPool = ImageArena_pool(arena);
    ImagePool atlasPool = ImageArena_pool(TextAtlas_arenaField(atlas));
    if (textIsSoftwareDriver(Graphics_driverName(g))) {
        if (Graphics_pendingCount(g) > 0u && !Graphics_submit(g))
            return false;
        return textRenderSoftware(batch, atlas, Graphics_pool(g), atlasPool, target);
    }

    u32 sid = textEnsureShader(g);
    if (sid == 0u)
        return false;

    (discard) Graphics_attachPool(g, arenaPool);
    if (atlasPool.pointer && atlasPool.pointer != FREED)
        (discard) Graphics_attachPool(g, atlasPool);

    const GlyphPrim *items = TextBatch_itemsField(batch);
    Graphics_setTarget(g, target);

    u32 i = 0u;
    while (i < count) {
        u32 pIdx = items[i].pageIndex;
        u32 runEnd = i + 1u;
        while (runEnd < count && items[runEnd].pageIndex == pIdx)
            runEnd = runEnd + 1u;

        u32 runCount = runEnd - i;
        const GraphicsImage *aImg = TextAtlas_pageImage(atlas, pIdx);
        if (!aImg)
            return false;

        bytes primBytes = (bytes) runCount * sizeof(GlyphPrim);
        vpointer primAddr = ImageArena_alloc(arena, primBytes, IMAGE_MEMORY_DEFAULT_ALIGN);
        vpointer uAddr = ImageArena_alloc(arena, sizeof(TextPassUniform), IMAGE_MEMORY_DEFAULT_ALIGN);
        if (primAddr == 0u || uAddr == 0u)
            return false;

        TextPassUniform u;
        memset(&u, 0, sizeof(TextPassUniform));
        u.dstWidth = Image_width(target);
        u.dstHeight = Image_height(target);
        u.dstStrideBytes = Image_strideBytes(target);
        u.glyphCount = runCount;
        u.atlasWidth = GraphicsImage_width(aImg);
        u.atlasHeight = GraphicsImage_height(aImg);
        u.atlasStrideBytes = GraphicsImage_strideBytes(aImg);

        if (!ImageMemory_write(arenaPool, primAddr, &items[i], primBytes) ||
            !ImageMemory_write(arenaPool, uAddr, &u, sizeof(TextPassUniform))) {
            return false;
        }
        if (!Graphics_drawWithSource(g, sid, GraphicsImage_imageConst(aImg), primAddr, 0u, runCount, uAddr, sizeof(TextPassUniform)))
            return false;
        i = runEnd;
    }
    return true;
}
