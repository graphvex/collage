/** compose/compositor.c -- rect-first forward compositor & scoped compute filter execution. */

#include "vex.h"
#include "compose/compose.h"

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
 * CLASS: Compositor (compositor/compose/compositor.c)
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

/**
 * Constructs a Compositor with the requested backing scale factor.
 * @param backingScaleFactor physical-to-logical pixel scale factor
 * @return initialized Compositor value
 */
Compositor Compositor_1(f32 backingScaleFactor) {
    Compositor c = null;
    c.maxDrawRects = 4096u;
    c.currentDrawRects = 0u;
    c.pixelMapping = PixelMapping_1(backingScaleFactor);
    return c;
}

/**
 * Constructs a Compositor with a default 1.0 backing scale factor.
 * @return initialized Compositor value
 */
Compositor Compositor_0() {
    return Compositor_1(1.0f);
}

/**
 * Computes the expanded integer bounds required to hold a FilterStack blur halo.
 * @param baseSupport unexpanded integer bounds
 * @param stack       filter stack whose blur radii expand the support
 * @return expanded integer bounds shifted by -radius on both axes
 */
RectI Compositor_expandedSupport(RectI baseSupport, const FilterStack *stack) {
    i32 r = FilterStack_totalBlurRadius(stack);
    if (r <= 0)
        return baseSupport;
    return RectI(baseSupport.x - r, baseSupport.y - r,
                 baseSupport.width + 2 * r, baseSupport.height + 2 * r);
}

/** ---------------------------------------------------------------- Linear-light UMA reference helpers */

/**
 * Converts a normalized sRGB channel value to linear light.
 * @param c sRGB channel in [0, 1]
 * @return linear-light channel value
 */
