/**
 * text/text.c -- GPU glyph-atlas text batch renderer for collage.
 * Metal path uses hardware-instanced quads via Graphics_drawWithSource + collage_text.metal;
 * software-uma fallback performs linear-light premultiplied blending for headless tests.
 */

#include "vex.h"
#include "text/text.h"
#include "nio/compositor_memory.h"

#include <math.h>
#include <string.h>

#define TEXT_DEFAULT_CAP 64u

/**
 * Opaque TextAtlas backing state.
 * GraphicsImage image - R8_UNORM glyph atlas image in VideoArena
 * GlyphMetrics glyphs[95] - printable ASCII metrics table (32..126)
 * f32 ascent - font ascent in pixels
 * f32 descent - font descent in pixels
 * f32 lineHeight - font line height in pixels
 */
struct TextAtlas {
    GraphicsImage image;
    GlyphMetrics glyphs[95];
    f32 ascent;
    f32 descent;
    f32 lineHeight;
};

/**
 * Opaque TextBatch backing storage.
 * GlyphPrim *items - arena-allocated glyph primitive array
 * u32 count - active glyph count
 * u32 capacity - allocated glyph slots
 */
struct TextBatch {
    GlyphPrim *items;
    u32 count;
    u32 capacity;
};

;;DEFINITION
/**
 * GPU glyph-atlas TextAtlas and instanced TextBatch renderer for collage,
 * supporting hardware-instanced draws via collage_text.metal and a
 * linear-light premultiplied software-uma fallback.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASSES: TextAtlas, TextBatch (compositor/text/text.c)
 * ============================================================================
 * ASCII glyph atlas creation/measurement and batched text rendering.
 *
 * FUNCTION REGISTRY:
 *   - TextAtlas_5 / TextAtlas_destroy / image / ascent / descent / lineHeight / measure
 *   - TextBatch_1 / TextBatch_destroy / reset / count / pushText / render
 * ============================================================================
 */

/** ---------------------------------------------------------------- Internal accessors */

;;GETTER
static const GraphicsImage *TextAtlas_imageField(const TextAtlas *a)
{
    return a ? &(*a).image : nullptr;
}
;;SETTER
static fn TextAtlas_setImageField(TextAtlas *a, GraphicsImage img)
{
    if (a)
        (*a).image = img;
}
;;GETTER
static GlyphMetrics *TextAtlas_glyphsMut(TextAtlas *a)
{
    return a ? (*a).glyphs : nullptr;
}
;;GETTER
static GlyphMetrics TextAtlas_glyphAt(const TextAtlas *a, u32 idx) {
    GlyphMetrics z = { 0 };
    return (a && idx < 95u) ? (*a).glyphs[idx] : z;
}
;;GETTER
static f32 TextAtlas_ascentField(const TextAtlas *a)
{
    return a ? (*a).ascent : 0.0f;
}
;;GETTER
static f32 TextAtlas_descentField(const TextAtlas *a)
{
    return a ? (*a).descent : 0.0f;
}
;;GETTER
static f32 TextAtlas_lineHeightField(const TextAtlas *a)
{
    return a ? (*a).lineHeight : 0.0f;
}
;;SETTER
static fn TextAtlas_setMetricsFields(TextAtlas *a, f32 asc, f32 desc, f32 lh) {
    if (!a)
        return;
    (*a).ascent = asc;
    (*a).descent = desc;
    (*a).lineHeight = lh;
}

;;GETTER
static GlyphPrim *TextBatch_itemsField(const TextBatch *b)
{
    return b ? (*b).items : nullptr;
}
;;SETTER
static fn TextBatch_setItemsField(TextBatch *b, GlyphPrim *p)
{
    if (b)
        (*b).items = p;
}
;;GETTER
static u32 TextBatch_countField(const TextBatch *b)
{
    return b ? (*b).count : 0u;
}
;;SETTER
static fn TextBatch_setCountField(TextBatch *b, u32 n)
{
    if (b)
        (*b).count = n;
}
;;GETTER
static u32 TextBatch_capField(const TextBatch *b)
{
    return b ? (*b).capacity : 0u;
}
;;SETTER
static fn TextBatch_setCapField(TextBatch *b, u32 n)
{
    if (b)
        (*b).capacity = n;
}

/** ---------------------------------------------------------------- TextAtlas */

static fn textChooseAtlasExtent(f32 pixelHeight, u32 *outW, u32 *outH) {
    if (pixelHeight <= 28.0f) {
        *outW = 256u;
        *outH = 256u;
    } else if (pixelHeight <= 56.0f) {
        *outW = 512u;
        *outH = 256u;
    } else {
        *outW = 1024u;
        *outH = 512u;
    }
}

