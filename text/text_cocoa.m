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
 *   - Compositor_textRasterizeAscii(family, pixelHeight, bold, outAlpha, ...)
 * ============================================================================
 */

/**
 * Resolves a CoreText font for the requested family, pixel height, and weight,
 * falling back to the macOS system UI font when the family is unavailable.
 * @param family      UTF-8 font family name (optional)
 * @param pixelHeight target glyph height in pixels
 * @param bold        true to apply kCTFontTraitBold
 * @return retained CTFontRef or nullptr
 */
static CTFontRef Compositor_resolveCtFont(string family, f32 pixelHeight, bool bold) {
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

/**
 * Creates a retained CoreText font handle for the requested family, height,
 * and weight, returning vertical metrics.
 * @param family        UTF-8 font family name (optional)
 * @param pixelHeight   target glyph height in pixels
 * @param bold          true for bold face
 * @param outAscent     receives font ascent in pixels (optional)
 * @param outDescent    receives font descent in pixels (optional)
 * @param outLineHeight receives font line height in pixels (optional)
 * @return opaque CTFontRef handle, or nullptr on failure
 */
any Compositor_textFontCreate(string family, f32 pixelHeight, bool bold,
                              f32 *outAscent, f32 *outDescent, f32 *outLineHeight) {
    CTFontRef font = Compositor_resolveCtFont(family, pixelHeight, bold);
    if (!font)
        return nullptr;
    f32 ascent = (f32) CTFontGetAscent(font);
    f32 descent = (f32) CTFontGetDescent(font);
    f32 leading = (f32) CTFontGetLeading(font);
    if (outAscent)
        *outAscent = ascent;
    if (outDescent)
        *outDescent = descent;
    if (outLineHeight)
        *outLineHeight = ascent + descent + (leading > 0.0f ? leading : 0.0f);
    return (any) font;
}

/**
 * Releases a CoreText font handle previously created by Compositor_textFontCreate.
 * @param fontHandle opaque CTFontRef handle
 */
fn Compositor_textFontDestroy(any fontHandle) {
    if (fontHandle)
        CFRelease((CTFontRef) fontHandle);
}

/**
 * Populates horizontal advance widths for printable ASCII (32..126) without
 * allocating a CGBitmapContext or rasterizing any glyphs upfront.
 * @param fontHandle opaque CTFontRef handle
 * @param outGlyphs  output array of 95 GlyphMetrics entries
 * @return true on success, false on invalid arguments
 */
bool Compositor_textFillAsciiAdvances(any fontHandle, GlyphMetrics outGlyphs[95]) {
    if (!fontHandle || !outGlyphs)
        return false;
    CTFontRef font = (CTFontRef) fontHandle;
    for (u32 i = 0u; i < 95u; i++) {
        UniChar ch = (UniChar) (32u + i);
        CGGlyph glyph = 0u;
        memset(&outGlyphs[i], 0, sizeof(GlyphMetrics));
        if (!CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1))
            continue;
        CGSize adv = CGSizeZero;
        CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &adv, 1);
        outGlyphs[i].advanceX = (f32) adv.width;
    }
    return true;
}

/**
 * Rasterizes one CoreText glyph ID (including 2- and 3-character ligature
 * glyphs and Unicode glyphs) into an R8 alpha scratch bitmap.
 * @param fontHandle  opaque CTFontRef handle
 * @param glyphId     CGGlyph identifier
 * @param outAlpha    caller-provided R8 bitmap buffer (maxW * maxH bytes)
 * @param maxW        maximum bitmap width in pixels
 * @param maxH        maximum bitmap height in pixels
 * @param outW        receives tight rasterized width in pixels
 * @param outH        receives tight rasterized height in pixels
 * @param outBearingX receives horizontal bearing in pixels
 * @param outBearingY receives vertical bearing above baseline in pixels
 * @param outAdvanceX receives horizontal advance width in pixels
 * @return true on success, false on invalid arguments or CoreText failure
 */
