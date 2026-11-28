#include <metal_stdlib>
using namespace metal;

struct ImagePrim {
    float x;
    float y;
    float width;
    float height;
    float uvX;
    float uvY;
    float uvW;
    float uvH;
    float radiusTL;
    float radiusTR;
    float radiusBR;
    float radiusBL;
    float clipX0;
    float clipY0;
    float clipX1;
    float clipY1;
    float opacity;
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
    uint _pad1;
    uint _pad2;
    uint _pad3;
    uint _pad4;
    uint _pad5;
};

constant uint IMAGE_PRIM_MATRIX       = 1u;
constant uint IMAGE_PRIM_CLIP_ROUNDED = 2u;
constant uint IMAGE_PRIM_CLIP_MATRIX  = 4u;

struct ImagePassUniform {
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    uint srcWidth;
    uint srcHeight;
    uint srcStrideBytes;
    uint srcFormat;
    uint _pad1;
};

static inline float imgSrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : pow((c + 0.055f) / 1.055f, 2.4f);
}

static inline float imgSdRoundedBox(float2 p, float2 b, float tl, float tr, float br, float bl) {
    float r = (p.x > 0.0f) ? ((p.y > 0.0f) ? br : tr) : ((p.y > 0.0f) ? bl : tl);
    float maxR = min(b.x, b.y);
    r = clamp(r, 0.0f, maxR);
    float2 q = abs(p) - b + float2(r);
    return min(max(q.x, q.y), 0.0f) + length(max(q, float2(0.0f))) - r;
}

static inline float4 imgReadLinearPremul(device const uchar *src,
                                         texture2d<float, access::read> backingTex0,
                                         texture2d<float, access::read> backingTex1,
                                         constant ImagePassUniform &u,
                                         uint x, uint y) {
    if (u.srcFormat == 3u) {
        float yVal = max(backingTex0.read(uint2(x, y)).r - (16.0f / 255.0f), 0.0f) * (255.0f / 219.0f);
        float2 uv = backingTex1.read(uint2(x >> 1u, y >> 1u)).rg - float2(128.0f / 255.0f);
        float cb = uv.x * (255.0f / 224.0f);
        float cr = uv.y * (255.0f / 224.0f);
        float rSrgb = clamp(yVal + 1.5748f * cr, 0.0f, 1.0f);
        float gSrgb = clamp(yVal - 0.187324f * cb - 0.468124f * cr, 0.0f, 1.0f);
        float bSrgb = clamp(yVal + 1.8556f * cb, 0.0f, 1.0f);
        return float4(imgSrgbToLinear(rSrgb), imgSrgbToLinear(gSrgb), imgSrgbToLinear(bSrgb), 1.0f);
    }
    if (u.srcFormat == 2u) {
        float4 s = backingTex0.read(uint2(x, y));
        float a = s.a;
        return float4(imgSrgbToLinear(s.r) * a, imgSrgbToLinear(s.g) * a, imgSrgbToLinear(s.b) * a, a);
    }
    if (u.srcFormat == 1u) {
        ulong yOff = ulong(y) * ulong(u.srcStrideBytes) + ulong(x);
        ulong uvBase = ulong(u.srcHeight) * ulong(u.srcStrideBytes);
        uint uvW = (u.srcWidth + 1u) >> 1u;
        ulong uvOff = uvBase + ulong(y >> 1u) * ulong(uvW * 2u) + ulong((x >> 1u) * 2u);
        float yVal = max(float(src[yOff]) - 16.0f, 0.0f) * (1.0f / 219.0f);
        float cb = (float(src[uvOff + 0u]) - 128.0f) * (1.0f / 224.0f);
        float cr = (float(src[uvOff + 1u]) - 128.0f) * (1.0f / 224.0f);
        float rSrgb = clamp(yVal + 1.5748f * cr, 0.0f, 1.0f);
        float gSrgb = clamp(yVal - 0.187324f * cb - 0.468124f * cr, 0.0f, 1.0f);
        float bSrgb = clamp(yVal + 1.8556f * cb, 0.0f, 1.0f);
        return float4(imgSrgbToLinear(rSrgb), imgSrgbToLinear(gSrgb), imgSrgbToLinear(bSrgb), 1.0f);
    }
    ulong off = ulong(y) * ulong(u.srcStrideBytes) + ulong(x) * 4ul;
    float a = float(src[off + 3]) / 255.0f;
    float r = imgSrgbToLinear(float(src[off + 0]) / 255.0f) * a;
    float g = imgSrgbToLinear(float(src[off + 1]) / 255.0f) * a;
    float b = imgSrgbToLinear(float(src[off + 2]) / 255.0f) * a;
    return float4(r, g, b, a);
}

