/** source/source.c -- SceneSource, disk image loading, and GPU textured-quad rendering. */

#include "type/re_type.h"
#include "vex.h"
#include "source/source_internal.h"
#include "nio/compositor_memory.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * SceneSource descriptor, platform-backed disk image loader (PNG/JPEG/WebP),
 * and hardware-accelerated textured-quad image renderer supporting bilinear
 * scaling, aspect fit modes, rounded-corner SDF clipping, opacity, and rotation.
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: Source (compositor/source/source.c)
 * ============================================================================
 * Bridges disk image assets and SceneSources into GPU GraphicsImage quads.
 *
 * --CONSTRUCTORS-------------------------
 * public   SceneSource_3                constructs SceneSource value
 *
 * --FUNCTIONS----------------------------
 * public   Compositor_loadImageFile     decodes disk image into ImageArena GraphicsImage
 * public   Compositor_drawImage         renders scaled/rounded/rotated image quad
 * ============================================================================
 */

SceneSource SceneSource_3(const Image *sceneImage, u64 sceneVersion, Rect eventRect)
{
    SceneSource s;
    memset(&s, 0, sizeof(SceneSource));
    s.sceneImage = sceneImage;
    s.sceneVersion = sceneVersion;
    s.eventRect = eventRect;
    return s;
}

private bool sourceIsSoftwareDriver(Graphics g)
{
    string name = Graphics_driverName(g);
    return name != nullptr && name[0] == 's' && name[1] == 'o' && name[2] == 'f' && name[3] == 't';
}

private any s_imgCachedGraphicsPtr = nullptr;
private u32 s_imgCachedShader = 0u;

static f32 srcClamp(f32 v, f32 lo, f32 hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

private u32 sourceEnsureImageShader(Graphics g)
{
    if (s_imgCachedGraphicsPtr == g.pointer && s_imgCachedShader != 0u)
        return s_imgCachedShader;

    static string paths[4] = {
        "vex/graphvex/compositor/shader/msl/collage_image.metal",
        "worktree/vex/graphvex/compositor/shader/msl/collage_image.metal",
        "shader/msl/collage_image.metal",
        "/Users/vexgraph/~v/worktree/vex/graphvex/compositor/shader/msl/collage_image.metal"
    };
    u32 id = 0u;
    for (u32 i = 0u; i < 4u && id == 0u; i++)
        id = Graphics_registerRender(g, paths[i], "collage_image_vert:collage_image_frag");
    if (id != 0u) {
        s_imgCachedGraphicsPtr = g.pointer;
        s_imgCachedShader = id;
    }
    return id;
}

bool Compositor_loadImageFile(Graphics g, ImageArena arena, string path,
                              u32 maxDimension, GraphicsImage *outImage)
{
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !path || !outImage)
        return false;

    u8 *pixels = nullptr;
    u32 w = 0u;
    u32 h = 0u;
    if (!Compositor_decodeImageRgba8(path, maxDimension, &pixels, &w, &h))
        return false;

    GraphicsImage img = GraphicsImage(g, arena, w, h, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&img)) {
        Compositor_freeDecodedRgba8(pixels);
        return false;
    }

    ImagePool pool = ImageArena_pool(arena);
    u8 *dst = (u8*) ImageMemory_map(pool, GraphicsImage_data(&img));
    if (!dst) {
        Compositor_freeDecodedRgba8(pixels);
        return false;
    }

    u32 dstStride = GraphicsImage_strideBytes(&img);
    bytes rowBytes = (bytes) w * 4u;
    for (u32 y = 0u; y < h; y++)
        memcpy(dst + (bytes) y * (bytes) dstStride, pixels + (bytes) y * rowBytes, rowBytes);

    Compositor_freeDecodedRgba8(pixels);
    *outImage = img;
    return true;
}

;;GETTER
private GraphicsImage *animFramesField(AnimatedImage a)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).frames;
}

;;SETTER
private fn animSetFramesField(AnimatedImage a, GraphicsImage *f)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).frames = f;
}