static f32 Compositor_srgbToLinear(f32 c) {
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

/**
 * Converts a linear-light channel value to clamped sRGB.
 * @param c linear-light channel value
 * @return sRGB channel clamped to [0, 1]
 */
static f32 Compositor_linearToSrgb(f32 c) {
    if (c < 0.0f)
        c = 0.0f;
    if (c > 1.0f)
        c = 1.0f;
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

/**
 * Reads an RGBA8 pixel from a mapped buffer into premultiplied linear RGBA.
 * Out-of-bounds coordinates read transparent black.
 * @param buf    mapped RGBA8 source buffer
 * @param stride source row stride in bytes
 * @param x      pixel X coordinate
 * @param y      pixel Y coordinate
 * @param w      source image width in pixels
 * @param h      source image height in pixels
 * @param out    output premultiplied linear RGBA float4
 */
static fn Compositor_readLinear(const u8 *buf, u32 stride, i32 x, i32 y, u32 w, u32 h, f32 out[4]) {
    if (x < 0 || y < 0 || (u32) x >= w || (u32) y >= h) {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
        out[3] = 0.0f;
        return;
    }
    bytes off = (bytes) y * (bytes) stride + (bytes) x * 4u;
    f32 a = (f32) buf[off + 3u] / 255.0f;
    out[0] = Compositor_srgbToLinear((f32) buf[off + 0u] / 255.0f) * a;
    out[1] = Compositor_srgbToLinear((f32) buf[off + 1u] / 255.0f) * a;
    out[2] = Compositor_srgbToLinear((f32) buf[off + 2u] / 255.0f) * a;
    out[3] = a;
}

/**
 * Quantizes a normalized float in [0, 1] to an 8-bit unsigned channel.
 * @param v normalized float value
 * @return quantized u8 channel in [0, 255]
 */
static u8 Compositor_floatToU8(f32 v) {
    if (v <= 0.0f)
        return 0u;
    if (v >= 1.0f)
        return 255u;
    return (u8) (v * 255.0f + 0.5f);
}

/**
 * Unpremultiplies and encodes a linear RGBA pixel back to sRGB RGBA8.
 * @param buf    mapped RGBA8 destination buffer
 * @param stride destination row stride in bytes
 * @param x      destination pixel X coordinate
 * @param y      destination pixel Y coordinate
 * @param p      premultiplied linear RGBA pixel
 */
static fn Compositor_writeLinear(u8 *buf, u32 stride, u32 x, u32 y, const f32 p[4]) {
    bytes off = (bytes) y * (bytes) stride + (bytes) x * 4u;
    f32 a = p[3] < 0.0f ? 0.0f : (p[3] > 1.0f ? 1.0f : p[3]);
    f32 invA = a > 1e-6f ? 1.0f / a : 0.0f;
    buf[off + 0u] = Compositor_floatToU8(Compositor_linearToSrgb(p[0] * invA));
    buf[off + 1u] = Compositor_floatToU8(Compositor_linearToSrgb(p[1] * invA));
    buf[off + 2u] = Compositor_floatToU8(Compositor_linearToSrgb(p[2] * invA));
    buf[off + 3u] = Compositor_floatToU8(a);
}

/**
 * Returns true when the active Graphics driver is the CPU software-uma fallback.
 * @param g active Graphics context
 * @return true if driver name starts with "soft", false on GPU drivers
 */
static bool Compositor_isSoftwareDriver(Graphics g) {
    string name = Graphics_driverName(g);
    return name != nullptr && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

/**
 * Runs one horizontal or vertical box-blur pass on CPU for the software-uma fallback.
 * Never called when a GPU driver such as Metal is active.
 * @param pool     backing ImagePool
 * @param dst      destination GraphicsImage
 * @param src      source GraphicsImage
 * @param u        blur pass dimensions, offsets, and radius
 * @param vertical false for horizontal pass, true for vertical pass
 * @return true on success, false if either buffer cannot be mapped
 */
static fn Compositor_readLinearClamp(const u8 *buf, u32 stride, i32 x, i32 y,
                                    u32 w, u32 h, bool clampEdge, f32 out[4]) {
    if (w == 0u || h == 0u) {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
        out[3] = 0.0f;
        return;
    }
    if (clampEdge) {
        if (x < 0)
            x = 0;
        if (y < 0)
            y = 0;
        if ((u32) x >= w)
            x = (i32) (w - 1u);
        if ((u32) y >= h)
            y = (i32) (h - 1u);
    }
    Compositor_readLinear(buf, stride, x, y, w, h, out);
}

static fn Compositor_sampleLinearBilinear(const u8 *buf, u32 stride, f32 fx, f32 fy,
                                         u32 w, u32 h, bool clampEdge, f32 out[4]) {
    f32 px = fx - 0.5f;
    f32 py = fy - 0.5f;
    i32 x0 = (i32) floorf(px);
    i32 y0 = (i32) floorf(py);
    f32 tx = px - (f32) x0;
    f32 ty = py - (f32) y0;
    f32 c00[4];
    f32 c10[4];
    f32 c01[4];
    f32 c11[4];
    Compositor_readLinearClamp(buf, stride, x0, y0, w, h, clampEdge, c00);
    Compositor_readLinearClamp(buf, stride, x0 + 1, y0, w, h, clampEdge, c10);
    Compositor_readLinearClamp(buf, stride, x0, y0 + 1, w, h, clampEdge, c01);
    Compositor_readLinearClamp(buf, stride, x0 + 1, y0 + 1, w, h, clampEdge, c11);
    for (u32 k = 0u; k < 4u; k++) {
        f32 top = c00[k] + (c10[k] - c00[k]) * tx;
        f32 bot = c01[k] + (c11[k] - c01[k]) * tx;
        out[k] = top + (bot - top) * ty;
    }
}

static u8 *compMapBuffer(ImagePool primary, ImagePool aux, const GraphicsImage *img)
{
    vpointer addr = GraphicsImage_data(img);
    if (addr == 0u)
        return nullptr;

    u8 *p = (primary.pointer && primary.pointer != FREED) ? (u8*) ImageMemory_map(primary, addr) : nullptr;
    if (!p && aux.pointer && aux.pointer != FREED)
        p = (u8*) ImageMemory_map(aux, addr);

    return p;
}

static bool Compositor_swBlurPass(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                  const GraphicsImage *src, CollageBlurUniform u, bool vertical) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;
    i32 r = u.radius > 0 ? u.radius : 0;
    f32 invD = 1.0f / (f32) (2 * r + 1);
    bool clampEdge = vertical ? (u.dstHeight == u.srcHeight && u.offsetY == 0)
                              : (u.dstWidth == u.srcWidth && u.offsetX == 0);
    for (u32 y = 0u; y < u.dstHeight; y++) {
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            for (i32 d = -r; d <= r; d++) {
                i32 sx = (i32) x + u.offsetX + (vertical ? 0 : d);
                i32 sy = (i32) y + u.offsetY + (vertical ? d : 0);
                f32 sample[4];
                Compositor_readLinearClamp(srcBase, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge, sample);
                acc[0] += sample[0];
                acc[1] += sample[1];
                acc[2] += sample[2];
                acc[3] += sample[3];
            }
            acc[0] *= invD;
            acc[1] *= invD;
            acc[2] *= invD;
            acc[3] *= invD;
            Compositor_writeLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

static bool Compositor_swGaussianPass(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                      const GraphicsImage *src, CollageBlurUniform u, bool vertical) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;
    i32 r = u.radius > 0 ? u.radius : 0;
    f32 sigma = (f32) r * 0.45f;
    if (sigma < 0.8f)
        sigma = 0.8f;
    f32 invTwoSigmaSq = 1.0f / (2.0f * sigma * sigma);
    bool clampEdge = vertical ? (u.dstHeight == u.srcHeight && u.offsetY == 0)
                              : (u.dstWidth == u.srcWidth && u.offsetX == 0);
    for (u32 y = 0u; y < u.dstHeight; y++) {
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            f32 wSum = 0.0f;
            for (i32 d = -r; d <= r; d++) {
                f32 w = expf(-(f32) (d * d) * invTwoSigmaSq);
                i32 sx = (i32) x + u.offsetX + (vertical ? 0 : d);
                i32 sy = (i32) y + u.offsetY + (vertical ? d : 0);
                f32 sample[4];
                Compositor_readLinearClamp(srcBase, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge, sample);
                acc[0] += sample[0] * w;
                acc[1] += sample[1] * w;
                acc[2] += sample[2] * w;
                acc[3] += sample[3] * w;
                wSum += w;
            }
            if (wSum > 0.0f) {
                f32 invW = 1.0f / wSum;
                acc[0] *= invW;
                acc[1] *= invW;
                acc[2] *= invW;
                acc[3] *= invW;
            }
            Compositor_writeLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

static bool Compositor_swKawaseDown(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                    const GraphicsImage *src, CollageKawaseUniform u) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;
    f32 scaleX = (f32) u.srcWidth / (f32) (u.dstWidth > 0u ? u.dstWidth : 1u);
    f32 scaleY = (f32) u.srcHeight / (f32) (u.dstHeight > 0u ? u.dstHeight : 1u);
    f32 o = 0.5f + u.offset;
    bool ce = u.clampEdge != 0u;
    for (u32 y = 0u; y < u.dstHeight; y++) {
        f32 cy = ((f32) y + 0.5f) * scaleY;
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 cx = ((f32) x + 0.5f) * scaleX;
            f32 s0[4], s1[4], s2[4], s3[4], s4[4];
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx, cy, u.srcWidth, u.srcHeight, ce, s0);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy - o, u.srcWidth, u.srcHeight, ce, s1);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy - o, u.srcWidth, u.srcHeight, ce, s2);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy + o, u.srcWidth, u.srcHeight, ce, s3);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy + o, u.srcWidth, u.srcHeight, ce, s4);
            f32 acc[4];
            for (u32 k = 0u; k < 4u; k++)
                acc[k] = (s0[k] * 4.0f + s1[k] + s2[k] + s3[k] + s4[k]) * 0.125f;
            Compositor_writeLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

static bool Compositor_swKawaseUp(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                  const GraphicsImage *src, CollageKawaseUniform u) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;
    f32 scaleX = (f32) u.srcWidth / (f32) (u.dstWidth > 0u ? u.dstWidth : 1u);
    f32 scaleY = (f32) u.srcHeight / (f32) (u.dstHeight > 0u ? u.dstHeight : 1u);
    f32 o = u.offset > 0.5f ? u.offset : 0.5f;
    bool ce = u.clampEdge != 0u;
    for (u32 y = 0u; y < u.dstHeight; y++) {
        f32 cy = ((f32) y + 0.5f) * scaleY;
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 cx = ((f32) x + 0.5f) * scaleX;
            f32 p[8][4];
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o * 2.0f, cy, u.srcWidth, u.srcHeight, ce, p[0]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o * 2.0f, cy, u.srcWidth, u.srcHeight, ce, p[1]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx, cy - o * 2.0f, u.srcWidth, u.srcHeight, ce, p[2]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx, cy + o * 2.0f, u.srcWidth, u.srcHeight, ce, p[3]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy - o, u.srcWidth, u.srcHeight, ce, p[4]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy - o, u.srcWidth, u.srcHeight, ce, p[5]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy + o, u.srcWidth, u.srcHeight, ce, p[6]);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy + o, u.srcWidth, u.srcHeight, ce, p[7]);
            f32 acc[4];
            for (u32 k = 0u; k < 4u; k++)
                acc[k] = (p[0][k] + p[1][k] + p[2][k] + p[3][k] +
                          (p[4][k] + p[5][k] + p[6][k] + p[7][k]) * 2.0f) / 12.0f;
            Compositor_writeLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

static bool Compositor_swKawasePass(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                    const GraphicsImage *src, CollageKawaseUniform u) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;
    f32 o = u.offset + 0.5f;
    bool ce = u.clampEdge != 0u;
    for (u32 y = 0u; y < u.dstHeight; y++) {
        f32 cy = (f32) y + 0.5f;
        for (u32 x = 0u; x < u.dstWidth; x++) {
            f32 cx = (f32) x + 0.5f;
            f32 p0[4], p1[4], p2[4], p3[4];
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy - o, u.srcWidth, u.srcHeight, ce, p0);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy - o, u.srcWidth, u.srcHeight, ce, p1);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx - o, cy + o, u.srcWidth, u.srcHeight, ce, p2);
            Compositor_sampleLinearBilinear(srcBase, u.srcStrideBytes, cx + o, cy + o, u.srcWidth, u.srcHeight, ce, p3);
            f32 acc[4];
            for (u32 k = 0u; k < 4u; k++)
                acc[k] = (p0[k] + p1[k] + p2[k] + p3[k]) * 0.25f;
            Compositor_writeLinear(dstBase, u.dstStrideBytes, x, y, acc);
        }
    }
    return true;
}

/**
 * Runs linear-light premultiplied source-over blending on CPU for software-uma.
 * Never called when a GPU driver such as Metal is active.
 * @param pool backing ImagePool
 * @param dst  destination GraphicsImage modified in place
 * @param src  source GraphicsImage blended over dst
 * @param u    blend dimensions, placement offset, and optional clip rect
 * @return true on success, false if either buffer cannot be mapped
 */
