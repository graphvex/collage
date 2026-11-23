/**
 * text/text_cocoa.m -- macOS CoreText + CoreGraphics glyph atlas rasterizer.
 * Confines CoreText/CoreGraphics headers strictly to this platform unit.
 */

#define Rect MacOSQuickDrawRect
#import <CoreFoundation/CoreFoundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#undef Rect

#include "vex.h"
#include "text/text.h"

#include <math.h>
#include <string.h>

;;DEFINITION
/**
 * macOS CoreText and CoreGraphics ASCII glyph atlas rasterizer backing
 * TextAtlas on Apple platforms, keeping Apple font headers isolated here.
 */
;;OVERVIEW
/**
 * ============================================================================
 * MODULE: TextCocoa (compositor/text/text_cocoa.m)
 * ============================================================================
 * Platform glyph rasterization into an R8 alpha atlas buffer.
 *
 * FUNCTION REGISTRY:
 *   - collageTextRasterizeAscii(family, pixelHeight, bold, outAlpha, ...)
 * ============================================================================
 */

static CTFontRef collageCreateCtFont(string family, f32 pixelHeight, bool bold) {
    CGFloat sz = (CGFloat) (pixelHeight > 4.0f ? pixelHeight : 16.0f);
    CTFontRef base = nullptr;
    if (family && family[0] != '\0') {
        CFStringRef name = CFStringCreateWithCString(kCFAllocatorDefault, family, kCFStringEncodingUTF8);
        if (name) {
            base = CTFontCreateWithName(name, sz, nullptr);
            CFRelease(name);
        }
    }
    if (!base)
        base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, sz, nullptr);
    if (base && bold) {
        CTFontRef boldFont = CTFontCreateCopyWithSymbolicTraits(
            base, sz, nullptr, kCTFontTraitBold, kCTFontTraitBold);
        if (boldFont) {
            CFRelease(base);
            base = boldFont;
        }
    }
    return base;
}

bool collageTextRasterizeAscii(string family, f32 pixelHeight, bool bold,
                               u8 *outAlpha, u32 atlasW, u32 atlasH, u32 strideBytes,
                               GlyphMetrics outGlyphs[95],
                               f32 *outAscent, f32 *outDescent, f32 *outLineHeight) {
    if (!outAlpha || atlasW == 0u || atlasH == 0u || strideBytes < atlasW || !outGlyphs)
        return false;

    CTFontRef font = collageCreateCtFont(family, pixelHeight, bold);
    if (!font)
        return false;

    f32 ascent = (f32) CTFontGetAscent(font);
    f32 descent = (f32) CTFontGetDescent(font);
    f32 leading = (f32) CTFontGetLeading(font);
    if (outAscent)
        *outAscent = ascent;
    if (outDescent)
        *outDescent = descent;
    if (outLineHeight)
        *outLineHeight = ascent + descent + (leading > 0.0f ? leading : 0.0f);

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
    if (!cs) {
        CFRelease(font);
        return false;
    }

    CGContextRef ctx = CGBitmapContextCreate(
        nullptr, (bytes) atlasW, (bytes) atlasH, 8u, (bytes) atlasW, cs,
        (CGBitmapInfo) kCGImageAlphaNone);
    CGColorSpaceRelease(cs);
    if (!ctx) {
        CFRelease(font);
        return false;
    }

    u8 *gray = (u8*) CGBitmapContextGetData(ctx);
    if (!gray) {
        CGContextRelease(ctx);
        CFRelease(font);
        return false;
    }
    memset(gray, 0, (bytes) atlasW * (bytes) atlasH);

    CGContextSetAllowsAntialiasing(ctx, true);
    CGContextSetShouldAntialias(ctx, true);
    CGContextSetAllowsFontSmoothing(ctx, true);
    CGContextSetShouldSmoothFonts(ctx, true);
    CGContextSetAllowsFontSubpixelPositioning(ctx, true);
    CGContextSetShouldSubpixelPositionFonts(ctx, true);
    CGContextSetGrayFillColor(ctx, 1.0, 1.0);

    const u32 pad = 2u;
    u32 penX = pad;
    u32 penY = pad;
    u32 rowH = 0u;

    for (u32 i = 0u; i < 95u; i++) {
        UniChar ch = (UniChar) (32u + i);
        CGGlyph glyph = 0u;
        memset(&outGlyphs[i], 0, sizeof(GlyphMetrics));
        if (!CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1))
            continue;

        CGSize adv = CGSizeZero;
        CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &adv, 1);
        CGRect bbox = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &glyph, nullptr, 1);

        outGlyphs[i].advanceX = (f32) adv.width;
        if (bbox.size.width <= 0.0 || bbox.size.height <= 0.0)
            continue;

        i32 minX = (i32) floor(bbox.origin.x);
        i32 minY = (i32) floor(bbox.origin.y);
        i32 maxX = (i32) ceil(bbox.origin.x + bbox.size.width);
        i32 maxY = (i32) ceil(bbox.origin.y + bbox.size.height);
        u32 gw = (u32) (maxX - minX) + pad * 2u;
        u32 gh = (u32) (maxY - minY) + pad * 2u;

        if (penX + gw + pad > atlasW) {
            penX = pad;
            penY += rowH + pad;
            rowH = 0u;
        }
        if (penY + gh + pad > atlasH)
            break;

        CGFloat drawX = (CGFloat) penX + (CGFloat) pad - (CGFloat) minX;
        CGFloat drawY = (CGFloat) (atlasH - (penY + gh)) + (CGFloat) pad - (CGFloat) minY;
        CGPoint pos = CGPointMake(drawX, drawY);
        CTFontDrawGlyphs(font, &glyph, &pos, 1, ctx);

        outGlyphs[i].u0 = (f32) penX;
        outGlyphs[i].v0 = (f32) penY;
        outGlyphs[i].width = (f32) gw;
        outGlyphs[i].height = (f32) gh;
        outGlyphs[i].bearingX = (f32) minX - (f32) pad;
        outGlyphs[i].bearingY = (f32) maxY + (f32) pad;

        penX += gw + pad;
        if (gh > rowH)
            rowH = gh;
    }

    for (u32 y = 0u; y < atlasH; y++) {
        const u8 *srcRow = gray + (bytes) y * (bytes) atlasW;
        u8 *dstRow = outAlpha + (bytes) y * (bytes) strideBytes;
        memcpy(dstRow, srcRow, (bytes) atlasW);
    }

    CGContextRelease(ctx);
    CFRelease(font);
    return true;
}
