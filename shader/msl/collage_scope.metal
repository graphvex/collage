#include <metal_stdlib>
using namespace metal;

struct BlurUniform {
    uint srcWidth;
    uint srcHeight;
    uint srcStrideBytes;
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    int offsetX;
    int offsetY;
    int radius;
};

struct KawaseUniform {
    uint srcWidth;
    uint srcHeight;
    uint srcStrideBytes;
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    float offset;
    uint clampEdge;
};

struct BlendUniform {
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    uint srcWidth;
    uint srcHeight;
    uint srcStrideBytes;
    int dstX;
    int dstY;
    int clipX0;
    int clipY0;
    int clipX1;
    int clipY1;
};

struct ColorFilterUniform {
    uint width;
    uint height;
    uint srcStrideBytes;
    uint dstStrideBytes;
    float brightness;
    float contrast;
    float saturation;
    float grayscale;
    float hueRotate;
    float invert;
    float sepia;
    float _pad0;
};

struct BlendModeUniform {
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    uint srcWidth;
    uint srcHeight;
    uint srcStrideBytes;
    int dstX;
    int dstY;
    int clipX0;
    int clipY0;
    int clipX1;
    int clipY1;
    uint blendMode;
    float rectX;
    float rectY;
    float rectW;
    float rectH;
    float radiusTL;
    float radiusTR;
    float radiusBR;
    float radiusBL;
    uint replaceMode;
    uint _pad0;
    uint _pad1;
};

static inline float srgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : pow((c + 0.055f) / 1.055f, 2.4f);
}

static inline float linearToSrgb(float c) {
    c = clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * pow(c, 1.0f / 2.4f) - 0.055f;
}

static inline float4 readLinearPremul(device const uchar *buf, uint strideBytes, int x, int y, uint w, uint h) {
    if (x < 0 || y < 0 || uint(x) >= w || uint(y) >= h) {
        return float4(0.0f);
    }
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    float a = float(buf[off + 3]) / 255.0f;
    float r = srgbToLinear(float(buf[off + 0]) / 255.0f) * a;
    float g = srgbToLinear(float(buf[off + 1]) / 255.0f) * a;
    float b = srgbToLinear(float(buf[off + 2]) / 255.0f) * a;
    return float4(r, g, b, a);
}

static inline float4 readLinearPremulClamp(device const uchar *buf, uint strideBytes,
                                           int x, int y, uint w, uint h, uint clampEdge) {
    if (w == 0u || h == 0u)
        return float4(0.0f);
    if (clampEdge != 0u) {
        int cx = clamp(x, 0, int(w) - 1);
        int cy = clamp(y, 0, int(h) - 1);
        return readLinearPremul(buf, strideBytes, cx, cy, w, h);
    }
    return readLinearPremul(buf, strideBytes, x, y, w, h);
}

static inline float4 sampleLinearPremulBilinear(device const uchar *buf, uint strideBytes,
                                                float fx, float fy, uint w, uint h, uint clampEdge) {
    if (w == 0u || h == 0u)
        return float4(0.0f);
    float px = fx - 0.5f;
    float py = fy - 0.5f;
    int x0 = int(floor(px));
    int y0 = int(floor(py));
    float tx = px - float(x0);
    float ty = py - float(y0);
    float4 c00 = readLinearPremulClamp(buf, strideBytes, x0, y0, w, h, clampEdge);
    float4 c10 = readLinearPremulClamp(buf, strideBytes, x0 + 1, y0, w, h, clampEdge);
    float4 c01 = readLinearPremulClamp(buf, strideBytes, x0, y0 + 1, w, h, clampEdge);
    float4 c11 = readLinearPremulClamp(buf, strideBytes, x0 + 1, y0 + 1, w, h, clampEdge);
    return mix(mix(c00, c10, tx), mix(c01, c11, tx), ty);
}