static bool Compositor_swBlendOver(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                                   const GraphicsImage *src, CollageBlendUniform u) {
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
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
            Compositor_readLinear(srcBase, u.srcStrideBytes, (i32) sx, (i32) sy, u.srcWidth, u.srcHeight, s);
            Compositor_readLinear(dstBase, u.dstStrideBytes, x, y, u.dstWidth, u.dstHeight, d);
            f32 invSa = 1.0f - s[3];
            f32 out[4] = {
                s[0] + d[0] * invSa,
                s[1] + d[1] * invSa,
                s[2] + d[2] * invSa,
                s[3] + d[3] * invSa,
            };
            Compositor_writeLinear(dstBase, u.dstStrideBytes, (u32) x, (u32) y, out);
        }
    }
    return true;
}

/**
 * Executes a two-pass separable box blur (horizontal then vertical) into an
 * expanded output image of size (srcWidth + 2*radius) x (srcHeight + 2*radius).
 * Dispatches GPU compute kernels on Metal and falls back to CPU on software-uma.
 * @param g           active Graphics context
 * @param arena       per-frame ImageArena for intermediate and output images
 * @param blurHShader registered horizontal blur compute shader ID
 * @param blurVShader registered vertical blur compute shader ID
 * @param src         source GraphicsImage to blur
 * @param radius      box-blur radius in pixels
 * @param outBlurred  output blurred GraphicsImage handle
 * @return true on success, false on allocation or dispatch failure
 */
static bool Compositor_runSeparableBlur(Graphics g, CompositorArena arena,
                                        u32 blurHShader, u32 blurVShader,
                                        const GraphicsImage *src, u32 radius,
                                        GraphicsImage *outBlurred) {
    u32 sw = GraphicsImage_width(src);
    u32 sh = GraphicsImage_height(src);
    u32 expW = sw + 2u * radius;
    u32 expH = sh + 2u * radius;

    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);

    GraphicsImage mid = GraphicsImage(g, arena, expW, sh, PIXEL_FORMAT_RGBA8_UNORM);
    GraphicsImage dst = GraphicsImage(g, arena, expW, expH, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&mid) || !GraphicsImage_isValid(&dst))
        return false;

    CollageBlurUniform uh = null;
    uh.srcWidth = sw;
    uh.srcHeight = sh;
    uh.srcStrideBytes = GraphicsImage_strideBytes(src);
    uh.dstWidth = expW;
    uh.dstHeight = sh;
    uh.dstStrideBytes = GraphicsImage_strideBytes(&mid);
    uh.offsetX = -(i32) radius;
    uh.offsetY = 0;
    uh.radius = (i32) radius;

    CollageBlurUniform uv = null;
    uv.srcWidth = expW;
    uv.srcHeight = sh;
    uv.srcStrideBytes = GraphicsImage_strideBytes(&mid);
    uv.dstWidth = expW;
    uv.dstHeight = expH;
    uv.dstStrideBytes = GraphicsImage_strideBytes(&dst);
    uv.offsetX = 0;
    uv.offsetY = -(i32) radius;
    uv.radius = (i32) radius;

    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        ImagePool pool = Graphics_pool(g);
        if (!Compositor_swBlurPass(pool, arenaPool, &mid, src, uh, false) ||
            !Compositor_swBlurPass(pool, arenaPool, &dst, &mid, uv, true))
            return false;
        *outBlurred = dst;
        return true;
    }

    vpointer uHAddr = ImageArena_alloc(arena, sizeof uh, 32u);
    vpointer uVAddr = ImageArena_alloc(arena, sizeof uv, 32u);
    if (uHAddr == 0u || uVAddr == 0u)
        return false;
    if (!ImageMemory_write(arenaPool, uHAddr, &uh, sizeof uh) ||
        !ImageMemory_write(arenaPool, uVAddr, &uv, sizeof uv))
        return false;

    Graphics_setTarget(g, GraphicsImage_image(&mid));
    if (!Graphics_dispatchWithSource(g, blurHShader, GraphicsImage_imageConst(src), expW, sh, 1u, uHAddr, sizeof uh))
        return false;
    Graphics_setTarget(g, GraphicsImage_image(&dst));
    if (!Graphics_dispatchWithSource(g, blurVShader, GraphicsImage_imageConst(&mid), expW, expH, 1u, uVAddr, sizeof uv))
        return false;
    *outBlurred = dst;
    return true;
}

static bool Compositor_runBlendOver(Graphics g, CompositorArena arena, u32 blendShader,
                                    GraphicsImage *dst, const GraphicsImage *src,
                                    i32 dstX, i32 dstY, GraphicsRect clip) {
    CollageBlendUniform u = null;
    u.dstWidth = GraphicsImage_width(dst);
    u.dstHeight = GraphicsImage_height(dst);
    u.dstStrideBytes = GraphicsImage_strideBytes(dst);
    u.srcWidth = GraphicsImage_width(src);
    u.srcHeight = GraphicsImage_height(src);
    u.srcStrideBytes = GraphicsImage_strideBytes(src);
    u.dstX = dstX;
    u.dstY = dstY;
    u.clipX0 = clip.x0;
    u.clipY0 = clip.y0;
    u.clipX1 = clip.x1;
    u.clipY1 = clip.y1;
    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);
    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        return Compositor_swBlendOver(Graphics_pool(g), arenaPool, dst, src, u);
    }
    vpointer uAddr = ImageArena_alloc(arena, sizeof u, 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof u))
        return false;
    Graphics_setTarget(g, GraphicsImage_image(dst));
    return Graphics_dispatchWithSource(g, blendShader, GraphicsImage_imageConst(src), u.srcWidth, u.srcHeight, 1u, uAddr, sizeof u);
}

private any s_scopeCachedGraphicsPtr = nullptr;
static u32 s_scopeBlurHShader = 0u;
static u32 s_scopeBlurVShader = 0u;
static u32 s_scopeGaussHShader = 0u;
static u32 s_scopeGaussVShader = 0u;
static u32 s_scopeKawaseDownShader = 0u;
static u32 s_scopeKawaseUpShader = 0u;
static u32 s_scopeKawasePassShader = 0u;
static u32 s_scopeBlendShader = 0u;
static u32 s_scopeColorFilterShader = 0u;
static u32 s_scopeBlendModeShader = 0u;

/**
 * Registers one compute entry point from collage_scope.metal with path fallback.
 * @param g     active Graphics context
 * @param entry MSL compute kernel function name
 * @return non-zero shader ID on success, or 0 on failure
 */
static u32 Compositor_registerKernel(Graphics g, string entry) {
    static string paths[4] = {
        "vex/graphvex/compositor/shader/msl/collage_scope.metal",
        "worktree/vex/graphvex/compositor/shader/msl/collage_scope.metal",
        "shader/msl/collage_scope.metal",
        "/Users/vexgraph/~v/worktree/vex/graphvex/compositor/shader/msl/collage_scope.metal"
    };
    u32 id = 0u;
    for (u32 i = 0u; i < 4u && id == 0u; i++)
        id = Graphics_registerCompute(g, paths[i], entry);
    return id;
}

/**
 * Ensures all collage_scope.metal compute kernels are registered once per
 * Graphics context so the shader file is read and compiled only on first use.
 * @param g        active Graphics context
 * @param outBlurH receives cached horizontal blur shader ID
 * @param outBlurV receives cached vertical blur shader ID
 * @param outBlend receives cached blend-over shader ID
 * @return true if all kernels are ready, false on registration failure
 */