bool Compositor_textRasterizeGlyphId(any fontHandle, u32 glyphId,
                                     u8 *outAlpha, u32 maxW, u32 maxH,
                                     u32 *outW, u32 *outH,
                                     f32 *outBearingX, f32 *outBearingY,
                                     f32 *outAdvanceX) {
    if (!fontHandle || !outAlpha || maxW == 0u || maxH == 0u)
        return false;
    CTFontRef font = (CTFontRef) fontHandle;
    CGGlyph glyph = (CGGlyph) glyphId;

    CGSize adv = CGSizeZero;
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &adv, 1);
    if (outAdvanceX)
        *outAdvanceX = (f32) adv.width;

    CGRect bbox = CTFontGetBoundingRectsForGlyphs(
        font, kCTFontOrientationHorizontal, &glyph, nullptr, 1);
    if (bbox.size.width <= 0.0 || bbox.size.height <= 0.0) {
        if (outW)
            *outW = 0u;
        if (outH)
            *outH = 0u;
        if (outBearingX)
            *outBearingX = 0.0f;
        if (outBearingY)
            *outBearingY = 0.0f;
        return true;
    }

    const u32 pad = 2u;
    i32 minX = (i32) floor(bbox.origin.x);
    i32 minY = (i32) floor(bbox.origin.y);
    i32 maxX = (i32) ceil(bbox.origin.x + bbox.size.width);
    i32 maxY = (i32) ceil(bbox.origin.y + bbox.size.height);
    u32 gw = (u32) (maxX - minX) + pad * 2u;
    u32 gh = (u32) (maxY - minY) + pad * 2u;
    if (gw > maxW || gh > maxH)
        return false;

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
    if (!cs)
        return false;
    memset(outAlpha, 0, (bytes) gw * (bytes) gh);
    CGContextRef ctx = CGBitmapContextCreate(
        outAlpha, (bytes) gw, (bytes) gh, 8u, (bytes) gw, cs,
        (CGBitmapInfo) kCGImageAlphaNone);
    CGColorSpaceRelease(cs);
    if (!ctx)
        return false;

    CGContextSetAllowsAntialiasing(ctx, true);
    CGContextSetShouldAntialias(ctx, true);
    CGContextSetAllowsFontSmoothing(ctx, true);
    CGContextSetShouldSmoothFonts(ctx, true);
    CGContextSetAllowsFontSubpixelPositioning(ctx, true);
    CGContextSetShouldSubpixelPositionFonts(ctx, true);
    CGContextSetGrayFillColor(ctx, 1.0, 1.0);

    CGFloat drawX = (CGFloat) pad - (CGFloat) minX;
    CGFloat drawY = (CGFloat) pad - (CGFloat) minY;
    CGPoint pos = CGPointMake(drawX, drawY);
    CTFontDrawGlyphs(font, &glyph, &pos, 1, ctx);
    CGContextRelease(ctx);

    if (outW)
        *outW = gw;
    if (outH)
        *outH = gh;
    if (outBearingX)
        *outBearingX = (f32) minX - (f32) pad;
    if (outBearingY)
        *outBearingY = (f32) maxY + (f32) pad;
    return true;
}

/**
 * Shapes text[start..end) with CoreText (CTLineCreateWithAttributedString),
 * applying kCTLigatureAttributeName = 2 when ligatures is true so standard and
 * 3-character ligatures (ffi, ffl, ===, !==) shape natively.
 * @param fontHandle opaque CTFontRef handle
 * @param text       UTF-8 source string
 * @param start      inclusive start byte offset
 * @param end        exclusive end byte offset
 * @param ligatures  true to enable CoreText ligature shaping
 * @param outGlyphs  destination ShapedGlyph array
 * @param maxGlyphs  capacity of outGlyphs
 * @return number of shaped glyphs written (0 on failure or empty input)
 */