;;GETTER
private u32 *animDelaysField(AnimatedImage a)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return nullptr;

    return (*x).delaysMs;
}

;;SETTER
private fn animSetDelaysField(AnimatedImage a, u32 *d)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).delaysMs = d;
}

;;GETTER
private u32 animCountField(AnimatedImage a)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).frameCount;
}

;;SETTER
private fn animSetCountField(AnimatedImage a, u32 n)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).frameCount = n;
}

;;GETTER
private u32 animWidthField(AnimatedImage a)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).width;
}

;;SETTER
private fn animSetSizeFields(AnimatedImage a, u32 w, u32 h)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return;

    (*x).width = w;
    (*x).height = h;
}

;;GETTER
private u32 animHeightField(AnimatedImage a)
{
    AnimatedImageData *x = a.pointer;

    if (!x || x == FREED)
        return 0u;

    return (*x).height;
}

AnimatedImage Compositor_loadAnimatedImageFile(Graphics g, ImageArena arena,
                                                string path, u32 maxDimension)
{
    AnimatedImage empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !path)
        return empty;

    u8 **rawFrames = nullptr;
    u32 *rawDelays = nullptr;
    u32 count = 0u;
    u32 w = 0u;
    u32 h = 0u;
    if (!Compositor_decodeGifFrames(path, maxDimension, &rawFrames, &rawDelays, &count, &w, &h))
        return empty;

    AnimatedImageData *data = (AnimatedImageData*) MemoryArena_alloc(Compositor_arena(), TYPE_BYTE_ARRAY, sizeof(AnimatedImageData));
    GraphicsImage *frames = (GraphicsImage*) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(GraphicsImage));
    u32 *delays = (u32*) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(u32));
    if (!data || !frames || !delays) {
        MemoryArena_free(Compositor_arena(), data);
        MemoryArena_free(Compositor_arena(), frames);
        MemoryArena_free(Compositor_arena(), delays);
        Compositor_freeDecodedGifFrames(rawFrames, rawDelays, count);
        return empty;
    }

    memset(data, 0, sizeof(AnimatedImageData));
    AnimatedImage anim;
    anim.id = TYPE_BYTE_ARRAY;
    anim.pointer = data;
    memset(frames, 0, (bytes) count * sizeof(GraphicsImage));
    ImagePool pool = ImageArena_pool(arena);
    u32 validCount = 0u;
    for (u32 i = 0u; i < count; i++) {
        GraphicsImage img = GraphicsImage(g, arena, w, h, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&img))
            continue;
        u8 *dst = (u8*) ImageMemory_map(pool, GraphicsImage_data(&img));
        if (!dst)
            continue;
        u32 stride = GraphicsImage_strideBytes(&img);
        bytes rowBytes = (bytes) w * 4u;
        for (u32 y = 0u; y < h; y++)
            memcpy(dst + (bytes) y * (bytes) stride, rawFrames[i] + (bytes) y * rowBytes, rowBytes);
        frames[validCount] = img;
        delays[validCount] = rawDelays[i];
        validCount = validCount + 1u;
    }
    Compositor_freeDecodedGifFrames(rawFrames, rawDelays, count);

    if (validCount == 0u) {
        MemoryArena_free(Compositor_arena(), delays);
        MemoryArena_free(Compositor_arena(), frames);
        Object_free(anim);
        return empty;
    }

    animSetFramesField(anim, frames);
    animSetDelaysField(anim, delays);
    animSetCountField(anim, validCount);
    animSetSizeFields(anim, w, h);
    return anim;
}