static bool Compositor_ensureScopeShaders(Graphics g, u32 *outBlurH, u32 *outBlurV, u32 *outBlend) {
    if (s_scopeCachedGraphicsPtr == g.pointer &&
        s_scopeBlurHShader != 0u && s_scopeBlurVShader != 0u &&
        s_scopeGaussHShader != 0u && s_scopeGaussVShader != 0u &&
        s_scopeKawaseDownShader != 0u && s_scopeKawaseUpShader != 0u &&
        s_scopeKawasePassShader != 0u &&
        s_scopeBlendShader != 0u && s_scopeColorFilterShader != 0u &&
        s_scopeBlendModeShader != 0u) {
        *outBlurH = s_scopeBlurHShader;
        *outBlurV = s_scopeBlurVShader;
        *outBlend = s_scopeBlendShader;
        return true;
    }
    u32 blurH = Compositor_registerKernel(g, "collage_blur_h_rgba8");
    u32 blurV = Compositor_registerKernel(g, "collage_blur_v_rgba8");
    u32 gaussH = Compositor_registerKernel(g, "collage_gaussian_h_rgba8");
    u32 gaussV = Compositor_registerKernel(g, "collage_gaussian_v_rgba8");
    u32 kDown = Compositor_registerKernel(g, "collage_kawase_down_rgba8");
    u32 kUp = Compositor_registerKernel(g, "collage_kawase_up_rgba8");
    u32 kPass = Compositor_registerKernel(g, "collage_kawase_pass_rgba8");
    u32 blend = Compositor_registerKernel(g, "collage_blend_over_rgba8");
    u32 colorF = Compositor_registerKernel(g, "collage_color_filter_rgba8");
    u32 blendM = Compositor_registerKernel(g, "collage_blend_mode_rgba8");
    if (blurH == 0u || blurV == 0u || gaussH == 0u || gaussV == 0u ||
        kDown == 0u || kUp == 0u || kPass == 0u ||
        blend == 0u || colorF == 0u || blendM == 0u) {
        return false;
    }
    s_scopeCachedGraphicsPtr = g.pointer;
    s_scopeBlurHShader = blurH;
    s_scopeBlurVShader = blurV;
    s_scopeGaussHShader = gaussH;
    s_scopeGaussVShader = gaussV;
    s_scopeKawaseDownShader = kDown;
    s_scopeKawaseUpShader = kUp;
    s_scopeKawasePassShader = kPass;
    s_scopeBlendShader = blend;
    s_scopeColorFilterShader = colorF;
    s_scopeBlendModeShader = blendM;
    *outBlurH = blurH;
    *outBlurV = blurV;
    *outBlend = blend;
    return true;
}

static bool Compositor_dispatchKawase(Graphics g, CompositorArena arena, u32 shaderId,
                                      GraphicsImage *dst, const GraphicsImage *src,
                                      f32 offset, bool clampEdge, u32 swKind) {
    CollageKawaseUniform u = null;
    u.srcWidth = GraphicsImage_width(src);
    u.srcHeight = GraphicsImage_height(src);
    u.srcStrideBytes = GraphicsImage_strideBytes(src);
    u.dstWidth = GraphicsImage_width(dst);
    u.dstHeight = GraphicsImage_height(dst);
    u.dstStrideBytes = GraphicsImage_strideBytes(dst);
    u.offset = offset;
    u.clampEdge = clampEdge ? 1u : 0u;
    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);
    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        ImagePool pool = Graphics_pool(g);
        if (swKind == 0u)
            return Compositor_swKawaseDown(pool, arenaPool, dst, src, u);
        if (swKind == 1u)
            return Compositor_swKawaseUp(pool, arenaPool, dst, src, u);
        return Compositor_swKawasePass(pool, arenaPool, dst, src, u);
    }
    vpointer uAddr = ImageArena_alloc(arena, sizeof u, 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof u))
        return false;
    Graphics_setTarget(g, GraphicsImage_image(dst));
    return Graphics_dispatchWithSource(g, shaderId, GraphicsImage_imageConst(src), u.dstWidth, u.dstHeight, 1u, uAddr, sizeof u);
}

static bool Compositor_runSeparableMode(Graphics g, CompositorArena arena,
                                        u32 hShader, u32 vShader,
                                        const GraphicsImage *src, u32 radius,
                                        bool clampEdge, bool isGaussian,
                                        GraphicsImage *outBlurred) {
    u32 sw = GraphicsImage_width(src);
    u32 sh = GraphicsImage_height(src);
    u32 expW = clampEdge ? sw : (sw + 2u * radius);
    u32 expH = clampEdge ? sh : (sh + 2u * radius);
    i32 off = clampEdge ? 0 : -(i32) radius;

    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);

    GraphicsImage mid = GraphicsImage(g, arena, expW, sh, PIXEL_FORMAT_RGBA8_UNORM);
    GraphicsImage dst = GraphicsImage(g, arena, expW, expH, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&mid) || !GraphicsImage_isValid(&dst))
        return false;

    CollageBlurUniform uh = null;
    uh.srcWidth = sw;
    uh.srcHeight = sh;
    uh.srcStrideBytes = GraphicsImage_strideBytes(src);
    uh.dstWidth = expW;
    uh.dstHeight = sh;
    uh.dstStrideBytes = GraphicsImage_strideBytes(&mid);
    uh.offsetX = off;
    uh.offsetY = 0;
    uh.radius = (i32) radius;

    CollageBlurUniform uv = null;
    uv.srcWidth = expW;
    uv.srcHeight = sh;
    uv.srcStrideBytes = GraphicsImage_strideBytes(&mid);
    uv.dstWidth = expW;
    uv.dstHeight = expH;
    uv.dstStrideBytes = GraphicsImage_strideBytes(&dst);
    uv.offsetX = 0;
    uv.offsetY = off;
    uv.radius = (i32) radius;

    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;
        ImagePool pool = Graphics_pool(g);
        if (isGaussian) {
            if (!Compositor_swGaussianPass(pool, arenaPool, &mid, src, uh, false) ||
                !Compositor_swGaussianPass(pool, arenaPool, &dst, &mid, uv, true))
                return false;
        } else {
            if (!Compositor_swBlurPass(pool, arenaPool, &mid, src, uh, false) ||
                !Compositor_swBlurPass(pool, arenaPool, &dst, &mid, uv, true))
                return false;
        }
        *outBlurred = dst;
        return true;
    }

    vpointer uHAddr = ImageArena_alloc(arena, sizeof uh, 32u);
    vpointer uVAddr = ImageArena_alloc(arena, sizeof uv, 32u);
    if (uHAddr == 0u || uVAddr == 0u)
        return false;
    if (!ImageMemory_write(arenaPool, uHAddr, &uh, sizeof uh) ||
        !ImageMemory_write(arenaPool, uVAddr, &uv, sizeof uv))
        return false;

    Graphics_setTarget(g, GraphicsImage_image(&mid));
    if (!Graphics_dispatchWithSource(g, hShader, GraphicsImage_imageConst(src), expW, sh, 1u, uHAddr, sizeof uh))
        return false;
    Graphics_setTarget(g, GraphicsImage_image(&dst));
    if (!Graphics_dispatchWithSource(g, vShader, GraphicsImage_imageConst(&mid), expW, expH, 1u, uVAddr, sizeof uv))
        return false;
    *outBlurred = dst;
    return true;
}