u32 Compositor_textShapeRun(any fontHandle, string text, bytes start, bytes end,
                            bool ligatures, ShapedGlyph *outGlyphs, u32 maxGlyphs) {
    if (!fontHandle || !text || end <= start || !outGlyphs || maxGlyphs == 0u)
        return 0u;
    bytes len = end - start;
    CFStringRef cfStr = CFStringCreateWithBytes(
        kCFAllocatorDefault, (const UInt8*) (text + start), (CFIndex) len,
        kCFStringEncodingUTF8, false);
    if (!cfStr)
        return 0u;

    i32 ligVal = ligatures ? 2 : 0;
    CFNumberRef ligNum = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &ligVal);
    const_any keys[2] = { (const_any) kCTFontAttributeName, (const_any) kCTLigatureAttributeName };
    const_any vals[2] = { (const_any) fontHandle, (const_any) ligNum };
    CFDictionaryRef attrs = CFDictionaryCreate(
        kCFAllocatorDefault, keys, vals, ligNum ? 2 : 1,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (ligNum)
        CFRelease(ligNum);
    if (!attrs) {
        CFRelease(cfStr);
        return 0u;
    }

    CFAttributedStringRef attrStr = CFAttributedStringCreate(kCFAllocatorDefault, cfStr, attrs);
    CFRelease(attrs);
    CFRelease(cfStr);
    if (!attrStr)
        return 0u;

    CTLineRef line = CTLineCreateWithAttributedString(attrStr);
    CFRelease(attrStr);
    if (!line)
        return 0u;

    CFArrayRef runs = CTLineGetGlyphRuns(line);
    CFIndex runCount = runs ? CFArrayGetCount(runs) : 0;
    u32 outCount = 0u;

    for (CFIndex r = 0; r < runCount && outCount < maxGlyphs; r++) {
        CTRunRef run = (CTRunRef) CFArrayGetValueAtIndex(runs, r);
        CFIndex gCount = CTRunGetGlyphCount(run);
        if (gCount <= 0)
            continue;
        for (CFIndex i = 0; i < gCount && outCount < maxGlyphs; i++) {
            CGGlyph gid = 0u;
            CGPoint pt = CGPointZero;
            CGSize adv = CGSizeZero;
            CFIndex strIdx = 0;
            CFRange one = CFRangeMake(i, 1);
            CTRunGetGlyphs(run, one, &gid);
            CTRunGetPositions(run, one, &pt);
            CTRunGetAdvances(run, one, &adv);
            CTRunGetStringIndices(run, one, &strIdx);

            ShapedGlyph sg;
            memset(&sg, 0, sizeof(sg));
            sg.glyphId = (u32) gid;
            sg.clusterIndex = (u32) (start + (bytes) (strIdx >= 0 ? strIdx : 0));
            sg.xPos = (f32) pt.x;
            sg.yPos = (f32) pt.y;
            sg.advanceX = (f32) adv.width;
            outGlyphs[outCount] = sg;
            outCount = outCount + 1u;
        }
    }

    CFRelease(line);
    return outCount;
}

/**
 * Rasterizes printable ASCII (32..126) into an R8 alpha atlas using CoreText
 * and CoreGraphics, filling per-glyph UV metrics and vertical font metrics.
 * @param family        UTF-8 font family name
 * @param pixelHeight   target glyph height in pixels
 * @param bold          true for bold face
 * @param outAlpha      destination R8 alpha buffer
 * @param atlasW        atlas width in pixels
 * @param atlasH        atlas height in pixels
 * @param strideBytes   destination row stride in bytes
 * @param outGlyphs     output array of 95 GlyphMetrics entries
 * @param outAscent     receives font ascent in pixels (optional)
 * @param outDescent    receives font descent in pixels (optional)
 * @param outLineHeight receives font line height in pixels (optional)
 * @return true on success, false on invalid arguments or CoreText failure
 */
bool Compositor_textRasterizeAscii(string family, f32 pixelHeight, bool bold,
                                   u8 *outAlpha, u32 atlasW, u32 atlasH, u32 strideBytes,
                                   GlyphMetrics outGlyphs[95],
                                   f32 *outAscent, f32 *outDescent, f32 *outLineHeight) {
    if (!outAlpha || atlasW == 0u || atlasH == 0u || strideBytes < atlasW || !outGlyphs)
        return false;

    CTFontRef font = Compositor_resolveCtFont(family, pixelHeight, bold);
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
        outGlyphs[i].pageIndex = 0u;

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