static inline float4 imgSampleBilinear(device const uchar *src,
                                       texture2d<float, access::read> backingTex0,
                                       texture2d<float, access::read> backingTex1,
                                       constant ImagePassUniform &u,
                                       float2 uv) {
    if (u.srcWidth == 0u || u.srcHeight == 0u) return float4(0.0f);
    float fx = clamp(uv.x * float(u.srcWidth) - 0.5f, 0.0f, float(u.srcWidth - 1u));
    float fy = clamp(uv.y * float(u.srcHeight) - 0.5f, 0.0f, float(u.srcHeight - 1u));
    uint x0 = uint(floor(fx));
    uint y0 = uint(floor(fy));
    uint x1 = min(x0 + 1u, u.srcWidth - 1u);
    uint y1 = min(y0 + 1u, u.srcHeight - 1u);
    float tx = fx - float(x0);
    float ty = fy - float(y0);

    float4 c00 = imgReadLinearPremul(src, backingTex0, backingTex1, u, x0, y0);
    float4 c10 = imgReadLinearPremul(src, backingTex0, backingTex1, u, x1, y0);
    float4 c01 = imgReadLinearPremul(src, backingTex0, backingTex1, u, x0, y1);
    float4 c11 = imgReadLinearPremul(src, backingTex0, backingTex1, u, x1, y1);
    return mix(mix(c00, c10, tx), mix(c01, c11, tx), ty);
}

struct ImageVertOut {
    float4 position [[position]];
    float2 worldPos;
    float2 localPos;
    float2 uv;
    uint instanceId [[flat]];
};

vertex ImageVertOut collage_image_vert(uint vid [[vertex_id]],
                                       uint iid [[instance_id]],
                                       device const ImagePrim *prims [[buffer(0)]],
                                       constant ImagePassUniform &u [[buffer(1)]]) {
    ImageVertOut out;
    out.instanceId = iid;
    ImagePrim p = prims[iid];
    if (p.width <= 0.0f || p.height <= 0.0f || u.dstWidth == 0u || u.dstHeight == 0u) {
        out.position = float4(-2.0f, -2.0f, 0.0f, 1.0f);
        out.worldPos = float2(0.0f);
        out.localPos = float2(0.0f);
        out.uv = float2(0.0f);
        return out;
    }

    float sx = (vid & 1u) ? 1.0f : 0.0f;
    float sy = (vid & 2u) ? 1.0f : 0.0f;
    float2 localCorner = float2(p.x + sx * p.width, p.y + sy * p.height);
    float2 worldCorner = localCorner;
    float w = 1.0f;
    if ((p.flags & IMAGE_PRIM_MATRIX) != 0u) {
        float hx = p.h[0] * localCorner.x + p.h[1] * localCorner.y + p.h[2];
        float hy = p.h[3] * localCorner.x + p.h[4] * localCorner.y + p.h[5];
        float hw = max(p.h[6] * localCorner.x + p.h[7] * localCorner.y + p.h[8], 1e-3f);
        w = hw;
        worldCorner = float2(hx / hw, hy / hw);
    } else if (abs(p.rotXRad) > 1e-5f || abs(p.rotYRad) > 1e-5f || abs(p.rotationRad) > 1e-5f) {
        float2 d = localCorner - float2(p.pivotX, p.pivotY);
        float cx = cos(p.rotXRad);
        float sxr = sin(p.rotXRad);
        float y1 = d.y * cx;
        float z1 = d.y * sxr;
        float cy = cos(p.rotYRad);
        float syr = sin(p.rotYRad);
        float x2 = d.x * cy + z1 * syr;
        float z2 = -d.x * syr + z1 * cy;
        float cz = cos(p.rotationRad);
        float sz = sin(p.rotationRad);
        float x3 = x2 * cz - y1 * sz;
        float y3 = x2 * sz + y1 * cz;
        if (abs(p.rotXRad) > 1e-5f || abs(p.rotYRad) > 1e-5f) {
            float persp = (p.perspective > 1.0f) ? p.perspective : 900.0f;
            float denom = max(persp - z2, 1.0f);
            w = denom / persp;
            worldCorner = float2(p.pivotX + x3 / w, p.pivotY + y3 / w);
        } else {
            worldCorner = float2(p.pivotX + x3, p.pivotY + y3);
        }
    }

    float ndcX = (worldCorner.x / float(u.dstWidth)) * 2.0f - 1.0f;
    float ndcY = 1.0f - (worldCorner.y / float(u.dstHeight)) * 2.0f;
    out.position = float4(ndcX * w, ndcY * w, 0.0f, w);
    out.worldPos = worldCorner;
    out.localPos = localCorner;
    out.uv = float2(p.uvX + sx * p.uvW, p.uvY + sy * p.uvH);
    return out;
}