static bool Compositor_padTransparent(Graphics g, CompositorArena arena,
                                      const GraphicsImage *src, u32 pad,
                                      GraphicsImage *outPadded) {
    u32 sw = GraphicsImage_width(src);
    u32 sh = GraphicsImage_height(src);
    GraphicsImage canvas = GraphicsImage(g, arena, sw + 2u * pad, sh + 2u * pad, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&canvas))
        return false;
    Graphics_setTarget(g, GraphicsImage_image(&canvas));
    if (!Graphics_clear(g, 0u))
        return false;
    if (!Graphics_copyTo(g, &canvas, (i32) pad, (i32) pad, GraphicsImage_imageConst(src)))
        return false;
    *outPadded = canvas;
    return true;
}

static bool Compositor_runBlur(Graphics g, CompositorArena arena,
                               const GraphicsImage *src, u32 radius,
                               u32 blurMode, bool clampEdge,
                               GraphicsImage *outBlurred) {
    if (radius == 0u) {
        *outBlurred = *src;
        return true;
    }

    if (blurMode == COMPOSITOR_BLUR_BOX) {
        return Compositor_runSeparableMode(g, arena, s_scopeBlurHShader, s_scopeBlurVShader,
                                           src, radius, clampEdge, false, outBlurred);
    }
    if (blurMode == COMPOSITOR_BLUR_GAUSSIAN) {
        return Compositor_runSeparableMode(g, arena, s_scopeGaussHShader, s_scopeGaussVShader,
                                           src, radius, clampEdge, true, outBlurred);
    }

    GraphicsImage base = *src;
    if (!clampEdge) {
        if (!Compositor_padTransparent(g, arena, src, radius, &base))
            return false;
    }

    if (blurMode == COMPOSITOR_BLUR_KAWASE) {
        u32 passes = radius <= 3u ? 2u : (radius <= 8u ? 3u : (radius <= 16u ? 4u : 5u));
        u32 bw = GraphicsImage_width(&base);
        u32 bh = GraphicsImage_height(&base);
        GraphicsImage ping = GraphicsImage(g, arena, bw, bh, PIXEL_FORMAT_RGBA8_UNORM);
        GraphicsImage pong = GraphicsImage(g, arena, bw, bh, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&ping) || !GraphicsImage_isValid(&pong))
            return false;
        const GraphicsImage *curSrc = &base;
        GraphicsImage *curDst = &ping;
        for (u32 i = 0u; i < passes; i++) {
            f32 off = (f32) i * ((f32) radius / (f32) passes);
            if (!Compositor_dispatchKawase(g, arena, s_scopeKawasePassShader,
                                           curDst, curSrc, off, clampEdge, 2u)) {
                return false;
            }
            curSrc = curDst;
            curDst = (curDst == &ping) ? &pong : &ping;
        }
        *outBlurred = *curSrc;
        return true;
    }

    u32 levels = radius <= 3u ? 1u : (radius <= 8u ? 2u : (radius <= 16u ? 3u : 4u));
    GraphicsImage chain[5];
    chain[0] = base;
    u32 w = GraphicsImage_width(&base);
    u32 h = GraphicsImage_height(&base);
    f32 scaleOff = (f32) radius * 0.08f;
    for (u32 i = 0u; i < levels; i++) {
        u32 nw = (w + 1u) >> 1;
        u32 nh = (h + 1u) >> 1;
        if (nw < 1u)
            nw = 1u;
        if (nh < 1u)
            nh = 1u;
        chain[i + 1u] = GraphicsImage(g, arena, nw, nh, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&chain[i + 1u]))
            return false;
        if (!Compositor_dispatchKawase(g, arena, s_scopeKawaseDownShader,
                                       &chain[i + 1u], &chain[i], scaleOff, clampEdge, 0u)) {
            return false;
        }
        w = nw;
        h = nh;
    }

    GraphicsImage cur = chain[levels];
    for (i32 i = (i32) levels - 1; i >= 0; i--) {
        u32 uw = GraphicsImage_width(&chain[i]);
        u32 uh = GraphicsImage_height(&chain[i]);
        GraphicsImage up = GraphicsImage(g, arena, uw, uh, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&up))
            return false;
        if (!Compositor_dispatchKawase(g, arena, s_scopeKawaseUpShader,
                                       &up, &cur, 0.5f + scaleOff, clampEdge, 1u)) {
            return false;
        }
        cur = up;
    }
    *outBlurred = cur;
    return true;
}

/**
 * Renders one backdrop, foreground, or whole-element filter scope over
 * vpointer-backed GraphicsImage buffers.
 * Shader pipelines from collage_scope.metal are cached once per Graphics context;
 * software-uma falls back to CPU reference passes when no GPU device is active.
 * @param g          active Graphics context
 * @param arena      per-frame ImageArena for intermediate images and uniforms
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
 * @return true on success, false on validation or submission failure
 */