static inline float4 readSrgbStraight(device const uchar *buf, uint strideBytes, int x, int y, uint w, uint h) {
    if (x < 0 || y < 0 || uint(x) >= w || uint(y) >= h) {
        return float4(0.0f);
    }
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    return float4(float(buf[off + 0]) / 255.0f,
                  float(buf[off + 1]) / 255.0f,
                  float(buf[off + 2]) / 255.0f,
                  float(buf[off + 3]) / 255.0f);
}

static inline void writeLinearPremul(device uchar *buf, uint strideBytes, uint x, uint y, float4 p) {
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    float a = clamp(p.a, 0.0f, 1.0f);
    float invA = a > 1e-6f ? 1.0f / a : 0.0f;
    buf[off + 0] = uchar(clamp(linearToSrgb(p.r * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 1] = uchar(clamp(linearToSrgb(p.g * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 2] = uchar(clamp(linearToSrgb(p.b * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 3] = uchar(clamp(a * 255.0f + 0.5f, 0.0f, 255.0f));
}

static inline void writeSrgbStraight(device uchar *buf, uint strideBytes, uint x, uint y, float4 p) {
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    buf[off + 0] = uchar(clamp(p.r * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 1] = uchar(clamp(p.g * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 2] = uchar(clamp(p.b * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 3] = uchar(clamp(p.a * 255.0f + 0.5f, 0.0f, 255.0f));
}

static inline float scopeSdRoundedBox(float2 p, float2 b, float tl, float tr, float br, float bl) {
    float r = (p.x > 0.0f) ? ((p.y > 0.0f) ? br : tr) : ((p.y > 0.0f) ? bl : tl);
    float maxR = min(b.x, b.y);
    r = clamp(r, 0.0f, maxR);
    float2 q = abs(p) - b + float2(r);
    return min(max(q.x, q.y), 0.0f) + length(max(q, float2(0.0f))) - r;
}

static inline float lum(float3 c) {
    return 0.30f * c.r + 0.59f * c.g + 0.11f * c.b;
}

static inline float sat(float3 c) {
    return max(max(c.r, c.g), c.b) - min(min(c.r, c.g), c.b);
}

static inline float3 clipColor(float3 c) {
    float l = lum(c);
    float n = min(min(c.r, c.g), c.b);
    float x = max(max(c.r, c.g), c.b);
    if (n < 0.0f && l != n) {
        c = l + ((c - l) * l) / (l - n);
    }
    if (x > 1.0f && x != l) {
        c = l + ((c - l) * (1.0f - l)) / (x - l);
    }
    return clamp(c, 0.0f, 1.0f);
}

static inline float3 setLum(float3 c, float l) {
    float d = l - lum(c);
    return clipColor(c + float3(d));
}

static inline float3 setSat(float3 c, float s) {
    float cmin = min(min(c.r, c.g), c.b);
    float cmax = max(max(c.r, c.g), c.b);
    if (cmax <= cmin) {
        return float3(0.0f);
    }
    float3 out = (c - cmin) * (s / (cmax - cmin));
    return out;
}

static inline float softLightCh(float cb, float cs) {
    if (cs <= 0.5f) {
        return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
    }
    float d = (cb <= 0.25f) ? (((16.0f * cb - 12.0f) * cb + 4.0f) * cb) : sqrt(cb);
    return cb + (2.0f * cs - 1.0f) * (d - cb);
}

static inline float3 applyBlendMode(float3 cb, float3 cs, uint mode) {
    switch (mode) {
        case 1u:
            return cb * cs;
        case 2u:
            return cb + cs - cb * cs;
        case 3u:
            return float3(cb.r <= 0.5f ? 2.0f * cb.r * cs.r : 1.0f - 2.0f * (1.0f - cb.r) * (1.0f - cs.r),
                          cb.g <= 0.5f ? 2.0f * cb.g * cs.g : 1.0f - 2.0f * (1.0f - cb.g) * (1.0f - cs.g),
                          cb.b <= 0.5f ? 2.0f * cb.b * cs.b : 1.0f - 2.0f * (1.0f - cb.b) * (1.0f - cs.b));
        case 4u:
            return min(cb, cs);
        case 5u:
            return max(cb, cs);
        case 6u:
            return float3(cb.r <= 0.0f ? 0.0f : (cs.r >= 1.0f ? 1.0f : min(1.0f, cb.r / (1.0f - cs.r))),
                          cb.g <= 0.0f ? 0.0f : (cs.g >= 1.0f ? 1.0f : min(1.0f, cb.g / (1.0f - cs.g))),
                          cb.b <= 0.0f ? 0.0f : (cs.b >= 1.0f ? 1.0f : min(1.0f, cb.b / (1.0f - cs.b))));
        case 7u:
            return float3(cb.r >= 1.0f ? 1.0f : (cs.r <= 0.0f ? 0.0f : 1.0f - min(1.0f, (1.0f - cb.r) / cs.r)),
                          cb.g >= 1.0f ? 1.0f : (cs.g <= 0.0f ? 0.0f : 1.0f - min(1.0f, (1.0f - cb.g) / cs.g)),
                          cb.b >= 1.0f ? 1.0f : (cs.b <= 0.0f ? 0.0f : 1.0f - min(1.0f, (1.0f - cb.b) / cs.b)));
        case 8u:
            return float3(cs.r <= 0.5f ? 2.0f * cb.r * cs.r : 1.0f - 2.0f * (1.0f - cb.r) * (1.0f - cs.r),
                          cs.g <= 0.5f ? 2.0f * cb.g * cs.g : 1.0f - 2.0f * (1.0f - cb.g) * (1.0f - cs.g),
                          cs.b <= 0.5f ? 2.0f * cb.b * cs.b : 1.0f - 2.0f * (1.0f - cb.b) * (1.0f - cs.b));
        case 9u:
            return float3(softLightCh(cb.r, cs.r), softLightCh(cb.g, cs.g), softLightCh(cb.b, cs.b));
        case 10u:
            return abs(cb - cs);
        case 11u:
            return cb + cs - 2.0f * cb * cs;
        case 12u:
            return setLum(setSat(cs, sat(cb)), lum(cb));
        case 13u:
            return setLum(setSat(cb, sat(cs)), lum(cb));
        case 14u:
            return setLum(cs, lum(cb));
        case 15u:
            return setLum(cb, lum(cs));
        case 16u:
            return clamp(cb + cs, 0.0f, 1.0f);
        default:
            return cs;
    }
}

kernel void collage_blur_h_rgba8(device uchar *dst [[buffer(0)]],
                                 device const uchar *src [[buffer(1)]],
                                 constant BlurUniform &u [[buffer(2)]],
                                 uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    int r = max(u.radius, 0);
    float invD = 1.0f / float(2 * r + 1);
    float4 acc = float4(0.0f);
    int sy = int(gid.y) + u.offsetY;
    uint clampEdge = (u.dstWidth == u.srcWidth && u.offsetX == 0) ? 1u : 0u;
    for (int dx = -r; dx <= r; dx++) {
        int sx = int(gid.x) + u.offsetX + dx;
        acc += readLinearPremulClamp(src, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge);
    }
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, acc * invD);
}

kernel void collage_blur_v_rgba8(device uchar *dst [[buffer(0)]],
                                 device const uchar *src [[buffer(1)]],
                                 constant BlurUniform &u [[buffer(2)]],
                                 uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    int r = max(u.radius, 0);
    float invD = 1.0f / float(2 * r + 1);
    float4 acc = float4(0.0f);
    int sx = int(gid.x) + u.offsetX;
    uint clampEdge = (u.dstHeight == u.srcHeight && u.offsetY == 0) ? 1u : 0u;
    for (int dy = -r; dy <= r; dy++) {
        int sy = int(gid.y) + u.offsetY + dy;
        acc += readLinearPremulClamp(src, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge);
    }
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, acc * invD);
}

kernel void collage_blend_over_rgba8(device uchar *dst [[buffer(0)]],
                                     device const uchar *src [[buffer(1)]],
                                     constant BlendUniform &u [[buffer(2)]],
                                     uint2 gid [[thread_position_in_grid]]) {
    int x = u.dstX + int(gid.x);
    int y = u.dstY + int(gid.y);
    if (gid.x >= u.srcWidth || gid.y >= u.srcHeight) return;
    if (x < 0 || y < 0 || uint(x) >= u.dstWidth || uint(y) >= u.dstHeight) return;
    if (u.clipX1 > u.clipX0 && u.clipY1 > u.clipY0) {
        if (x < u.clipX0 || x >= u.clipX1 || y < u.clipY0 || y >= u.clipY1) return;
    }
    float4 s = readLinearPremul(src, u.srcStrideBytes, int(gid.x), int(gid.y), u.srcWidth, u.srcHeight);
    float4 d = readLinearPremul(dst, u.dstStrideBytes, x, y, u.dstWidth, u.dstHeight);
    float4 out = s + d * (1.0f - s.a);
    writeLinearPremul(dst, u.dstStrideBytes, uint(x), uint(y), out);
}

kernel void collage_color_filter_rgba8(device uchar *dst [[buffer(0)]],
                                       device const uchar *src [[buffer(1)]],
                                       constant ColorFilterUniform &u [[buffer(2)]],
                                       uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.width || gid.y >= u.height) return;
    float4 p = readSrgbStraight(src, u.srcStrideBytes, int(gid.x), int(gid.y), u.width, u.height);
    if (p.a <= 1e-5f) {
        writeSrgbStraight(dst, u.dstStrideBytes, gid.x, gid.y, p);
        return;
    }

    float3 c = p.rgb;
    c *= max(u.brightness, 0.0f);
    c = (c - 0.5f) * max(u.contrast, 0.0f) + 0.5f;

    float gAmt = clamp(u.grayscale, 0.0f, 1.0f);
    if (gAmt > 0.0f) {
        float l = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
        c = mix(c, float3(l), gAmt);
    }

    float sp = clamp(u.sepia, 0.0f, 1.0f);
    if (sp > 0.0f) {
        float3 sep = float3(
            dot(c, float3(0.393f, 0.769f, 0.189f)),
            dot(c, float3(0.349f, 0.686f, 0.168f)),
            dot(c, float3(0.272f, 0.534f, 0.131f)));
        c = mix(c, sep, sp);
    }

    if (abs(u.saturation - 1.0f) > 1e-4f) {
        float l = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
        c = mix(float3(l), c, max(u.saturation, 0.0f));
    }

    if (abs(u.hueRotate) > 1e-3f) {
        float rad = u.hueRotate * (3.1415926535f / 180.0f);
        float cs = cos(rad);
        float sn = sin(rad);
        float3 r0 = float3(0.213f + cs * 0.787f - sn * 0.213f,
                           0.715f - cs * 0.715f - sn * 0.715f,
                           0.072f - cs * 0.072f + sn * 0.928f);
        float3 r1 = float3(0.213f - cs * 0.213f + sn * 0.143f,
                           0.715f + cs * 0.285f + sn * 0.140f,
                           0.072f - cs * 0.072f - sn * 0.283f);
        float3 r2 = float3(0.213f - cs * 0.213f - sn * 0.787f,
                           0.715f - cs * 0.715f + sn * 0.715f,
                           0.072f + cs * 0.928f + sn * 0.072f);
        c = float3(dot(c, r0), dot(c, r1), dot(c, r2));
    }

    float inv = clamp(u.invert, 0.0f, 1.0f);
    if (inv > 0.0f) {
        c = mix(c, 1.0f - clamp(c, 0.0f, 1.0f), inv);
    }

    writeSrgbStraight(dst, u.dstStrideBytes, gid.x, gid.y, float4(clamp(c, 0.0f, 1.0f), p.a));
}

kernel void collage_blend_mode_rgba8(device uchar *dst [[buffer(0)]],
                                     device const uchar *src [[buffer(1)]],
                                     constant BlendModeUniform &u [[buffer(2)]],
                                     uint2 gid [[thread_position_in_grid]]) {
    int x = u.dstX + int(gid.x);
    int y = u.dstY + int(gid.y);
    if (gid.x >= u.srcWidth || gid.y >= u.srcHeight) return;
    if (x < 0 || y < 0 || uint(x) >= u.dstWidth || uint(y) >= u.dstHeight) return;
    if (u.clipX1 > u.clipX0 && u.clipY1 > u.clipY0) {
        if (x < u.clipX0 || x >= u.clipX1 || y < u.clipY0 || y >= u.clipY1) return;
    }

    float cov = 1.0f;
    if (u.rectW > 0.0f && u.rectH > 0.0f) {
        float2 halfSize = float2(u.rectW * 0.5f, u.rectH * 0.5f);
        float2 center = float2(u.rectX + halfSize.x, u.rectY + halfSize.y);
        float dist = scopeSdRoundedBox(float2(float(x) + 0.5f, float(y) + 0.5f) - center,
                                       halfSize, u.radiusTL, u.radiusTR, u.radiusBR, u.radiusBL);
        cov = clamp(0.5f - dist, 0.0f, 1.0f);
        if (cov <= 1e-4f) return;
    }

    float4 s = readSrgbStraight(src, u.srcStrideBytes, int(gid.x), int(gid.y), u.srcWidth, u.srcHeight);
    float4 d = readSrgbStraight(dst, u.dstStrideBytes, x, y, u.dstWidth, u.dstHeight);
    if (u.replaceMode != 0u) {
        float3 outRgb = mix(d.rgb, s.rgb, cov);
        float outA = mix(d.a, s.a, cov);
        writeSrgbStraight(dst, u.dstStrideBytes, uint(x), uint(y), float4(outRgb, outA));
        return;
    }

    float sa = s.a * cov;
    if (sa <= 1e-5f) return;
    float da = d.a;
    float3 blended = applyBlendMode(d.rgb, s.rgb, u.blendMode);
    float outA = sa + da * (1.0f - sa);
    float3 premul = (1.0f - da) * (s.rgb * sa) + (1.0f - sa) * (d.rgb * da) + (sa * da) * blended;
    float3 outRgb = outA > 1e-6f ? (premul / outA) : float3(0.0f);
    writeSrgbStraight(dst, u.dstStrideBytes, uint(x), uint(y), float4(clamp(outRgb, 0.0f, 1.0f), clamp(outA, 0.0f, 1.0f)));
}

kernel void collage_gaussian_h_rgba8(device uchar *dst [[buffer(0)]],
                                       device const uchar *src [[buffer(1)]],
                                       constant BlurUniform &u [[buffer(2)]],
                                       uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    int r = max(u.radius, 0);
    float sigma = max(float(r) * 0.45f, 0.8f);
    float invTwoSigmaSq = 1.0f / (2.0f * sigma * sigma);
    float4 acc = float4(0.0f);
    float wSum = 0.0f;
    int sy = int(gid.y) + u.offsetY;
    uint clampEdge = (u.dstWidth == u.srcWidth && u.offsetX == 0) ? 1u : 0u;
    for (int dx = -r; dx <= r; dx++) {
        float w = exp(-float(dx * dx) * invTwoSigmaSq);
        int sx = int(gid.x) + u.offsetX + dx;
        acc += readLinearPremulClamp(src, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge) * w;
        wSum += w;
    }
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, wSum > 0.0f ? acc / wSum : float4(0.0f));
}

kernel void collage_gaussian_v_rgba8(device uchar *dst [[buffer(0)]],
                                       device const uchar *src [[buffer(1)]],
                                       constant BlurUniform &u [[buffer(2)]],
                                       uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    int r = max(u.radius, 0);
    float sigma = max(float(r) * 0.45f, 0.8f);
    float invTwoSigmaSq = 1.0f / (2.0f * sigma * sigma);
    float4 acc = float4(0.0f);
    float wSum = 0.0f;
    int sx = int(gid.x) + u.offsetX;
    uint clampEdge = (u.dstHeight == u.srcHeight && u.offsetY == 0) ? 1u : 0u;
    for (int dy = -r; dy <= r; dy++) {
        float w = exp(-float(dy * dy) * invTwoSigmaSq);
        int sy = int(gid.y) + u.offsetY + dy;
        acc += readLinearPremulClamp(src, u.srcStrideBytes, sx, sy, u.srcWidth, u.srcHeight, clampEdge) * w;
        wSum += w;
    }
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, wSum > 0.0f ? acc / wSum : float4(0.0f));
}

kernel void collage_kawase_down_rgba8(device uchar *dst [[buffer(0)]],
                                        device const uchar *src [[buffer(1)]],
                                        constant KawaseUniform &u [[buffer(2)]],
                                        uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    float scaleX = float(u.srcWidth) / float(max(u.dstWidth, 1u));
    float scaleY = float(u.srcHeight) / float(max(u.dstHeight, 1u));
    float cx = (float(gid.x) + 0.5f) * scaleX;
    float cy = (float(gid.y) + 0.5f) * scaleY;
    float ox = 0.5f + u.offset;
    float oy = 0.5f + u.offset;
    float4 c = sampleLinearPremulBilinear(src, u.srcStrideBytes, cx, cy, u.srcWidth, u.srcHeight, u.clampEdge) * 4.0f;
    c += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - ox, cy - oy, u.srcWidth, u.srcHeight, u.clampEdge);
    c += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + ox, cy - oy, u.srcWidth, u.srcHeight, u.clampEdge);
    c += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - ox, cy + oy, u.srcWidth, u.srcHeight, u.clampEdge);
    c += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + ox, cy + oy, u.srcWidth, u.srcHeight, u.clampEdge);
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, c * 0.125f);
}

