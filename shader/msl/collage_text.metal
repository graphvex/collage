#include <metal_stdlib>
using namespace metal;

struct GlyphPrim {
    float x;
    float y;
    float width;
    float height;
    float uvX;
    float uvY;
    float uvW;
    float uvH;
    float clipX0;
    float clipY0;
    float clipX1;
    float clipY1;
    uint colorRGBA;
    uint pageIndex;
    float rotationRad;
    float pivotX;
    float pivotY;
    float rotXRad;
    float rotYRad;
    float perspective;
    float h[9];
    uint flags;
    float clipLocalX;
    float clipLocalY;
    float clipLocalW;
    float clipLocalH;
    float clipRadiusTL;
    float clipRadiusTR;
    float clipRadiusBR;
    float clipRadiusBL;
    float clipInvH[9];
    uint _pad0;
};

constant uint GLYPH_PRIM_MATRIX       = 1u;
constant uint GLYPH_PRIM_CLIP_ROUNDED = 2u;
constant uint GLYPH_PRIM_CLIP_MATRIX  = 4u;

static inline float textSdRoundedBox(float2 p, float2 b, float tl, float tr, float br, float bl) {
    float r = (p.x > 0.0f) ? ((p.y > 0.0f) ? br : tr) : ((p.y > 0.0f) ? bl : tl);
    float maxR = min(b.x, b.y);
    r = clamp(r, 0.0f, maxR);
    float2 q = abs(p) - b + float2(r);
    return min(max(q.x, q.y), 0.0f) + length(max(q, float2(0.0f))) - r;
}

struct TextPassUniform {
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    uint glyphCount;
    uint atlasWidth;
    uint atlasHeight;
    uint atlasStrideBytes;
    uint _pad0;
};

static inline float textSrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : pow((c + 0.055f) / 1.055f, 2.4f);
}

static inline float4 textUnpackLinearPremul(uint rgba, float coverage) {
    float a = (float(rgba & 0xFFu) / 255.0f) * coverage;
    if (a <= 0.0f) return float4(0.0f);
    float r = textSrgbToLinear(float((rgba >> 24) & 0xFFu) / 255.0f) * a;
    float g = textSrgbToLinear(float((rgba >> 16) & 0xFFu) / 255.0f) * a;
    float b = textSrgbToLinear(float((rgba >> 8) & 0xFFu) / 255.0f) * a;
    return float4(r, g, b, a);
}

static inline float textSampleAtlasAlpha(device const uchar *atlas,
                                         constant TextPassUniform &u,
                                         float2 uv) {
    if (u.atlasWidth == 0u || u.atlasHeight == 0u) return 0.0f;
    float fx = clamp(uv.x - 0.5f, 0.0f, float(u.atlasWidth - 1u));
    float fy = clamp(uv.y - 0.5f, 0.0f, float(u.atlasHeight - 1u));
    uint x0 = uint(floor(fx));
    uint y0 = uint(floor(fy));
    uint x1 = min(x0 + 1u, u.atlasWidth - 1u);
    uint y1 = min(y0 + 1u, u.atlasHeight - 1u);
    float tx = fx - float(x0);
    float ty = fy - float(y0);

    ulong s = ulong(u.atlasStrideBytes);
    float a00 = float(atlas[ulong(y0) * s + ulong(x0)]) / 255.0f;
    float a10 = float(atlas[ulong(y0) * s + ulong(x1)]) / 255.0f;
    float a01 = float(atlas[ulong(y1) * s + ulong(x0)]) / 255.0f;
    float a11 = float(atlas[ulong(y1) * s + ulong(x1)]) / 255.0f;
    float top = mix(a00, a10, tx);
    float bot = mix(a01, a11, tx);
    return mix(top, bot, ty);
}

struct TextVertOut {
    float4 position [[position]];
    float2 pixelPos;
    float2 atlasUV;
    uint instanceId [[flat]];
};