bool CompositorScope_render(Graphics g, CompositorArena arena,
                            CompositorScopeKind scope,
                            const GraphicsImage *baseline,
                            const GraphicsImage *decoration, i32 decX, i32 decY,
                            const GraphicsImage *content, i32 contentX, i32 contentY,
                            u32 blurRadius,
                            GraphicsImage *outImage) {
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !outImage ||
        !GraphicsImage_isValid(baseline) ||
        !GraphicsImage_isValid(decoration) ||
        !GraphicsImage_isValid(content))
        return false;

    u32 blurH = 0u;
    u32 blurV = 0u;
    u32 blend = 0u;
    if (!Compositor_isSoftwareDriver(g)) {
        if (!Compositor_ensureScopeShaders(g, &blurH, &blurV, &blend))
            return false;
    }

    (discard) Graphics_attachPool(g, ImageArena_pool(arena));
    GraphicsImage canvas = Graphics_copy(g, arena, GraphicsImage_imageConst(baseline));
    if (!GraphicsImage_isValid(&canvas))
        return false;

    i32 decW = (i32) GraphicsImage_width(decoration);
    i32 decH = (i32) GraphicsImage_height(decoration);
    GraphicsRect decRect = GraphicsRect_4(decX, decY, decX + decW, decY + decH);
    GraphicsRect noClip = GraphicsRect_0();

    if (scope == COMPOSITOR_SCOPE_BACKDROP) {
        GraphicsImage blurredBase = GraphicsImage();
        if (!Compositor_runSeparableBlur(g, arena, blurH, blurV, baseline, blurRadius, &blurredBase))
            return false;
        Graphics_setScissor(g, decRect.x0, decRect.y0, decRect.x1, decRect.y1);
        if (!Graphics_copyTo(g, &canvas, -(i32) blurRadius, -(i32) blurRadius, GraphicsImage_imageConst(&blurredBase)))
            return false;
        Graphics_resetScissor(g);
        if (!Compositor_runBlendOver(g, arena, blend, &canvas, decoration, decX, decY, noClip) ||
            !Compositor_runBlendOver(g, arena, blend, &canvas, content, contentX, contentY, decRect))
            return false;
    } else if (scope == COMPOSITOR_SCOPE_FOREGROUND) {
        GraphicsImage blurredContent = GraphicsImage();
        if (!Compositor_runSeparableBlur(g, arena, blurH, blurV, content, blurRadius, &blurredContent))
            return false;
        if (!Compositor_runBlendOver(g, arena, blend, &canvas, decoration, decX, decY, noClip) ||
            !Compositor_runBlendOver(g, arena, blend, &canvas, &blurredContent,
                                     contentX - (i32) blurRadius, contentY - (i32) blurRadius, decRect))
            return false;
    } else if (scope == COMPOSITOR_SCOPE_ELEMENT) {
        GraphicsImage group = GraphicsImage(g, arena, (u32) decW, (u32) decH, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&group))
            return false;
        Graphics_setTarget(g, GraphicsImage_image(&group));
        if (!Graphics_clear(g, COLOR_CLEAR_RGBA))
            return false;
        if (!Compositor_runBlendOver(g, arena, blend, &group, decoration, 0, 0, noClip) ||
            !Compositor_runBlendOver(g, arena, blend, &group, content, contentX - decX, contentY - decY, noClip))
            return false;
        GraphicsImage blurredGroup = GraphicsImage();
        if (!Compositor_runSeparableBlur(g, arena, blurH, blurV, &group, blurRadius, &blurredGroup))
            return false;
        if (!Compositor_runBlendOver(g, arena, blend, &canvas, &blurredGroup,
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

/** ---------------------------------------------------------------- Live ElementFilter & 17-Mode Blending */

static f32 compClampF(f32 v, f32 lo, f32 hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static f32 compSdRounded(f32 px, f32 py, f32 bx, f32 by,
                         f32 tl, f32 tr, f32 br, f32 bl)
{
    f32 r = (px > 0.0f) ? ((py > 0.0f) ? br : tr) : ((py > 0.0f) ? bl : tl);
    f32 maxR = bx < by ? bx : by;
    r = compClampF(r, 0.0f, maxR);
    f32 qx = fabsf(px) - bx + r;
    f32 qy = fabsf(py) - by + r;
    f32 mx = qx > 0.0f ? qx : 0.0f;
    f32 my = qy > 0.0f ? qy : 0.0f;
    f32 inside = qx > qy ? qx : qy;
    if (inside > 0.0f)
        inside = 0.0f;

    return inside + sqrtf(mx * mx + my * my) - r;
}

static bool compHasColorFilter(CompositorFilterParams f)
{
    return fabsf(f.brightness - 1.0f) > 1e-4f ||
           fabsf(f.contrast - 1.0f) > 1e-4f ||
           fabsf(f.saturation - 1.0f) > 1e-4f ||
           f.grayscale > 1e-4f ||
           fabsf(f.hueRotate) > 1e-3f ||
           f.invert > 1e-4f ||
           f.sepia > 1e-4f;
}

static f32 compLum(f32 r, f32 g, f32 b)
{
    return 0.30f * r + 0.59f * g + 0.11f * b;
}

static f32 compSat(f32 r, f32 g, f32 b)
{
    f32 mx = r > g ? r : g;
    if (b > mx)
        mx = b;

    f32 mn = r < g ? r : g;
    if (b < mn)
        mn = b;

    return mx - mn;
}

static fn compSetLum(f32 c[3], f32 l)
{
    f32 d = l - compLum(c[0], c[1], c[2]);
    c[0] += d;
    c[1] += d;
    c[2] += d;
    f32 nl = compLum(c[0], c[1], c[2]);
    f32 mn = c[0] < c[1] ? c[0] : c[1];
    if (c[2] < mn)
        mn = c[2];

    f32 mx = c[0] > c[1] ? c[0] : c[1];
    if (c[2] > mx)
        mx = c[2];

    if (mn < 0.0f && nl != mn) {
        f32 k = nl / (nl - mn);
        c[0] = nl + (c[0] - nl) * k;
        c[1] = nl + (c[1] - nl) * k;
        c[2] = nl + (c[2] - nl) * k;
    }
    if (mx > 1.0f && mx != nl) {
        f32 k = (1.0f - nl) / (mx - nl);
        c[0] = nl + (c[0] - nl) * k;
        c[1] = nl + (c[1] - nl) * k;
        c[2] = nl + (c[2] - nl) * k;
    }
    c[0] = compClampF(c[0], 0.0f, 1.0f);
    c[1] = compClampF(c[1], 0.0f, 1.0f);
    c[2] = compClampF(c[2], 0.0f, 1.0f);
}

static fn compSetSat(f32 c[3], f32 s)
{
    f32 mn = c[0] < c[1] ? c[0] : c[1];
    if (c[2] < mn)
        mn = c[2];

    f32 mx = c[0] > c[1] ? c[0] : c[1];
    if (c[2] > mx)
        mx = c[2];

    if (mx <= mn) {
        c[0] = 0.0f;
        c[1] = 0.0f;
        c[2] = 0.0f;
        return;
    }

    f32 k = s / (mx - mn);
    c[0] = (c[0] - mn) * k;
    c[1] = (c[1] - mn) * k;
    c[2] = (c[2] - mn) * k;
}

static f32 compSoftLightCh(f32 cb, f32 cs)
{
    if (cs <= 0.5f)
        return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);

    f32 d = cb <= 0.25f ? (((16.0f * cb - 12.0f) * cb + 4.0f) * cb) : sqrtf(cb);
    return cb + (2.0f * cs - 1.0f) * (d - cb);
}

static fn compEvalBlend(const f32 cb[3], const f32 cs[3], u32 mode, f32 out[3])
{
    switch (mode) {
        case 1u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] * cs[k];
            return;
        case 2u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] + cs[k] - cb[k] * cs[k];
            return;
        case 3u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] <= 0.5f ? 2.0f * cb[k] * cs[k] : 1.0f - 2.0f * (1.0f - cb[k]) * (1.0f - cs[k]);
            return;
        case 4u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] < cs[k] ? cb[k] : cs[k];
            return;
        case 5u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] > cs[k] ? cb[k] : cs[k];
            return;
        case 6u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] <= 0.0f ? 0.0f : (cs[k] >= 1.0f ? 1.0f : compClampF(cb[k] / (1.0f - cs[k]), 0.0f, 1.0f));
            return;
        case 7u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] >= 1.0f ? 1.0f : (cs[k] <= 0.0f ? 0.0f : 1.0f - compClampF((1.0f - cb[k]) / cs[k], 0.0f, 1.0f));
            return;
        case 8u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cs[k] <= 0.5f ? 2.0f * cb[k] * cs[k] : 1.0f - 2.0f * (1.0f - cb[k]) * (1.0f - cs[k]);
            return;
        case 9u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = compSoftLightCh(cb[k], cs[k]);
            return;
        case 10u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = fabsf(cb[k] - cs[k]);
            return;
        case 11u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = cb[k] + cs[k] - 2.0f * cb[k] * cs[k];
            return;
        case 12u:
            out[0] = cs[0];
            out[1] = cs[1];
            out[2] = cs[2];
            compSetSat(out, compSat(cb[0], cb[1], cb[2]));
            compSetLum(out, compLum(cb[0], cb[1], cb[2]));
            return;
        case 13u:
            out[0] = cb[0];
            out[1] = cb[1];
            out[2] = cb[2];
            compSetSat(out, compSat(cs[0], cs[1], cs[2]));
            compSetLum(out, compLum(cb[0], cb[1], cb[2]));
            return;
        case 14u:
            out[0] = cs[0];
            out[1] = cs[1];
            out[2] = cs[2];
            compSetLum(out, compLum(cb[0], cb[1], cb[2]));
            return;
        case 15u:
            out[0] = cb[0];
            out[1] = cb[1];
            out[2] = cb[2];
            compSetLum(out, compLum(cs[0], cs[1], cs[2]));
            return;
        case 16u:
            for (u32 k = 0u; k < 3u; k++)
                out[k] = compClampF(cb[k] + cs[k], 0.0f, 1.0f);
            return;
        default:
            out[0] = cs[0];
            out[1] = cs[1];
            out[2] = cs[2];
            return;
    }
}

