/** compose/compose.c -- rect-first forward compositor & scoped compute filter execution. */

#include "vex.h"
#include "compose/compose.h"
#include "present/present.h"

#include <math.h>

;;DEFINITION
/**
 * Rect-first forward compositor and scoped compute filter execution
 * (backdrop, foreground, and whole-element separable blur and linear-light
 * blend-over passes) over GraphicsImage targets.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASS: Compositor (compositor/compose/compose.c)
 * ============================================================================
 * Pixel-scale compositor state, expanded filter support calculation, and
 * scoped GPU/UMA blur-and-blend execution.
 *
 * FUNCTION REGISTRY:
 *   - Compositor_0 / Compositor_1 / Compositor_expandedSupport
 *   - CompositorScope_render
 * ============================================================================
 */

/** ---------------------------------------------------------------- Compositor */

Compositor Compositor_1(f32 backingScaleFactor) {
    Compositor c = { 0 };
    c.maxDrawRects = 4096u;
    c.currentDrawRects = 0u;
    c.pixelMapping = PixelMapping_1(backingScaleFactor);
    return c;
}

Compositor Compositor_0() {
    return Compositor_1(1.0f);
}

RectI Compositor_expandedSupport(RectI baseSupport, const FilterStack *stack) {
    i32 r = FilterStack_totalBlurRadius(stack);
    if (r <= 0)
        return baseSupport;
    return RectI(baseSupport.x - r, baseSupport.y - r,
                 baseSupport.width + 2 * r, baseSupport.height + 2 * r);
}

/** ---------------------------------------------------------------- Linear-light UMA reference helpers */