AnimatedImage Compositor_proceduralAnimatedImage(Graphics g, ImageArena arena,
                                                    u32 width, u32 height, u32 frameCount)
{
    AnimatedImage empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || width == 0u || height == 0u)
        return empty;

    u32 count = frameCount > 0u ? frameCount : 16u;
    if (count > 120u)
        count = 120u;

    AnimatedImageData *data = (AnimatedImageData*) MemoryArena_alloc(Compositor_arena(), TYPE_BYTE_ARRAY, sizeof(AnimatedImageData));
    GraphicsImage *frames = (GraphicsImage*) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(GraphicsImage));
    u32 *delays = (u32*) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(u32));
    if (!data || !frames || !delays) {
        MemoryArena_free(Compositor_arena(), data);
        MemoryArena_free(Compositor_arena(), frames);
        MemoryArena_free(Compositor_arena(), delays);
        return empty;
    }

    memset(data, 0, sizeof(AnimatedImageData));
    AnimatedImage anim;
    anim.id = TYPE_BYTE_ARRAY;
    anim.pointer = data;
    memset(frames, 0, (bytes) count * sizeof(GraphicsImage));
    ImagePool pool = ImageArena_pool(arena);

    for (u32 f = 0u; f < count; f++) {
        GraphicsImage img = GraphicsImage(g, arena, width, height, PIXEL_FORMAT_RGBA8_UNORM);
        if (!GraphicsImage_isValid(&img))
            continue;
        u8 *dst = (u8*) ImageMemory_map(pool, GraphicsImage_data(&img));
        if (!dst)
            continue;
        u32 stride = GraphicsImage_strideBytes(&img);
        f32 phase = ((f32) f / (f32) count) * 6.2831853f;
        f32 orbX = (f32) width * (0.5f + 0.28f * cosf(phase));
        f32 orbY = (f32) height * (0.5f + 0.28f * sinf(phase * 2.0f));
        for (u32 y = 0u; y < height; y++) {
            u8 *row = dst + (bytes) y * (bytes) stride;
            for (u32 x = 0u; x < width; x++) {
                f32 u = (f32) x / (f32) width;
                f32 v = (f32) y / (f32) height;
                f32 dx = (f32) x - orbX;
                f32 dy = (f32) y - orbY;
                f32 dist = sqrtf(dx * dx + dy * dy);
                f32 ring = 0.5f + 0.5f * sinf(dist * 0.14f - phase * 2.0f);
                f32 glow = expf(-(dx * dx + dy * dy) / ((f32) width * (f32) height * 0.08f));
                f32 rf = 0.12f + 0.45f * ring + 0.43f * glow;
                f32 gf = 0.18f + 0.42f * (1.0f - v) + 0.40f * glow;
                f32 bf = 0.35f + 0.45f * u + 0.20f * ring;
                bytes off = (bytes) x * 4u;
                row[off + 0u] = (u8) (srcClamp(rf, 0.0f, 1.0f) * 255.0f);
                row[off + 1u] = (u8) (srcClamp(gf, 0.0f, 1.0f) * 255.0f);
                row[off + 2u] = (u8) (srcClamp(bf, 0.0f, 1.0f) * 255.0f);
                row[off + 3u] = 255u;
            }
        }
        frames[f] = img;
        delays[f] = 45u;
    }

    animSetFramesField(anim, frames);
    animSetDelaysField(anim, delays);
    animSetCountField(anim, count);
    animSetSizeFields(anim, width, height);
    return anim;
}

;;DECONSTRUCT
fn AnimatedImage_destroy(AnimatedImage *anim)
{
    if (!anim)
        return;

    AnimatedImage handle = *anim;
    if (!handle.pointer || handle.pointer == FREED)
        return;

    MemoryArena_free(Compositor_arena(), animDelaysField(handle));
    MemoryArena_free(Compositor_arena(), animFramesField(handle));
    Object_free(*anim);
}

u32 AnimatedImage_frameCount(AnimatedImage anim)
{
    return animCountField(anim);
}

u32 AnimatedImage_frameDelayMs(AnimatedImage anim, u32 index)
{
    u32 n = animCountField(anim);
    u32 *d = animDelaysField(anim);
    if (!anim.pointer || anim.pointer == FREED || !d || index >= n)
        return 100u;

    return d[index] > 0u ? d[index] : 100u;
}

GraphicsImage AnimatedImage_frame(AnimatedImage anim, u32 index)
{
    u32 n = animCountField(anim);
    GraphicsImage *f = animFramesField(anim);
    if (!anim.pointer || anim.pointer == FREED || !f || n == 0u)
        return GraphicsImage();

    return f[index % n];
}