static bool compSwColorFilter(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                              const GraphicsImage *src, CollageColorFilterUniform u)
{
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;

    f32 bright = u.brightness > 0.0f ? u.brightness : 0.0f;
    f32 cont = u.contrast > 0.0f ? u.contrast : 0.0f;
    f32 satv = u.saturation > 0.0f ? u.saturation : 0.0f;
    f32 gray = compClampF(u.grayscale, 0.0f, 1.0f);
    f32 sep = compClampF(u.sepia, 0.0f, 1.0f);
    f32 inv = compClampF(u.invert, 0.0f, 1.0f);
    f32 rad = u.hueRotate * (3.1415926535f / 180.0f);
    f32 hCos = cosf(rad);
    f32 hSin = sinf(rad);

    for (u32 y = 0u; y < u.height; y++) {
        for (u32 x = 0u; x < u.width; x++) {
            bytes soff = (bytes) y * (bytes) u.srcStrideBytes + (bytes) x * 4u;
            bytes doff = (bytes) y * (bytes) u.dstStrideBytes + (bytes) x * 4u;
            u8 aByte = srcBase[soff + 3u];
            if (aByte == 0u) {
                dstBase[doff + 0u] = 0u;
                dstBase[doff + 1u] = 0u;
                dstBase[doff + 2u] = 0u;
                dstBase[doff + 3u] = 0u;
                continue;
            }
            f32 r = ((f32) srcBase[soff + 0u] / 255.0f) * bright;
            f32 g = ((f32) srcBase[soff + 1u] / 255.0f) * bright;
            f32 b = ((f32) srcBase[soff + 2u] / 255.0f) * bright;
            r = (r - 0.5f) * cont + 0.5f;
            g = (g - 0.5f) * cont + 0.5f;
            b = (b - 0.5f) * cont + 0.5f;

            if (gray > 0.0f) {
                f32 l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                r = r + (l - r) * gray;
                g = g + (l - g) * gray;
                b = b + (l - b) * gray;
            }
            if (sep > 0.0f) {
                f32 sr = 0.393f * r + 0.769f * g + 0.189f * b;
                f32 sg = 0.349f * r + 0.686f * g + 0.168f * b;
                f32 sb = 0.272f * r + 0.534f * g + 0.131f * b;
                r = r + (sr - r) * sep;
                g = g + (sg - g) * sep;
                b = b + (sb - b) * sep;
            }
            if (fabsf(satv - 1.0f) > 1e-4f) {
                f32 l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                r = l + (r - l) * satv;
                g = l + (g - l) * satv;
                b = l + (b - l) * satv;
            }
            if (fabsf(u.hueRotate) > 1e-3f) {
                f32 nr = r * (0.213f + hCos * 0.787f - hSin * 0.213f) +
                         g * (0.715f - hCos * 0.715f - hSin * 0.715f) +
                         b * (0.072f - hCos * 0.072f + hSin * 0.928f);
                f32 ng = r * (0.213f - hCos * 0.213f + hSin * 0.143f) +
                         g * (0.715f + hCos * 0.285f + hSin * 0.140f) +
                         b * (0.072f - hCos * 0.072f - hSin * 0.283f);
                f32 nb = r * (0.213f - hCos * 0.213f - hSin * 0.787f) +
                         g * (0.715f - hCos * 0.715f + hSin * 0.715f) +
                         b * (0.072f + hCos * 0.928f + hSin * 0.072f);
                r = nr;
                g = ng;
                b = nb;
            }
            if (inv > 0.0f) {
                f32 cr = compClampF(r, 0.0f, 1.0f);
                f32 cg = compClampF(g, 0.0f, 1.0f);
                f32 cb = compClampF(b, 0.0f, 1.0f);
                r = cr + ((1.0f - cr) - cr) * inv;
                g = cg + ((1.0f - cg) - cg) * inv;
                b = cb + ((1.0f - cb) - cb) * inv;
            }

            dstBase[doff + 0u] = Compositor_floatToU8(r);
            dstBase[doff + 1u] = Compositor_floatToU8(g);
            dstBase[doff + 2u] = Compositor_floatToU8(b);
            dstBase[doff + 3u] = aByte;
        }
    }

    return true;
}

static bool compSwBlendMode(ImagePool pool, ImagePool aux, const GraphicsImage *dst,
                            const GraphicsImage *src, CollageBlendModeUniform u)
{
    u8 *dstBase = compMapBuffer(pool, aux, dst);
    const u8 *srcBase = compMapBuffer(pool, aux, src);
    if (!dstBase || !srcBase)
        return false;

    bool hasClip = u.clipX1 > u.clipX0 && u.clipY1 > u.clipY0;
    bool hasMask = u.rectW > 0.0f && u.rectH > 0.0f;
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

            f32 cov = 1.0f;
            if (hasMask) {
                f32 hx = u.rectW * 0.5f;
                f32 hy = u.rectH * 0.5f;
                f32 dist = compSdRounded(((f32) x + 0.5f) - (u.rectX + hx),
                                         ((f32) y + 0.5f) - (u.rectY + hy),
                                         hx, hy, u.radiusTL, u.radiusTR, u.radiusBR, u.radiusBL);
                cov = compClampF(0.5f - dist, 0.0f, 1.0f);
                if (cov <= 1e-4f)
                    continue;
            }

            bytes soff = (bytes) sy * (bytes) u.srcStrideBytes + (bytes) sx * 4u;
            bytes doff = (bytes) y * (bytes) u.dstStrideBytes + (bytes) x * 4u;
            f32 cs[3] = {
                (f32) srcBase[soff + 0u] / 255.0f,
                (f32) srcBase[soff + 1u] / 255.0f,
                (f32) srcBase[soff + 2u] / 255.0f
            };
            f32 saRaw = (f32) srcBase[soff + 3u] / 255.0f;
            f32 cb[3] = {
                (f32) dstBase[doff + 0u] / 255.0f,
                (f32) dstBase[doff + 1u] / 255.0f,
                (f32) dstBase[doff + 2u] / 255.0f
            };
            f32 da = (f32) dstBase[doff + 3u] / 255.0f;

            if (u.replaceMode != 0u) {
                dstBase[doff + 0u] = Compositor_floatToU8(cb[0] + (cs[0] - cb[0]) * cov);
                dstBase[doff + 1u] = Compositor_floatToU8(cb[1] + (cs[1] - cb[1]) * cov);
                dstBase[doff + 2u] = Compositor_floatToU8(cb[2] + (cs[2] - cb[2]) * cov);
                dstBase[doff + 3u] = Compositor_floatToU8(da + (saRaw - da) * cov);
                continue;
            }

            f32 sa = saRaw * cov;
            if (sa <= 1e-5f)
                continue;

            f32 blended[3];
            compEvalBlend(cb, cs, u.blendMode, blended);
            f32 outA = sa + da * (1.0f - sa);
            f32 invA = outA > 1e-6f ? 1.0f / outA : 0.0f;
            for (u32 k = 0u; k < 3u; k++) {
                f32 premul = (1.0f - da) * (cs[k] * sa) + (1.0f - sa) * (cb[k] * da) + (sa * da) * blended[k];
                dstBase[doff + k] = Compositor_floatToU8(premul * invA);
            }
            dstBase[doff + 3u] = Compositor_floatToU8(outA);
        }
    }

    return true;
}