static f32 collageSrgbToLinear(f32 c) {
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static f32 collageLinearToSrgb(f32 c) {
    if (c < 0.0f)
        c = 0.0f;
    if (c > 1.0f)
        c = 1.0f;
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static fn collageReadLinear(const u8 *buf, u32 stride, i32 x, i32 y, u32 w, u32 h, f32 out[4]) {
    if (x < 0 || y < 0 || (u32) x >= w || (u32) y >= h) {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
        out[3] = 0.0f;
        return;
    }
    bytes off = (bytes) y * (bytes) stride + (bytes) x * 4u;
    f32 a = (f32) buf[off + 3u] / 255.0f;
    out[0] = collageSrgbToLinear((f32) buf[off + 0u] / 255.0f) * a;
    out[1] = collageSrgbToLinear((f32) buf[off + 1u] / 255.0f) * a;
    out[2] = collageSrgbToLinear((f32) buf[off + 2u] / 255.0f) * a;
    out[3] = a;
}

static u8 collageFloatToU8(f32 v) {
    if (v <= 0.0f)
        return 0u;
    if (v >= 1.0f)
        return 255u;
    return (u8) (v * 255.0f + 0.5f);
}

static fn collageWriteLinear(u8 *buf, u32 stride, u32 x, u32 y, const f32 p[4]) {
    bytes off = (bytes) y * (bytes) stride + (bytes) x * 4u;
    f32 a = p[3] < 0.0f ? 0.0f : (p[3] > 1.0f ? 1.0f : p[3]);
    f32 invA = a > 1e-6f ? 1.0f / a : 0.0f;
    buf[off + 0u] = collageFloatToU8(collageLinearToSrgb(p[0] * invA));
    buf[off + 1u] = collageFloatToU8(collageLinearToSrgb(p[1] * invA));
    buf[off + 2u] = collageFloatToU8(collageLinearToSrgb(p[2] * invA));
    buf[off + 3u] = collageFloatToU8(a);
}

static bool collageIsSoftwareDriver(const Graphics *g) {
    string name = Graphics_driverName(g);
    return name != nullptr && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

static bool collageSwBlurPass(const VideoPool *pool, const GraphicsImage *dst,
                              const GraphicsImage *src, CollageBlurUniform u, bool vertical) {
    u8 *dstBase = (u8*) VideoMemory_map(pool, GraphicsImage_data(dst));
    const u8 *srcBase = (const u8*) VideoMemory_map(pool, GraphicsImage_data(src));
    if (!dstBase || !srcBase)
        return false;
    i32 r = u.radius > 0 ? u.radius : 0;
    f32 invD = 1.0f / (f32) (2 * r + 1);
    for (u32 y = 0u; y < u.dstHeight; y++) {
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (i32 d = -r; d <= r; d++) {
                i32 sx = (i32) x + u.offsetX + (vertical ? 0 : d);
                i32 sy = (i32) y + u.offsetY + (vertical ? d : 0);
                f32 sample[4];
                collageReadLinear(srcBase, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, sample);
                acc[0] += sample[0];
                acc[1] += sample[1];
                acc[2] += sample[2];
                acc[3] += sample[3];
            }
            acc[0] *= invD;
            acc[1] *= invD;
            acc[2] *= invD;
            acc[3] *= invD;
            collageWriteLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

static bool collageSwBlendOver(const VideoPool *pool, const GraphicsImage *dst,
                               const GraphicsImage *src, CollageBlendUniform u) {
    u8 *dstBase = VideoMemory_map(pool, GraphicsImage_data(dst));
    const u8 *srcBase = VideoMemory_map(pool, GraphicsImage_data(src));
    if (!dstBase || !srcBase)
        return false;
    bool hasClip = u.clipX1 > u.clipX0 && u.clipY1 > u.clipY0;
    for (u32 sy = 0u; sy < u.srcHeight; sy++) {
        i32 y = u.dstY + (i32) sy;
        if (y < 0 || (u32) y >= u.dstHeight)
            continue;
        if (hasClip && (y < u.clipY0 || y >= u.clipY1))
            continue;
        for (u32 sx = 0u; sx < u.srcWidth; sx++) {
            i32 x = u.dstX + (i32) sx;
            if (x < 0 || (u32) x >= u.dstWidth)
                continue;
            if (hasClip && (x < u.clipX0 || x >= u.clipX1))
                continue;
            f32 s[4];
            f32 d[4];
            collageReadLinear(srcBase, u.srcStrideBytes, (i32) sx, (i32) sy, u.srcWidth, u.srcHeight, s);
            collageReadLinear(dstBase, u.dstStrideBytes, x, y, u.dstWidth, u.dstHeight, d);
            f32 invSa = 1.0f - s[3];
            f32 out[4] = {
                s[0] + d[0] * invSa,
                s[1] + d[1] * invSa,
                s[2] + d[2] * invSa,
                s[3] + d[3] * invSa,
            };
            collageWriteLinear(dstBase, u.dstStrideBytes, (u32) x, (u32) y, out);
        }
    }
    return true;
}

static bool collageRunSeparableBlur(Graphics *g, VideoArena *arena,
                                    u32 blurHShader, u32 blurVShader,
                                    const GraphicsImage *src, u32 radius,
                                    GraphicsImage *outBlurred) {
    u32 sw = GraphicsImage_width(src);
    u32 sh = GraphicsImage_height(src);
    u32 expW = sw + 2u * radius;
    u32 expH = sh + 2u * radius;

    GraphicsImage mid = GraphicsImage(g, arena, expW, sh, PIXEL_FORMAT_RGBA8_UNORM);
    GraphicsImage dst = GraphicsImage(g, arena, expW, expH, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&mid) || !GraphicsImage_isValid(&dst))
        return false;

    CollageBlurUniform uh = {
        .srcWidth = sw,
        .srcHeight = sh,
        .srcStrideBytes = GraphicsImage_strideBytes(src),
        .dstWidth = expW,
        .dstHeight = sh,
        .dstStrideBytes = GraphicsImage_strideBytes(&mid),
        .offsetX = -(i32) radius,
        .offsetY = 0,
        .radius = (i32) radius,
    };
    CollageBlurUniform uv = {
        .srcWidth = expW,
        .srcHeight = sh,
        .srcStrideBytes = GraphicsImage_strideBytes(&mid),
        .dstWidth = expW,
        .dstHeight = expH,
        .dstStrideBytes = GraphicsImage_strideBytes(&dst),
        .offsetX = 0,
        .offsetY = -(i32) radius,
        .radius = (i32) radius,
    };

    if (collageIsSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        const VideoPool *pool = Graphics_pool(g);
        if (!collageSwBlurPass(pool, &mid, src, uh, false) ||
            !collageSwBlurPass(pool, &dst, &mid, uv, true))
            return false;
        *outBlurred = dst;
        return true;
    }

    vpointer uHAddr = VideoArena_alloc(arena, sizeof uh, 32u);
    vpointer uVAddr = VideoArena_alloc(arena, sizeof uv, 32u);
    if (uHAddr == 0u || uVAddr == 0u)
        return false;
    if (!VideoMemory_write(Graphics_pool(g), uHAddr, &uh, sizeof uh) ||
        !VideoMemory_write(Graphics_pool(g), uVAddr, &uv, sizeof uv))
        return false;

    Graphics_setTarget(g, &mid);
    if (!Graphics_dispatchWithSource(g, blurHShader, src, expW, sh, 1u, uHAddr, sizeof uh))
        return false;
    Graphics_setTarget(g, &dst);
    if (!Graphics_dispatchWithSource(g, blurVShader, &mid, expW, expH, 1u, uVAddr, sizeof uv))
        return false;
    *outBlurred = dst;
    return true;
}

static bool collageRunBlendOver(Graphics *g, VideoArena *arena, u32 blendShader,
                                GraphicsImage *dst, const GraphicsImage *src,
                                i32 dstX, i32 dstY, GraphicsRect clip) {
    const CollageBlendUniform u = {
        .dstWidth = GraphicsImage_width(dst),
        .dstHeight = GraphicsImage_height(dst),
        .dstStrideBytes = GraphicsImage_strideBytes(dst),
        .srcWidth = GraphicsImage_width(src),
        .srcHeight = GraphicsImage_height(src),
        .srcStrideBytes = GraphicsImage_strideBytes(src),
        .dstX = dstX,
        .dstY = dstY,
        .clipX0 = clip.x0,
        .clipY0 = clip.y0,
        .clipX1 = clip.x1,
        .clipY1 = clip.y1,
    };
    if (collageIsSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        return collageSwBlendOver(Graphics_pool(g), dst, src, u);
    }
    vpointer uAddr = VideoArena_alloc(arena, sizeof u, 32u);
    if (uAddr == 0u || !VideoMemory_write(Graphics_pool(g), uAddr, &u, sizeof u))
        return false;
    Graphics_setTarget(g, dst);
    return Graphics_dispatchWithSource(g, blendShader, src, u.srcWidth, u.srcHeight, 1u, uAddr, sizeof u);
}

static u32 collageRegisterKernel(Graphics *g, string entry) {
    u32 id = Graphics_registerCompute(g, "vex/graphvex/api/shader/msl/collage_scope.metal", entry);
    if (id == 0u)
        id = Graphics_registerCompute(g, "shader/msl/collage_scope.metal", entry);
    return id;
}

bool CompositorScope_render(Graphics *g, VideoArena *arena,
                            CompositorScopeKind scope,
                            const GraphicsImage *baseline,
                            const GraphicsImage *decoration, i32 decX, i32 decY,
                            const GraphicsImage *content, i32 contentX, i32 contentY,
                            u32 blurRadius,
                            GraphicsImage *outImage) {
    if (!g || !arena || !outImage ||
        !GraphicsImage_isValid(baseline) ||
        !GraphicsImage_isValid(decoration) ||
        !GraphicsImage_isValid(content))
        return false;

    u32 blurH = 0u;
    u32 blurV = 0u;
    u32 blend = 0u;
    if (!collageIsSoftwareDriver(g)) {
        blurH = collageRegisterKernel(g, "collage_blur_h_rgba8");
        blurV = collageRegisterKernel(g, "collage_blur_v_rgba8");
        blend = collageRegisterKernel(g, "collage_blend_over_rgba8");
        if (blurH == 0u || blurV == 0u || blend == 0u)
            return false;
    }

    GraphicsImage canvas = Graphics_copy(g, arena, baseline);
    if (!GraphicsImage_isValid(&canvas))
        return false;

    i32 decW = (i32) GraphicsImage_width(decoration);
    i32 decH = (i32) GraphicsImage_height(decoration);
    GraphicsRect decRect = GraphicsRect_4(decX, decY, decX + decW, decY + decH);
    GraphicsRect noClip = GraphicsRect_0();

    if (scope == COMPOSITOR_SCOPE_BACKDROP) {
        GraphicsImage blurredBase = GraphicsImage();
        if (!collageRunSeparableBlur(g, arena, blurH, blurV, baseline, blurRadius, &blurredBase))
            return false;
        Graphics_setScissor(g, decRect.x0, decRect.y0, decRect.x1, decRect.y1);
        if (!Graphics_copyTo(g, &canvas, -(i32) blurRadius, -(i32) blurRadius, &blurredBase))
            return false;
        Graphics_resetScissor(g);
        if (!collageRunBlendOver(g, arena, blend, &canvas, decoration, decX, decY, noClip) ||
            !collageRunBlendOver(g, arena, blend, &canvas, content, contentX, contentY, decRect))
            return false;
    } else if (scope == COMPOSITOR_SCOPE_FOREGROUND) {
        GraphicsImage blurredContent = GraphicsImage();
        if (!collageRunSeparableBlur(g, arena, blurH, blurV, content, blurRadius, &blurredContent))
            return false;
        if (!collageRunBlendOver(g, arena, blend, &canvas, decoration, decX, decY, noClip) ||
            !collageRunBlendOver(g, arena, blend, &canvas, &blurredContent,
                                 contentX - (i32) blurRadius, contentY - (i32) blurRadius, decRect))
            return false;
    } else if (scope == COMPOSITOR_SCOPE_ELEMENT) {
        GraphicsImage group = GraphicsImage(g, arena, (u32) decW, (u32) decH, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&group))
            return false;
        Graphics_setTarget(g, &group);
        if (!Graphics_clear(g, COLOR_CLEAR_RGBA))
            return false;
        if (!collageRunBlendOver(g, arena, blend, &group, decoration, 0, 0, noClip) ||
            !collageRunBlendOver(g, arena, blend, &group, content, contentX - decX, contentY - decY, noClip))
            return false;
        GraphicsImage blurredGroup = GraphicsImage();
        if (!collageRunSeparableBlur(g, arena, blurH, blurV, &group, blurRadius, &blurredGroup))
            return false;
        if (!collageRunBlendOver(g, arena, blend, &canvas, &blurredGroup,
                                 decX - (i32) blurRadius, decY - (i32) blurRadius, noClip))
            return false;
    } else {
        return false;
    }

    if (!Graphics_submit(g))
        return false;
    *outImage = canvas;
    return true;
}
