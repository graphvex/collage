#include <metal_stdlib>
using namespace metal;

struct RectPrim {
    float x;
    float y;
    float width;
    float height;
    float radiusTL;
    float radiusTR;
    float radiusBR;
    float radiusBL;
    float clipX0;
    float clipY0;
    float clipX1;
    float clipY1;
    uint fillRGBA;
    uint borderRGBA;
    float borderWidth;
    float shadowBlur;
    uint flags;
    float rotationRad;
    float pivotX;
    float pivotY;
    float borderTop;
    float borderRight;
    float borderBottom;
    float borderLeft;
    float rotXRad;
    float rotYRad;
    float perspective;
    float h[9];
    uint gradType;
    uint gradStopCount;
    uint gradColors[4];
    float gradPositions[4];
    float gradAngleRad;
    float gradCenterX;
    float gradCenterY;
    float gradRadius;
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
};

struct RectPassUniform {
    uint dstWidth;
    uint dstHeight;
    uint dstStrideBytes;
    uint rectCount;
};

constant uint RECT_PRIM_SHADOW       = 1u;
constant uint RECT_PRIM_MATRIX       = 2u;
constant uint RECT_PRIM_GRADIENT     = 4u;
constant uint RECT_PRIM_CLIP_ROUNDED = 8u;
constant uint RECT_PRIM_CLIP_MATRIX  = 16u;

static inline float rectSrgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : pow((c + 0.055f) / 1.055f, 2.4f);
}