kernel void collage_kawase_up_rgba8(device uchar *dst [[buffer(0)]],
                                      device const uchar *src [[buffer(1)]],
                                      constant KawaseUniform &u [[buffer(2)]],
                                      uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    float scaleX = float(u.srcWidth) / float(max(u.dstWidth, 1u));
    float scaleY = float(u.srcHeight) / float(max(u.dstHeight, 1u));
    float cx = (float(gid.x) + 0.5f) * scaleX;
    float cy = (float(gid.y) + 0.5f) * scaleY;
    float o = max(u.offset, 0.5f);
    float4 acc = float4(0.0f);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - o * 2.0f, cy, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + o * 2.0f, cy, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx, cy - o * 2.0f, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx, cy + o * 2.0f, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - o, cy - o, u.srcWidth, u.srcHeight, u.clampEdge) * 2.0f;
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + o, cy - o, u.srcWidth, u.srcHeight, u.clampEdge) * 2.0f;
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - o, cy + o, u.srcWidth, u.srcHeight, u.clampEdge) * 2.0f;
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + o, cy + o, u.srcWidth, u.srcHeight, u.clampEdge) * 2.0f;
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, acc / 12.0f);
}

kernel void collage_kawase_pass_rgba8(device uchar *dst [[buffer(0)]],
                                        device const uchar *src [[buffer(1)]],
                                        constant KawaseUniform &u [[buffer(2)]],
                                        uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;
    float cx = float(gid.x) + 0.5f;
    float cy = float(gid.y) + 0.5f;
    float o = u.offset + 0.5f;
    float4 acc = float4(0.0f);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - o, cy - o, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + o, cy - o, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx - o, cy + o, u.srcWidth, u.srcHeight, u.clampEdge);
    acc += sampleLinearPremulBilinear(src, u.srcStrideBytes, cx + o, cy + o, u.srcWidth, u.srcHeight, u.clampEdge);
    writeLinearPremul(dst, u.dstStrideBytes, gid.x, gid.y, acc * 0.25f);
}