vertex TextVertOut collage_text_vert(uint vid [[vertex_id]],
                                     uint iid [[instance_id]],
                                     device const GlyphPrim *prims [[buffer(0)]],
                                     constant TextPassUniform &u [[buffer(1)]]) {
    TextVertOut out;
    out.instanceId = iid;
    GlyphPrim g = prims[iid];
    if (g.width <= 0.0f || g.height <= 0.0f || u.dstWidth == 0u || u.dstHeight == 0u) {
        out.position = float4(-2.0f, -2.0f, 0.0f, 1.0f);
        out.pixelPos = float2(0.0f);
        out.atlasUV = float2(0.0f);
        return out;
    }

    float sx = (vid & 1u) ? 1.0f : 0.0f;
    float sy = (vid & 2u) ? 1.0f : 0.0f;
    float2 localCorner = float2(g.x + sx * g.width, g.y + sy * g.height);
    float2 corner = localCorner;
    float w = 1.0f;
    if ((g.flags & GLYPH_PRIM_MATRIX) != 0u) {
        float hx = g.h[0] * localCorner.x + g.h[1] * localCorner.y + g.h[2];
        float hy = g.h[3] * localCorner.x + g.h[4] * localCorner.y + g.h[5];
        float hw = max(g.h[6] * localCorner.x + g.h[7] * localCorner.y + g.h[8], 1e-3f);
        w = hw;
        corner = float2(hx / hw, hy / hw);
    } else if (abs(g.rotXRad) > 1e-5f || abs(g.rotYRad) > 1e-5f || abs(g.rotationRad) > 1e-5f) {
        float2 d = localCorner - float2(g.pivotX, g.pivotY);
        float cx = cos(g.rotXRad);
        float sxr = sin(g.rotXRad);
        float y1 = d.y * cx;
        float z1 = d.y * sxr;
        float cy = cos(g.rotYRad);
        float syr = sin(g.rotYRad);
        float x2 = d.x * cy + z1 * syr;
        float z2 = -d.x * syr + z1 * cy;
        float cz = cos(g.rotationRad);
        float sz = sin(g.rotationRad);
        float x3 = x2 * cz - y1 * sz;
        float y3 = x2 * sz + y1 * cz;
        if (abs(g.rotXRad) > 1e-5f || abs(g.rotYRad) > 1e-5f) {
            float persp = (g.perspective > 1.0f) ? g.perspective : 900.0f;
            float denom = max(persp - z2, 1.0f);
            w = denom / persp;
            corner = float2(g.pivotX + x3 / w, g.pivotY + y3 / w);
        } else {
            corner = float2(g.pivotX + x3, g.pivotY + y3);
        }
    }
    float ndcX = (corner.x / float(u.dstWidth)) * 2.0f - 1.0f;
    float ndcY = 1.0f - (corner.y / float(u.dstHeight)) * 2.0f;

    out.position = float4(ndcX * w, ndcY * w, 0.0f, w);
    out.pixelPos = corner;
    out.atlasUV = float2(g.uvX + sx * g.uvW, g.uvY + sy * g.uvH);
    return out;
}

fragment float4 collage_text_frag(TextVertOut in [[stage_in]],
                                  device const GlyphPrim *prims [[buffer(0)]],
                                  constant TextPassUniform &u [[buffer(1)]],
                                  device const uchar *atlas [[buffer(2)]]) {
    GlyphPrim g = prims[in.instanceId];
    float px = in.position.x;
    float py = in.position.y;

    if (g.clipX1 > g.clipX0 && g.clipY1 > g.clipY0) {
        if (px < g.clipX0 || px > g.clipX1 || py < g.clipY0 || py > g.clipY1) {
            discard_fragment();
        }
    }

    float clipCov = 1.0f;
    if ((g.flags & (GLYPH_PRIM_CLIP_ROUNDED | GLYPH_PRIM_CLIP_MATRIX)) != 0u &&
        g.clipLocalW > 0.0f && g.clipLocalH > 0.0f) {
        float2 cp = float2(px, py);
        if ((g.flags & GLYPH_PRIM_CLIP_MATRIX) != 0u) {
            float chw = g.clipInvH[6] * px + g.clipInvH[7] * py + g.clipInvH[8];
            if (abs(chw) < 1e-5f) discard_fragment();
            cp = float2((g.clipInvH[0] * px + g.clipInvH[1] * py + g.clipInvH[2]) / chw,
                        (g.clipInvH[3] * px + g.clipInvH[4] * py + g.clipInvH[5]) / chw);
        }
        float2 cHalf = float2(g.clipLocalW * 0.5f, g.clipLocalH * 0.5f);
        float2 cCenter = float2(g.clipLocalX + cHalf.x, g.clipLocalY + cHalf.y);
        float cDist = textSdRoundedBox(cp - cCenter, cHalf,
                                       g.clipRadiusTL, g.clipRadiusTR,
                                       g.clipRadiusBR, g.clipRadiusBL);
        float cAa = max(fwidth(cDist), 1e-4f);
        clipCov = clamp(0.5f - cDist / cAa, 0.0f, 1.0f);
        if (clipCov <= 1e-4f) discard_fragment();
    }

    float cov = textSampleAtlasAlpha(atlas, u, in.atlasUV) * clipCov;
    if (cov <= 1e-4f) discard_fragment();
    return textUnpackLinearPremul(g.colorRGBA, cov);
}