;;CONSTRUCTOR
TextAtlas *TextAtlas_5(Graphics *g, VideoArena *arena,
                       string family, f32 pixelHeight, bool bold) {
    if (!g || !arena)
        return nullptr;
    u32 atlasW = 256u;
    u32 atlasH = 256u;
    textChooseAtlasExtent(pixelHeight, &atlasW, &atlasH);
    GraphicsImage img = GraphicsImage(
        g, arena, atlasW, atlasH, PIXEL_FORMAT_R8_UNORM);
    if (!GraphicsImage_isValid(&img))
        return nullptr;

    u8 *px = (u8*) VideoMemory_map(Graphics_pool(g), GraphicsImage_data(&img));
    if (!px)
        return nullptr;

    TextAtlas *atlas = (TextAtlas*) MemoryArena_alloc(Compositor_arena(), 0, sizeof(TextAtlas));
    if (!atlas)
        return nullptr;
    memset(atlas, 0, sizeof(TextAtlas));

    f32 asc = 0.0f;
    f32 desc = 0.0f;
    f32 lh = 0.0f;
    bool ok = collageTextRasterizeAscii(
        family, pixelHeight, bold,
        px, GraphicsImage_width(&img), GraphicsImage_height(&img),
        GraphicsImage_strideBytes(&img),
        TextAtlas_glyphsMut(atlas), &asc, &desc, &lh);
    if (!ok) {
        MemoryArena_free(Compositor_arena(), atlas);
        return nullptr;
    }

    TextAtlas_setImageField(atlas, img);
    TextAtlas_setMetricsFields(atlas, asc, desc, lh);
    return atlas;
}

;;DECONSTRUCT
fn TextAtlas_destroy(TextAtlas *atlas) {
    if (atlas)
        MemoryArena_free(Compositor_arena(), atlas);
}

const GraphicsImage *TextAtlas_image(const TextAtlas *atlas) {
    return TextAtlas_imageField(atlas);
}

f32 TextAtlas_ascent(const TextAtlas *atlas) {
    return TextAtlas_ascentField(atlas);
}

f32 TextAtlas_descent(const TextAtlas *atlas) {
    return TextAtlas_descentField(atlas);
}

f32 TextAtlas_lineHeight(const TextAtlas *atlas) {
    return TextAtlas_lineHeightField(atlas);
}

fn TextAtlas_measure(const TextAtlas *atlas, string text, f32 *outW, f32 *outH) {
    f32 w = 0.0f;
    f32 h = TextAtlas_lineHeightField(atlas);
    if (atlas && text) {
        for (bytes i = 0u; text[i] != '\0'; i++) {
            u8 c = (u8) text[i];
            if (c < 32u || c > 126u)
                continue;
            GlyphMetrics m = TextAtlas_glyphAt(atlas, (u32) (c - 32u));
            w += m.advanceX;
        }
    }
    if (outW)
        *outW = w;
    if (outH)
        *outH = h;
}

/** ---------------------------------------------------------------- TextBatch */