static bool compRunColorFilter(Graphics g, CompositorArena arena,
                               const GraphicsImage *src, CompositorFilterParams f,
                               GraphicsImage *outImg)
{
    u32 w = GraphicsImage_width(src);
    u32 h = GraphicsImage_height(src);
    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);

    GraphicsImage dst = GraphicsImage(g, arena, w, h, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&dst))
        return false;

    CollageColorFilterUniform u;
    memset(&u, 0, sizeof(CollageColorFilterUniform));
    u.width = w;
    u.height = h;
    u.srcStrideBytes = GraphicsImage_strideBytes(src);
    u.dstStrideBytes = GraphicsImage_strideBytes(&dst);
    u.brightness = f.brightness;
    u.contrast = f.contrast;
    u.saturation = f.saturation;
    u.grayscale = f.grayscale;
    u.hueRotate = f.hueRotate;
    u.invert = f.invert;
    u.sepia = f.sepia;

    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;

        if (!compSwColorFilter(Graphics_pool(g), arenaPool, &dst, src, u))
            return false;

        *outImg = dst;
        return true;
    }

    vpointer uAddr = ImageArena_alloc(arena, sizeof(CollageColorFilterUniform), 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof(CollageColorFilterUniform)))
        return false;

    Graphics_setTarget(g, GraphicsImage_image(&dst));
    if (!Graphics_dispatchWithSource(g, s_scopeColorFilterShader, GraphicsImage_imageConst(src), w, h, 1u, uAddr, sizeof(CollageColorFilterUniform)))
        return false;

    *outImg = dst;
    return true;
}

static bool compRunBlendMode(Graphics g, CompositorArena arena, GraphicsImage *dst,
                             const GraphicsImage *src, i32 dstX, i32 dstY,
                             Rect maskRect, CornerRadius radius, Rect clip,
                             u32 blendMode, bool replaceMode)
{
    CollageBlendModeUniform u;
    memset(&u, 0, sizeof(CollageBlendModeUniform));
    u.dstWidth = GraphicsImage_width(dst);
    u.dstHeight = GraphicsImage_height(dst);
    u.dstStrideBytes = GraphicsImage_strideBytes(dst);
    u.srcWidth = GraphicsImage_width(src);
    u.srcHeight = GraphicsImage_height(src);
    u.srcStrideBytes = GraphicsImage_strideBytes(src);
    u.dstX = dstX;
    u.dstY = dstY;
    if (clip.width > 0.0f && clip.height > 0.0f) {
        u.clipX0 = (i32) floorf(clip.x);
        u.clipY0 = (i32) floorf(clip.y);
        u.clipX1 = (i32) ceilf(clip.x + clip.width);
        u.clipY1 = (i32) ceilf(clip.y + clip.height);
    }
    u.blendMode = blendMode;
    u.rectX = maskRect.x;
    u.rectY = maskRect.y;
    u.rectW = maskRect.width;
    u.rectH = maskRect.height;
    u.radiusTL = radius.topLeft;
    u.radiusTR = radius.topRight;
    u.radiusBR = radius.bottomRight;
    u.radiusBL = radius.bottomLeft;
    u.replaceMode = replaceMode ? 1u : 0u;

    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);

    if (Compositor_isSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;

        return compSwBlendMode(Graphics_pool(g), arenaPool, dst, src, u);
    }

    vpointer uAddr = ImageArena_alloc(arena, sizeof(CollageBlendModeUniform), 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof(CollageBlendModeUniform)))
        return false;

    Graphics_setTarget(g, GraphicsImage_image(dst));
    return Graphics_dispatchWithSource(g, s_scopeBlendModeShader, GraphicsImage_imageConst(src), u.srcWidth, u.srcHeight, 1u,
                                       uAddr, sizeof(CollageBlendModeUniform));
}

bool Compositor_applyBackdropFilter(Graphics g, CompositorArena arena,
                                    GraphicsImage *target, Rect region,
                                    CornerRadius radius, Rect clip,
                                    CompositorFilterParams filter)
{
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !GraphicsImage_isValid(target))
        return false;

    u32 blurR = filter.blurRadius > 0.0f ? (u32) ceilf(filter.blurRadius) : 0u;
    if (blurR > 24u)
        blurR = 24u;

    bool hasColor = compHasColorFilter(filter);
    if (blurR == 0u && !hasColor)
        return true;

    u32 blurH = 0u;
    u32 blurV = 0u;
    u32 blend = 0u;
    if (!Compositor_isSoftwareDriver(g)) {
        if (!Compositor_ensureScopeShaders(g, &blurH, &blurV, &blend))
            return false;
    }

    i32 tw = (i32) GraphicsImage_width(target);
    i32 th = (i32) GraphicsImage_height(target);
    i32 pad = (i32) blurR;
    i32 rx0 = (i32) floorf(region.x) - pad;
    i32 ry0 = (i32) floorf(region.y) - pad;
    i32 rx1 = (i32) ceilf(region.x + region.width) + pad;
    i32 ry1 = (i32) ceilf(region.y + region.height) + pad;
    if (rx0 < 0)
        rx0 = 0;

    if (ry0 < 0)
        ry0 = 0;

    if (rx1 > tw)
        rx1 = tw;

    if (ry1 > th)
        ry1 = th;

    if (rx1 <= rx0 || ry1 <= ry0)
        return true;

    GraphicsImage cur = Graphics_copy(g, arena, target, rx0, ry0, rx1, ry1);
    if (!GraphicsImage_isValid(&cur))
        return false;

    i32 curX = rx0;
    i32 curY = ry0;
    if (blurR > 0u) {
        GraphicsImage blurred = GraphicsImage();
        if (!Compositor_runBlur(g, arena, &cur, blurR, filter.blurMode, true, &blurred))
            return false;

        cur = blurred;
    }

    if (hasColor) {
        GraphicsImage filtered = GraphicsImage();
        if (!compRunColorFilter(g, arena, &cur, filter, &filtered))
            return false;

        cur = filtered;
    }

    return compRunBlendMode(g, arena, target, &cur, curX, curY, region, radius, clip, 0u, true);
}

bool Compositor_compositeLayer(Graphics g, CompositorArena arena,
                               GraphicsImage *dst, const GraphicsImage *src,
                               i32 dstX, i32 dstY, Rect maskRect,
                               CornerRadius radius, Rect clip,
                               u32 blendMode, CompositorFilterParams filter)
{
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !GraphicsImage_isValid(dst) || !GraphicsImage_isValid(src))
        return false;

    u32 blurH = 0u;
    u32 blurV = 0u;
    u32 blend = 0u;
    if (!Compositor_isSoftwareDriver(g)) {
        if (!Compositor_ensureScopeShaders(g, &blurH, &blurV, &blend))
            return false;
    }

    GraphicsImage cur = *src;
    i32 curX = dstX;
    i32 curY = dstY;
    Rect effMask = maskRect;

    u32 blurR = filter.blurRadius > 0.0f ? (u32) ceilf(filter.blurRadius) : 0u;
    if (blurR > 24u)
        blurR = 24u;

    if (blurR > 0u) {
        GraphicsImage blurred = GraphicsImage();
        if (!Compositor_runBlur(g, arena, &cur, blurR, filter.blurMode, false, &blurred))
            return false;

        cur = blurred;
        curX -= (i32) blurR;
        curY -= (i32) blurR;
        effMask = Rect_0();
    }

    if (compHasColorFilter(filter)) {
        GraphicsImage filtered = GraphicsImage();
        if (!compRunColorFilter(g, arena, &cur, filter, &filtered))
            return false;

        cur = filtered;
    }

    return compRunBlendMode(g, arena, dst, &cur, curX, curY, effMask, radius, clip, blendMode, false);
}