fragment float4 collage_image_frag(ImageVertOut in [[stage_in]],
                                   device const ImagePrim *prims [[buffer(0)]],
                                   constant ImagePassUniform &u [[buffer(1)]],
                                   device const uchar *src [[buffer(2)]],
                                   texture2d<float, access::read> backingTex0 [[texture(0)]],
                                   texture2d<float, access::read> backingTex1 [[texture(1)]]) {
    ImagePrim p = prims[in.instanceId];
    float wx = in.position.x;
    float wy = in.position.y;
    if (p.clipX1 > p.clipX0 && p.clipY1 > p.clipY0) {
        if (wx < p.clipX0 || wx > p.clipX1 || wy < p.clipY0 || wy > p.clipY1) {
            discard_fragment();
        }
    }

    float clipCov = 1.0f;
    if ((p.flags & (IMAGE_PRIM_CLIP_ROUNDED | IMAGE_PRIM_CLIP_MATRIX)) != 0u &&
        p.clipLocalW > 0.0f && p.clipLocalH > 0.0f) {
        float2 cp = float2(wx, wy);
        if ((p.flags & IMAGE_PRIM_CLIP_MATRIX) != 0u) {
            float chw = p.clipInvH[6] * wx + p.clipInvH[7] * wy + p.clipInvH[8];
            if (abs(chw) < 1e-5f) discard_fragment();
            cp = float2((p.clipInvH[0] * wx + p.clipInvH[1] * wy + p.clipInvH[2]) / chw,
                        (p.clipInvH[3] * wx + p.clipInvH[4] * wy + p.clipInvH[5]) / chw);
        }
        float2 cHalf = float2(p.clipLocalW * 0.5f, p.clipLocalH * 0.5f);
        float2 cCenter = float2(p.clipLocalX + cHalf.x, p.clipLocalY + cHalf.y);
        float cDist = imgSdRoundedBox(cp - cCenter, cHalf,
                                      p.clipRadiusTL, p.clipRadiusTR,
                                      p.clipRadiusBR, p.clipRadiusBL);
        float cAa = max(fwidth(cDist), 1e-4f);
        clipCov = clamp(0.5f - cDist / cAa, 0.0f, 1.0f);
        if (clipCov <= 1e-4f) discard_fragment();
    }

    float cov = clipCov;
    if (p.radiusTL > 0.0f || p.radiusTR > 0.0f || p.radiusBR > 0.0f || p.radiusBL > 0.0f) {
        float2 halfSize = float2(p.width * 0.5f, p.height * 0.5f);
        float2 center = float2(p.x + halfSize.x, p.y + halfSize.y);
        float dist = imgSdRoundedBox(in.localPos - center, halfSize,
                                     p.radiusTL, p.radiusTR, p.radiusBR, p.radiusBL);
        float aa = max(fwidth(dist), 1e-4f);
        cov *= clamp(0.5f - dist / aa, 0.0f, 1.0f);
        if (cov <= 1e-4f) discard_fragment();
    }

    float4 col = imgSampleBilinear(src, backingTex0, backingTex1, u, in.uv);
    float mult = cov * clamp(p.opacity, 0.0f, 1.0f);
    col *= mult;
    if (col.a <= 1e-5f) discard_fragment();
    return col;
}