;;CONSTRUCTOR
TextBatch *TextBatch_1(u32 initialCapacity) {
    u32 cap = initialCapacity > 0u ? initialCapacity : TEXT_DEFAULT_CAP;
    TextBatch *b = (TextBatch*) MemoryArena_alloc(Compositor_arena(), 0, sizeof(TextBatch));
    if (!b)
        return nullptr;
    memset(b, 0, sizeof(TextBatch));
    GlyphPrim *items = (GlyphPrim*) MemoryArena_alloc(
        Compositor_arena(), 0, (bytes) cap * sizeof(GlyphPrim));
    if (!items) {
        MemoryArena_free(Compositor_arena(), b);
        return nullptr;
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
    if (TextBatch_itemsField(batch))
        MemoryArena_free(Compositor_arena(), TextBatch_itemsField(batch));
    MemoryArena_free(Compositor_arena(), batch);
}

fn TextBatch_reset(TextBatch *batch) {
    TextBatch_setCountField(batch, 0u);
}

u32 TextBatch_count(const TextBatch *batch) {
    return TextBatch_countField(batch);
}

static bool textBatchPushPrim(TextBatch *batch, GlyphPrim prim) {
    if (!batch)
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
    TextBatch_itemsField(batch)[n] = prim;
    TextBatch_setCountField(batch, n + 1u);
    return true;
}

bool TextBatch_pushText(TextBatch *batch, const TextAtlas *atlas,
                        f32 x, f32 y, string text, u32 colorRGBA, Rect clip) {
    if (!batch || !atlas || !text)
        return false;
    f32 penX = x;
    f32 baselineY = y + TextAtlas_ascentField(atlas);
    f32 cx0 = clip.width > 0.0f ? clip.x : 0.0f;
    f32 cy0 = clip.height > 0.0f ? clip.y : 0.0f;
    f32 cx1 = clip.width > 0.0f ? clip.x + clip.width : 0.0f;
    f32 cy1 = clip.height > 0.0f ? clip.y + clip.height : 0.0f;

    for (bytes i = 0u; text[i] != '\0'; i++) {
        u8 c = (u8) text[i];
        if (c < 32u || c > 126u)
            continue;
        GlyphMetrics m = TextAtlas_glyphAt(atlas, (u32) (c - 32u));
        if (m.width > 0.0f && m.height > 0.0f) {
            GlyphPrim prim = {
                .x = floorf(penX + m.bearingX + 0.5f),
                .y = floorf(baselineY - m.bearingY + 0.5f),
                .width = m.width,
                .height = m.height,
                .uvX = m.u0,
                .uvY = m.v0,
                .uvW = m.width,
                .uvH = m.height,
                .clipX0 = cx0,
                .clipY0 = cy0,
                .clipX1 = cx1,
                .clipY1 = cy1,
                .colorRGBA = colorRGBA,
            };
            if (!textBatchPushPrim(batch, prim))
                return false;
        }
        penX += m.advanceX;
    }
    return true;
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

static bool textRenderSoftware(const TextBatch *batch, const TextAtlas *atlas,
                               const VideoPool *pool, GraphicsImage *target) {
    const GraphicsImage *aImg = TextAtlas_imageField(atlas);
    u8 *dstPx = (u8*) VideoMemory_map(pool, GraphicsImage_data(target));
    const u8 *atlasPx = (const u8*) VideoMemory_map(pool, GraphicsImage_data(aImg));
    if (!dstPx || !atlasPx)
        return false;

    u32 dstW = GraphicsImage_width(target);
    u32 dstH = GraphicsImage_height(target);
    u32 dstStride = GraphicsImage_strideBytes(target);
    u32 atlasW = GraphicsImage_width(aImg);
    u32 atlasH = GraphicsImage_height(aImg);
    u32 atlasStride = GraphicsImage_strideBytes(aImg);

    u32 count = TextBatch_countField(batch);
    const GlyphPrim *items = TextBatch_itemsField(batch);
    for (u32 i = 0u; i < count; i++) {
        GlyphPrim g = items[i];
        i32 x0 = (i32) floorf(g.x);
        i32 y0 = (i32) floorf(g.y);
        i32 x1 = (i32) ceilf(g.x + g.width);
        i32 y1 = (i32) ceilf(g.y + g.height);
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
                i32 ax = (i32) (g.uvX + (fx - g.x));
                i32 ay = (i32) (g.uvY + (fy - g.y));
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

static Graphics *s_textShaderOwner = nullptr;
static u32 s_textShaderId = 0u;

static u32 textEnsureShader(Graphics *g) {
    if (s_textShaderOwner == g && s_textShaderId != 0u)
        return s_textShaderId;
    u32 sid = Graphics_registerRender(
        g, "vex/graphvex/api/shader/msl/collage_text.metal", "collage_text_vert:collage_text_frag");
    if (sid == 0u) {
        sid = Graphics_registerRender(
            g, "shader/msl/collage_text.metal", "collage_text_vert:collage_text_frag");
    }
    if (sid != 0u) {
        s_textShaderOwner = g;
        s_textShaderId = sid;
    }
    return sid;
}

bool TextBatch_render(const TextBatch *batch, const TextAtlas *atlas,
                      Graphics *g, VideoArena *arena, GraphicsImage *target) {
    if (!batch || !atlas || !g || !arena || !GraphicsImage_isValid(target))
        return false;
    u32 count = TextBatch_countField(batch);
    if (count == 0u)
        return true;

    if (textIsSoftwareDriver(Graphics_driverName(g))) {
        if (Graphics_pendingCount(g) > 0u && !Graphics_submit(g))
            return false;
        return textRenderSoftware(batch, atlas, Graphics_pool(g), target);
    }

    u32 sid = textEnsureShader(g);
    if (sid == 0u)
        return false;

    const GraphicsImage *aImg = TextAtlas_imageField(atlas);
    bytes primBytes = (bytes) count * sizeof(GlyphPrim);
    vpointer primAddr = VideoArena_alloc(arena, primBytes, VIDEO_MEMORY_DEFAULT_ALIGN);
    vpointer uAddr = VideoArena_alloc(arena, sizeof(TextPassUniform), VIDEO_MEMORY_DEFAULT_ALIGN);
    if (primAddr == 0u || uAddr == 0u)
        return false;

    TextPassUniform u = {
        .dstWidth = GraphicsImage_width(target),
        .dstHeight = GraphicsImage_height(target),
        .dstStrideBytes = GraphicsImage_strideBytes(target),
        .glyphCount = count,
        .atlasWidth = GraphicsImage_width(aImg),
        .atlasHeight = GraphicsImage_height(aImg),
        .atlasStrideBytes = GraphicsImage_strideBytes(aImg),
        ._pad0 = 0u,
    };

    const VideoPool *pool = Graphics_pool(g);
    if (!VideoMemory_write(pool, primAddr, TextBatch_itemsField(batch), primBytes) ||
        !VideoMemory_write(pool, uAddr, &u, sizeof(TextPassUniform))) {
        return false;
    }

    Graphics_setTarget(g, target);
    return Graphics_drawWithSource(g, sid, aImg, primAddr, 0u, count, uAddr, sizeof(TextPassUniform));
}