static inline float rectLinearToSrgb(float c) {
    c = clamp(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * pow(c, 1.0f / 2.4f) - 0.055f;
}

static inline float4 rectUnpackLinearPremul(uint rgba, float coverage) {
    float a = (float(rgba & 0xFFu) / 255.0f) * coverage;
    if (a <= 0.0f) return float4(0.0f);
    float r = rectSrgbToLinear(float((rgba >> 24) & 0xFFu) / 255.0f) * a;
    float g = rectSrgbToLinear(float((rgba >> 16) & 0xFFu) / 255.0f) * a;
    float b = rectSrgbToLinear(float((rgba >> 8) & 0xFFu) / 255.0f) * a;
    return float4(r, g, b, a);
}

static inline float4 rectReadDstLinear(device const uchar *buf, uint strideBytes, uint x, uint y) {
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    float a = float(buf[off + 3]) / 255.0f;
    float r = rectSrgbToLinear(float(buf[off + 0]) / 255.0f) * a;
    float g = rectSrgbToLinear(float(buf[off + 1]) / 255.0f) * a;
    float b = rectSrgbToLinear(float(buf[off + 2]) / 255.0f) * a;
    return float4(r, g, b, a);
}

static inline void rectWriteDstLinear(device uchar *buf, uint strideBytes, uint x, uint y, float4 p) {
    ulong off = ulong(y) * ulong(strideBytes) + ulong(x) * 4ul;
    float a = clamp(p.a, 0.0f, 1.0f);
    float invA = a > 1e-6f ? 1.0f / a : 0.0f;
    buf[off + 0] = uchar(clamp(rectLinearToSrgb(p.r * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 1] = uchar(clamp(rectLinearToSrgb(p.g * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 2] = uchar(clamp(rectLinearToSrgb(p.b * invA) * 255.0f + 0.5f, 0.0f, 255.0f));
    buf[off + 3] = uchar(clamp(a * 255.0f + 0.5f, 0.0f, 255.0f));
}

// Signed distance to a rounded box centered at origin with half-size b and
// per-corner radii (tl, tr, br, bl). Negative inside, positive outside.
static inline float rectSdRoundedBox(float2 p, float2 b, float tl, float tr, float br, float bl) {
    float r = (p.x > 0.0f) ? ((p.y > 0.0f) ? br : tr) : ((p.y > 0.0f) ? bl : tl);
    float maxR = min(b.x, b.y);
    r = clamp(r, 0.0f, maxR);
    float2 q = abs(p) - b + float2(r);
    return min(max(q.x, q.y), 0.0f) + length(max(q, float2(0.0f))) - r;
}

kernel void collage_rect_pass_rgba8(device uchar *dst [[buffer(0)]],
                                    device const RectPrim *prims [[buffer(1)]],
                                    constant RectPassUniform &u [[buffer(2)]],
                                    uint2 gid [[thread_position_in_grid]]) {
    if (gid.x >= u.dstWidth || gid.y >= u.dstHeight) return;

    float px = float(gid.x) + 0.5f;
    float py = float(gid.y) + 0.5f;
    float4 acc = rectReadDstLinear(dst, u.dstStrideBytes, gid.x, gid.y);

    for (uint i = 0u; i < u.rectCount; i++) {
        RectPrim r = prims[i];
        if (r.width <= 0.0f || r.height <= 0.0f) continue;

        if (r.clipX1 > r.clipX0 && r.clipY1 > r.clipY0) {
            if (px < r.clipX0 || px > r.clipX1 || py < r.clipY0 || py > r.clipY1) continue;
        }

        float pad = ((r.flags & RECT_PRIM_SHADOW) != 0u) ? max(r.shadowBlur * 2.5f, 2.0f) : 1.5f;
        if (px < r.x - pad || px > r.x + r.width + pad ||
            py < r.y - pad || py > r.y + r.height + pad) {
            continue;
        }

        float2 halfSize = float2(r.width * 0.5f, r.height * 0.5f);
        float2 center = float2(r.x + halfSize.x, r.y + halfSize.y);
        float dist = rectSdRoundedBox(float2(px, py) - center, halfSize,
                                      r.radiusTL, r.radiusTR, r.radiusBR, r.radiusBL);

        if ((r.flags & RECT_PRIM_SHADOW) != 0u) {
            float sigma = max(r.shadowBlur * 0.5f, 0.5f);
            float cov = (dist <= 0.0f)
                ? 1.0f
                : exp(-(dist * dist) / (2.0f * sigma * sigma));
            if (cov > 1e-4f) {
                float4 src = rectUnpackLinearPremul(r.fillRGBA, cov);
                acc = src + acc * (1.0f - src.a);
            }
            continue;
        }

        float outerCov = clamp(0.5f - dist, 0.0f, 1.0f);
        if (outerCov <= 0.0f) continue;

        float bt = r.borderTop;
        float br = r.borderRight;
        float bb = r.borderBottom;
        float bl = r.borderLeft;
        if (bt <= 0.0f && br <= 0.0f && bb <= 0.0f && bl <= 0.0f && r.borderWidth > 0.0f) {
            bt = r.borderWidth;
            br = r.borderWidth;
            bb = r.borderWidth;
            bl = r.borderWidth;
        }
        bool anyBorder = (bt > 0.0f || br > 0.0f || bb > 0.0f || bl > 0.0f);
        if (anyBorder && (r.borderRGBA & 0xFFu) != 0u) {
            float iw = r.width - bl - br;
            float ih = r.height - bt - bb;
            float innerCov = 0.0f;
            if (iw > 0.0f && ih > 0.0f) {
                float2 iHalf = float2(iw * 0.5f, ih * 0.5f);
                float2 iCenter = float2(r.x + bl + iHalf.x, r.y + bt + iHalf.y);
                float innerDist = rectSdRoundedBox(
                    float2(px, py) - iCenter, iHalf,
                    max(r.radiusTL - max(bl, bt), 0.0f),
                    max(r.radiusTR - max(br, bt), 0.0f),
                    max(r.radiusBR - max(br, bb), 0.0f),
                    max(r.radiusBL - max(bl, bb), 0.0f));
                innerCov = clamp(0.5f - innerDist, 0.0f, 1.0f);
            }
            float borderCov = clamp(outerCov - innerCov, 0.0f, 1.0f);
            if ((r.fillRGBA & 0xFFu) != 0u) {
                float4 fillSrc = rectUnpackLinearPremul(r.fillRGBA, outerCov);
                acc = fillSrc + acc * (1.0f - fillSrc.a);
            }
            if (borderCov > 0.0f) {
                float4 borderSrc = rectUnpackLinearPremul(r.borderRGBA, borderCov);
                acc = borderSrc + acc * (1.0f - borderSrc.a);
            }
        } else if ((r.fillRGBA & 0xFFu) != 0u) {
            float4 fillSrc = rectUnpackLinearPremul(r.fillRGBA, outerCov);
            acc = fillSrc + acc * (1.0f - fillSrc.a);
        }
    }

    rectWriteDstLinear(dst, u.dstStrideBytes, gid.x, gid.y, acc);
}

// ---------------------------------------------------------------- Hardware-instanced quad pass

struct RectVertOut {
    float4 position [[position]];
    float2 worldPos;
    float2 localPos;
    uint instanceId [[flat]];
};

vertex RectVertOut collage_rect_vert(uint vid [[vertex_id]],
                                     uint iid [[instance_id]],
                                     device const RectPrim *prims [[buffer(0)]],
                                     constant RectPassUniform &u [[buffer(1)]]) {
    RectVertOut out;
    out.instanceId = iid;
    RectPrim r = prims[iid];
    if (r.width <= 0.0f || r.height <= 0.0f || u.dstWidth == 0u || u.dstHeight == 0u) {
        out.position = float4(-2.0f, -2.0f, 0.0f, 1.0f);
        out.worldPos = float2(0.0f);
        out.localPos = float2(0.0f);
        return out;
    }

    float pad = ((r.flags & RECT_PRIM_SHADOW) != 0u) ? max(r.shadowBlur * 2.5f, 2.0f) : 1.5f;
    float x0 = r.x - pad;
    float y0 = r.y - pad;
    float x1 = r.x + r.width + pad;
    float y1 = r.y + r.height + pad;

    float2 localCorner = float2((vid & 1u) ? x1 : x0, (vid & 2u) ? y1 : y0);
    float2 worldCorner = localCorner;
    float w = 1.0f;
    if ((r.flags & RECT_PRIM_MATRIX) != 0u) {
        float hx = r.h[0] * localCorner.x + r.h[1] * localCorner.y + r.h[2];
        float hy = r.h[3] * localCorner.x + r.h[4] * localCorner.y + r.h[5];
        float hw = max(r.h[6] * localCorner.x + r.h[7] * localCorner.y + r.h[8], 1e-3f);
        w = hw;
        worldCorner = float2(hx / hw, hy / hw);
    } else if (abs(r.rotXRad) > 1e-5f || abs(r.rotYRad) > 1e-5f || abs(r.rotationRad) > 1e-5f) {
        float2 d = localCorner - float2(r.pivotX, r.pivotY);
        float cx = cos(r.rotXRad);
        float sx = sin(r.rotXRad);
        float y1 = d.y * cx;
        float z1 = d.y * sx;
        float cy = cos(r.rotYRad);
        float sy = sin(r.rotYRad);
        float x2 = d.x * cy + z1 * sy;
        float z2 = -d.x * sy + z1 * cy;
        float cz = cos(r.rotationRad);
        float sz = sin(r.rotationRad);
        float x3 = x2 * cz - y1 * sz;
        float y3 = x2 * sz + y1 * cz;
        if (abs(r.rotXRad) > 1e-5f || abs(r.rotYRad) > 1e-5f) {
            float persp = (r.perspective > 1.0f) ? r.perspective : 900.0f;
            float denom = max(persp - z2, 1.0f);
            w = denom / persp;
            worldCorner = float2(r.pivotX + x3 / w, r.pivotY + y3 / w);
        } else {
            worldCorner = float2(r.pivotX + x3, r.pivotY + y3);
        }
    }
    float ndcX = (worldCorner.x / float(u.dstWidth)) * 2.0f - 1.0f;
    float ndcY = 1.0f - (worldCorner.y / float(u.dstHeight)) * 2.0f;
    out.position = float4(ndcX * w, ndcY * w, 0.0f, w);
    out.worldPos = worldCorner;
    out.localPos = localCorner;
    return out;
}

static inline float4 rectEvalGradient(RectPrim r, float2 uv, float coverage) {
    uint n = min(r.gradStopCount, 4u);
    if (n == 0u) return float4(0.0f);
    if (n == 1u) return rectUnpackLinearPremul(r.gradColors[0], coverage);

    float t = 0.0f;
    if (r.gradType == 1u) {
        float2 dir = float2(cos(r.gradAngleRad), sin(r.gradAngleRad));
        t = dot(uv - float2(0.5f, 0.5f), dir) + 0.5f;
    } else if (r.gradType == 2u) {
        float rad = max(r.gradRadius, 1e-4f);
        t = length(uv - float2(r.gradCenterX, r.gradCenterY)) / rad;
    } else if (r.gradType == 3u) {
        float2 d = uv - float2(r.gradCenterX, r.gradCenterY);
        float a = atan2(d.y, d.x) - r.gradAngleRad;
        t = fract(a / (2.0f * 3.14159265f));
    }
    t = clamp(t, 0.0f, 1.0f);

    if (t <= r.gradPositions[0]) {
        return rectUnpackLinearPremul(r.gradColors[0], coverage);
    }
    for (uint i = 1u; i < n; i++) {
        if (t <= r.gradPositions[i]) {
            float span = max(r.gradPositions[i] - r.gradPositions[i - 1u], 1e-5f);
            float f = clamp((t - r.gradPositions[i - 1u]) / span, 0.0f, 1.0f);
            float4 c0 = rectUnpackLinearPremul(r.gradColors[i - 1u], 1.0f);
            float4 c1 = rectUnpackLinearPremul(r.gradColors[i], 1.0f);
            return mix(c0, c1, f) * coverage;
        }
    }
    return rectUnpackLinearPremul(r.gradColors[n - 1u], coverage);
}

fragment float4 collage_rect_frag(RectVertOut in [[stage_in]],
                                  device const RectPrim *prims [[buffer(0)]]) {
    RectPrim r = prims[in.instanceId];
    float wx = in.position.x;
    float wy = in.position.y;
    float px = in.localPos.x;
    float py = in.localPos.y;

    if (r.clipX1 > r.clipX0 && r.clipY1 > r.clipY0) {
        if (wx < r.clipX0 || wx > r.clipX1 || wy < r.clipY0 || wy > r.clipY1) {
            discard_fragment();
        }
    }

    float clipCov = 1.0f;
    if ((r.flags & (RECT_PRIM_CLIP_ROUNDED | RECT_PRIM_CLIP_MATRIX)) != 0u &&
        r.clipLocalW > 0.0f && r.clipLocalH > 0.0f) {
        float2 cp = float2(wx, wy);
        if ((r.flags & RECT_PRIM_CLIP_MATRIX) != 0u) {
            float chw = r.clipInvH[6] * wx + r.clipInvH[7] * wy + r.clipInvH[8];
            if (abs(chw) < 1e-5f) discard_fragment();
            cp = float2((r.clipInvH[0] * wx + r.clipInvH[1] * wy + r.clipInvH[2]) / chw,
                        (r.clipInvH[3] * wx + r.clipInvH[4] * wy + r.clipInvH[5]) / chw);
        }
        float2 cHalf = float2(r.clipLocalW * 0.5f, r.clipLocalH * 0.5f);
        float2 cCenter = float2(r.clipLocalX + cHalf.x, r.clipLocalY + cHalf.y);
        float cDist = rectSdRoundedBox(cp - cCenter, cHalf,
                                       r.clipRadiusTL, r.clipRadiusTR,
                                       r.clipRadiusBR, r.clipRadiusBL);
        float cAa = max(fwidth(cDist), 1e-4f);
        clipCov = clamp(0.5f - cDist / cAa, 0.0f, 1.0f);
        if (clipCov <= 1e-4f) discard_fragment();
    }

    float2 halfSize = float2(r.width * 0.5f, r.height * 0.5f);
    float2 center = float2(r.x + halfSize.x, r.y + halfSize.y);
    float dist = rectSdRoundedBox(float2(px, py) - center, halfSize,
                                  r.radiusTL, r.radiusTR, r.radiusBR, r.radiusBL);
    float aa = max(fwidth(dist), 1e-4f);

    if ((r.flags & RECT_PRIM_SHADOW) != 0u) {
        float sigma = max(r.shadowBlur * 0.5f, 0.5f);
        float cov = ((dist <= 0.0f)
            ? 1.0f
            : exp(-(dist * dist) / (2.0f * sigma * sigma))) * clipCov;
        if (cov <= 1e-4f) discard_fragment();
        return rectUnpackLinearPremul(r.fillRGBA, cov);
    }

    float outerCov = clamp(0.5f - dist / aa, 0.0f, 1.0f) * clipCov;
    if (outerCov <= 0.0f) discard_fragment();

    bool hasGrad = ((r.flags & RECT_PRIM_GRADIENT) != 0u) && r.gradType != 0u && r.gradStopCount > 0u;
    float2 uv = float2((px - r.x) / max(r.width, 1e-4f), (py - r.y) / max(r.height, 1e-4f));

    float4 outColor = float4(0.0f);
    float bt = r.borderTop;
    float br = r.borderRight;
    float bb = r.borderBottom;
    float bl = r.borderLeft;
    if (bt <= 0.0f && br <= 0.0f && bb <= 0.0f && bl <= 0.0f && r.borderWidth > 0.0f) {
        bt = r.borderWidth;
        br = r.borderWidth;
        bb = r.borderWidth;
        bl = r.borderWidth;
    }
    bool anyBorder = (bt > 0.0f || br > 0.0f || bb > 0.0f || bl > 0.0f);
    if (anyBorder && (r.borderRGBA & 0xFFu) != 0u) {
        float iw = r.width - bl - br;
        float ih = r.height - bt - bb;
        float innerCov = 0.0f;
        if (iw > 0.0f && ih > 0.0f) {
            float2 iHalf = float2(iw * 0.5f, ih * 0.5f);
            float2 iCenter = float2(r.x + bl + iHalf.x, r.y + bt + iHalf.y);
            float innerDist = rectSdRoundedBox(
                float2(px, py) - iCenter, iHalf,
                max(r.radiusTL - max(bl, bt), 0.0f),
                max(r.radiusTR - max(br, bt), 0.0f),
                max(r.radiusBR - max(br, bb), 0.0f),
                max(r.radiusBL - max(bl, bb), 0.0f));
            innerCov = clamp(0.5f - innerDist / aa, 0.0f, 1.0f);
        }
        float borderCov = clamp(outerCov - innerCov, 0.0f, 1.0f);
        if (hasGrad) {
            outColor = rectEvalGradient(r, uv, outerCov);
        } else if ((r.fillRGBA & 0xFFu) != 0u) {
            outColor = rectUnpackLinearPremul(r.fillRGBA, outerCov);
        }
        if (borderCov > 0.0f) {
            float4 borderSrc = rectUnpackLinearPremul(r.borderRGBA, borderCov);
            outColor = borderSrc + outColor * (1.0f - borderSrc.a);
        }
    } else if (hasGrad) {
        outColor = rectEvalGradient(r, uv, outerCov);
    } else if ((r.fillRGBA & 0xFFu) != 0u) {
        outColor = rectUnpackLinearPremul(r.fillRGBA, outerCov);
    }
    if (outColor.a <= 1e-5f) discard_fragment();
    return outColor;
}