u32 AnimatedImage_width(AnimatedImage anim)
{
    return animWidthField(anim);
}

u32 AnimatedImage_height(AnimatedImage anim)
{
    return animHeightField(anim);
}

static f32 srcSrgbToLinear(f32 c)
{
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static f32 srcLinearToSrgb(f32 c)
{
    if (c < 0.0f)
        c = 0.0f;

    if (c > 1.0f)
        c = 1.0f;

    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

static u8 srcFloatToU8(f32 v)
{
    if (v <= 0.0f)
        return 0u;

    if (v >= 1.0f)
        return 255u;

    return (u8) (v * 255.0f + 0.5f);
}

static f32 srcSdRoundedBox(f32 px, f32 py, f32 bx, f32 by,
                           f32 tl, f32 tr, f32 br, f32 bl)
{
    f32 r = (px > 0.0f) ? ((py > 0.0f) ? br : tr) : ((py > 0.0f) ? bl : tl);
    f32 maxR = bx < by ? bx : by;
    r = srcClamp(r, 0.0f, maxR);
    f32 qx = fabsf(px) - bx + r;
    f32 qy = fabsf(py) - by + r;
    f32 mx = qx > 0.0f ? qx : 0.0f;
    f32 my = qy > 0.0f ? qy : 0.0f;
    f32 inside = qx > qy ? qx : qy;
    if (inside > 0.0f)
        inside = 0.0f;

    return inside + sqrtf(mx * mx + my * my) - r;
}

static bool sourceInvertH3(const f32 h[9], f32 inv[9])
{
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

private bool sourceSwDrawImage(ImagePool dstPool, ImagePool srcPool,
                               const Image *target, const Image *src, ImagePrim p)
{
    const GraphicsImage *dstGi = Image_asGraphicsConst(target);
    const GraphicsImage *srcGi = Image_asGraphicsConst(src);
    if (!dstGi)
        return false;

    if (!srcGi)
        return Image_isBacking(src);

    u8 *dst = (u8*) ImageMemory_map(dstPool, GraphicsImage_data(dstGi));
    if (!dst && srcPool.pointer && srcPool.pointer != FREED)
        dst = (u8*) ImageMemory_map(srcPool, GraphicsImage_data(dstGi));

    ImagePool primaryPool = (srcPool.pointer && srcPool.pointer != FREED) ? srcPool : dstPool;
    const u8 *sbuf = (const u8*) ImageMemory_map(primaryPool, GraphicsImage_data(srcGi));
    if (!sbuf && dstPool.pointer && dstPool.pointer != FREED)
        sbuf = (const u8*) ImageMemory_map(dstPool, GraphicsImage_data(srcGi));

    if (!dst || !sbuf)
        return false;

    u32 dw = Image_width(target);
    u32 dh = Image_height(target);
    u32 dStride = Image_strideBytes(target);
    u32 sw = Image_width(src);
    u32 sh = Image_height(src);
    u32 sStride = Image_strideBytes(src);
    if (dw == 0u || dh == 0u || sw == 0u || sh == 0u)
        return true;

    bool hasClip = p.clipX1 > p.clipX0 && p.clipY1 > p.clipY0;
    bool hasRad = p.radiusTL > 0.0f || p.radiusTR > 0.0f || p.radiusBR > 0.0f || p.radiusBL > 0.0f;
    bool hasMatrix = (p.flags & IMAGE_PRIM_MATRIX) != 0u;
    f32 invH[9];
    if (hasMatrix && !sourceInvertH3(p.h, invH))
        return true;
    f32 op = srcClamp(p.opacity, 0.0f, 1.0f);

    for (u32 y = 0u; y < dh; y++) {
        f32 py = (f32) y + 0.5f;
        if (hasClip && (py < p.clipY0 || py > p.clipY1))
            continue;

        for (u32 x = 0u; x < dw; x++) {
            f32 px = (f32) x + 0.5f;
            if (hasClip && (px < p.clipX0 || px > p.clipX1))
                continue;

            f32 lx = px;
            f32 ly = py;
            if (hasMatrix) {
                f32 hx = invH[0] * px + invH[1] * py + invH[2];
                f32 hy = invH[3] * px + invH[4] * py + invH[5];
                f32 hw = invH[6] * px + invH[7] * py + invH[8];
                if (fabsf(hw) < 1e-5f)
                    continue;
                lx = hx / hw;
                ly = hy / hw;
            } else if (fabsf(p.rotXRad) > 1e-5f || fabsf(p.rotYRad) > 1e-5f) {
                f32 cx = cosf(p.rotXRad);
                f32 sxr = sinf(p.rotXRad);
                f32 cy = cosf(p.rotYRad);
                f32 syr = sinf(p.rotYRad);
                f32 cz = cosf(p.rotationRad);
                f32 sz = sinf(p.rotationRad);
                f32 r00 = cy * cz;
                f32 r01 = sxr * syr * cz - cx * sz;
                f32 r02 = cx * syr * cz + sxr * sz;
                f32 r10 = cy * sz;
                f32 r11 = sxr * syr * sz + cx * cz;
                f32 r12 = cx * syr * sz - sxr * cz;
                f32 r20 = -syr;
                f32 r21 = sxr * cy;
                f32 r22 = cx * cy;
                f32 d = p.perspective > 1.0f ? p.perspective : 900.0f;
                f32 u = px - p.pivotX;
                f32 v = py - p.pivotY;
                f32 denom = r22 * d - r02 * u - r12 * v;
                if (fabsf(denom) < 1e-4f)
                    continue;
                f32 t = (r22 * d) / denom;
                if (t <= 0.0f)
                    continue;
                f32 wx = t * u;
                f32 wy = t * v;
                f32 wz = d * (1.0f - t);
                lx = p.pivotX + r00 * wx + r10 * wy + r20 * wz;
                ly = p.pivotY + r01 * wx + r11 * wy + r21 * wz;
            } else if (fabsf(p.rotationRad) > 1e-5f) {
                f32 dx = px - p.pivotX;
                f32 dy = py - p.pivotY;
                f32 c = cosf(-p.rotationRad);
                f32 s = sinf(-p.rotationRad);
                lx = p.pivotX + dx * c - dy * s;
                ly = p.pivotY + dx * s + dy * c;
            }

            if (lx < p.x || lx > p.x + p.width || ly < p.y || ly > p.y + p.height)
                continue;

            f32 cov = 1.0f;
            if (hasRad) {
                f32 hx = p.width * 0.5f;
                f32 hy = p.height * 0.5f;
                f32 dist = srcSdRoundedBox(lx - (p.x + hx), ly - (p.y + hy), hx, hy,
                                           p.radiusTL, p.radiusTR, p.radiusBR, p.radiusBL);
                cov = srcClamp(0.5f - dist, 0.0f, 1.0f);
                if (cov <= 1e-4f)
                    continue;
            }

            f32 u = p.uvX + ((lx - p.x) / p.width) * p.uvW;
            f32 v = p.uvY + ((ly - p.y) / p.height) * p.uvH;
            i32 sx = (i32) (srcClamp(u, 0.0f, 1.0f) * (f32) (sw - 1u) + 0.5f);
            i32 sy = (i32) (srcClamp(v, 0.0f, 1.0f) * (f32) (sh - 1u) + 0.5f);
            f32 sa = 0.0f;
            f32 sr = 0.0f;
            f32 sg = 0.0f;
            f32 sb = 0.0f;
            if (Image_format(src) == PIXEL_FORMAT_NV12) {
                bytes yOff = (bytes) sy * (bytes) sStride + (bytes) sx;
                bytes uvBase = (bytes) sh * (bytes) sStride;
                u32 uvW = (sw + 1u) / 2u;
                bytes uvOff = uvBase + (bytes) (sy / 2) * (bytes) (uvW * 2u) + (bytes) ((sx / 2) * 2);
                f32 yv = ((f32) sbuf[yOff] - 16.0f) / 219.0f;
                if (yv < 0.0f)
                    yv = 0.0f;
                f32 cb = ((f32) sbuf[uvOff + 0u] - 128.0f) / 224.0f;
                f32 cr = ((f32) sbuf[uvOff + 1u] - 128.0f) / 224.0f;
                sa = cov * op;
                sr = srcSrgbToLinear(srcClamp(yv + 1.5748f * cr, 0.0f, 1.0f)) * sa;
                sg = srcSrgbToLinear(srcClamp(yv - 0.187324f * cb - 0.468124f * cr, 0.0f, 1.0f)) * sa;
                sb = srcSrgbToLinear(srcClamp(yv + 1.8556f * cb, 0.0f, 1.0f)) * sa;
            } else {
                bytes soff = (bytes) sy * (bytes) sStride + (bytes) sx * 4u;
                sa = ((f32) sbuf[soff + 3u] / 255.0f) * cov * op;
                if (sa <= 1e-5f)
                    continue;
                sr = srcSrgbToLinear((f32) sbuf[soff + 0u] / 255.0f) * sa;
                sg = srcSrgbToLinear((f32) sbuf[soff + 1u] / 255.0f) * sa;
                sb = srcSrgbToLinear((f32) sbuf[soff + 2u] / 255.0f) * sa;
            }
            if (sa <= 1e-5f)
                continue;

            bytes doff = (bytes) y * (bytes) dStride + (bytes) x * 4u;
            f32 da = (f32) dst[doff + 3u] / 255.0f;
            f32 dr = srcSrgbToLinear((f32) dst[doff + 0u] / 255.0f) * da;
            f32 dg = srcSrgbToLinear((f32) dst[doff + 1u] / 255.0f) * da;
            f32 db = srcSrgbToLinear((f32) dst[doff + 2u] / 255.0f) * da;

            f32 invSa = 1.0f - sa;
            f32 oa = srcClamp(sa + da * invSa, 0.0f, 1.0f);
            f32 invOa = oa > 1e-6f ? 1.0f / oa : 0.0f;
            dst[doff + 0u] = srcFloatToU8(srcLinearToSrgb((sr + dr * invSa) * invOa));
            dst[doff + 1u] = srcFloatToU8(srcLinearToSrgb((sg + dg * invSa) * invOa));
            dst[doff + 2u] = srcFloatToU8(srcLinearToSrgb((sb + db * invSa) * invOa));
            dst[doff + 3u] = srcFloatToU8(oa);
        }
    }

    return true;
}

private bool sourceDrawImageInternal(Graphics g, CompositorArena arena, Image *target,
                                    const Image *src, Rect bounds, CornerRadius radius,
                                    f32 opacity, f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                    f32 perspective, f32 pivotX, f32 pivotY,
                                    const f32 h[9], Rect clip, CollageClip roundedClip, u32 fitMode)
{
    if (!g.pointer || g.pointer == FREED || !arena.pointer || arena.pointer == FREED || !Image_isValid(target) || !Image_isValid(src))
        return false;

    if (bounds.width <= 0.0f || bounds.height <= 0.0f || opacity <= 0.0f)
        return true;

    f32 sw = (f32) Image_width(src);
    f32 sh = (f32) Image_height(src);
    if (sw <= 0.0f || sh <= 0.0f)
        return true;

    f32 dx = bounds.x;
    f32 dy = bounds.y;
    f32 dw = bounds.width;
    f32 dh = bounds.height;
    f32 uvX = 0.0f;
    f32 uvY = 0.0f;
    f32 uvW = 1.0f;
    f32 uvH = 1.0f;

    if (fitMode == 1u) {
        f32 sAspect = sw / sh;
        f32 dAspect = dw / dh;
        if (sAspect > dAspect) {
            f32 fitH = dw / sAspect;
            dy += (dh - fitH) * 0.5f;
            dh = fitH;
        } else {
            f32 fitW = dh * sAspect;
            dx += (dw - fitW) * 0.5f;
            dw = fitW;
        }
    } else if (fitMode == 2u) {
        f32 sAspect = sw / sh;
        f32 dAspect = dw / dh;
        if (sAspect > dAspect) {
            uvW = dAspect / sAspect;
            uvX = (1.0f - uvW) * 0.5f;
        } else {
            uvH = sAspect / dAspect;
            uvY = (1.0f - uvH) * 0.5f;
        }
    } else if (fitMode == 3u) {
        uvX = 0.0f;
        uvY = 0.0f;
        uvW = 1.0f;
        uvH = 1.0f;
    } else if (fitMode == 0u || (fitMode >= 4u && fitMode <= 11u)) {
        f32 ax = 0.0f;
        f32 ay = 0.0f;
        if (fitMode == 4u || fitMode == 7u || fitMode == 10u)
            ax = 0.5f;
        else if (fitMode == 5u || fitMode == 8u || fitMode == 11u)
            ax = 1.0f;

        if (fitMode == 6u || fitMode == 7u || fitMode == 8u)
            ay = 0.5f;
        else if (fitMode == 9u || fitMode == 10u || fitMode == 11u)
            ay = 1.0f;

        if (sw > dw) {
            uvW = dw / sw;
            uvX = (1.0f - uvW) * ax;
        } else {
            dx = bounds.x + (dw - sw) * ax;
            dw = sw;
            uvX = 0.0f;
            uvW = 1.0f;
        }

        if (sh > dh) {
            uvH = dh / sh;
            uvY = (1.0f - uvH) * ay;
        } else {
            dy = bounds.y + (dh - sh) * ay;
            dh = sh;
            uvY = 0.0f;
            uvH = 1.0f;
        }
    }

    ImagePrim prim;
    memset(&prim, 0, sizeof(ImagePrim));
    prim.x = dx;
    prim.y = dy;
    prim.width = dw;
    prim.height = dh;
    prim.uvX = uvX;
    prim.uvY = uvY;
    prim.uvW = uvW;
    prim.uvH = uvH;
    prim.radiusTL = radius.topLeft;
    prim.radiusTR = radius.topRight;
    prim.radiusBR = radius.bottomRight;
    prim.radiusBL = radius.bottomLeft;
    if (clip.width > 0.0f && clip.height > 0.0f) {
        prim.clipX0 = clip.x;
        prim.clipY0 = clip.y;
        prim.clipX1 = clip.x + clip.width;
        prim.clipY1 = clip.y + clip.height;
    }
    prim.opacity = opacity;
    prim.rotationRad = rotZRad;
    prim.pivotX = pivotX;
    prim.pivotY = pivotY;
    prim.rotXRad = rotXRad;
    prim.rotYRad = rotYRad;
    prim.perspective = perspective;
    if (h) {
        prim.flags |= IMAGE_PRIM_MATRIX;
        for (u32 k = 0u; k < 9u; k++)
            prim.h[k] = h[k];
    }
    if ((roundedClip.flags & COLLAGE_CLIP_ACTIVE) != 0u &&
        (roundedClip.flags & (COLLAGE_CLIP_ROUNDED | COLLAGE_CLIP_MATRIX)) != 0u) {
        prim.clipLocalX = roundedClip.bounds.x;
        prim.clipLocalY = roundedClip.bounds.y;
        prim.clipLocalW = roundedClip.bounds.width;
        prim.clipLocalH = roundedClip.bounds.height;
        prim.clipRadiusTL = roundedClip.radius.topLeft;
        prim.clipRadiusTR = roundedClip.radius.topRight;
        prim.clipRadiusBR = roundedClip.radius.bottomRight;
        prim.clipRadiusBL = roundedClip.radius.bottomLeft;
        if ((roundedClip.flags & COLLAGE_CLIP_ROUNDED) != 0u)
            prim.flags |= IMAGE_PRIM_CLIP_ROUNDED;

        if ((roundedClip.flags & COLLAGE_CLIP_MATRIX) != 0u) {
            prim.flags |= IMAGE_PRIM_CLIP_MATRIX;
            for (u32 k = 0u; k < 9u; k++)
                prim.clipInvH[k] = roundedClip.invH[k];
        }
    }

    if (sourceIsSoftwareDriver(g)) {
        if (!Graphics_submit(g))
            return false;

        return sourceSwDrawImage(Graphics_pool(g), ImageArena_pool(arena), target, src, prim);
    }

    u32 shaderId = sourceEnsureImageShader(g);
    if (shaderId == 0u)
        return false;

    ImagePool arenaPool = ImageArena_pool(arena);
    (discard) Graphics_attachPool(g, arenaPool);

    vpointer primAddr = ImageArena_alloc(arena, sizeof(ImagePrim), 32u);
    if (primAddr == 0u || !ImageMemory_write(arenaPool, primAddr, &prim, sizeof(ImagePrim)))
        return false;

    ImagePassUniform u;
    memset(&u, 0, sizeof(ImagePassUniform));
    u.dstWidth = Image_width(target);
    u.dstHeight = Image_height(target);
    u.dstStrideBytes = Image_strideBytes(target);
    u.srcWidth = Image_width(src);
    u.srcHeight = Image_height(src);
    u.srcStrideBytes = Image_strideBytes(src);
    if (Image_isBacking(src))
        u.srcFormat = Image_format(src) == PIXEL_FORMAT_NV12 ? 3u : 2u;
    else
        u.srcFormat = Image_format(src) == PIXEL_FORMAT_NV12 ? 1u : 0u;

    vpointer uAddr = ImageArena_alloc(arena, sizeof(ImagePassUniform), 32u);
    if (uAddr == 0u || !ImageMemory_write(arenaPool, uAddr, &u, sizeof(ImagePassUniform)))
        return false;

    Graphics_setTarget(g, target);
    return Graphics_drawWithSource(g, shaderId, src, primAddr, 0u, 1u, uAddr, sizeof(ImagePassUniform));
}

bool Compositor_drawImageTransform(Graphics g, CompositorArena arena, Image *target,
                                   const Image *src, Rect bounds, CornerRadius radius,
                                   f32 opacity, f32 rotXRad, f32 rotYRad, f32 rotZRad,
                                   f32 perspective, f32 pivotX, f32 pivotY,
                                   Rect clip, u32 fitMode)
{
    return sourceDrawImageInternal(g, arena, target, src, bounds, radius,
                                   opacity, rotXRad, rotYRad, rotZRad,
                                   perspective, pivotX, pivotY, nullptr, clip, CollageClip_0(), fitMode);
}

bool Compositor_drawImageMatrix(Graphics g, CompositorArena arena, Image *target,
                                const Image *src, Rect bounds, CornerRadius radius,
                                f32 opacity, const f32 h[9], Rect clip, u32 fitMode)
{
    return sourceDrawImageInternal(g, arena, target, src, bounds, radius,
                                   opacity, 0.0f, 0.0f, 0.0f,
                                   0.0f, 0.0f, 0.0f, h, clip, CollageClip_0(), fitMode);
}

bool Compositor_drawImageClipped(Graphics g, CompositorArena arena, Image *target,
                                 const Image *src, Rect bounds, CornerRadius radius,
                                 f32 opacity, const f32 h[9], Rect clip,
                                 CollageClip roundedClip, u32 fitMode)
{
    return sourceDrawImageInternal(g, arena, target, src, bounds, radius,
                                   opacity, 0.0f, 0.0f, 0.0f,
                                   0.0f, 0.0f, 0.0f, h, clip, roundedClip, fitMode);
}

bool Compositor_drawImage(Graphics g, CompositorArena arena, Image *target,
                          const Image *src, Rect bounds, CornerRadius radius,
                          f32 opacity, f32 rotationRad, f32 pivotX, f32 pivotY,
                          Rect clip, u32 fitMode)
{
    return Compositor_drawImageTransform(g, arena, target, src, bounds, radius,
                                        opacity, 0.0f, 0.0f, rotationRad, 0.0f,
                                        pivotX, pivotY, clip, fitMode);
}
