/**
 * source/source_cocoa.m -- macOS ImageIO PNG/JPEG/WebP disk image decoder.
 * Confines ImageIO and CoreGraphics headers strictly to this platform unit.
 */

#define Rect MacOSQuickDrawRect
#import <CoreFoundation/CoreFoundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#undef Rect

#include "vex.h"
#include "source/source.h"
#include "nio/compositor_memory.h"

#include <string.h>

;;DEFINITION
/**
 * macOS ImageIO file decoder backing Compositor_loadImageFile on Apple
 * platforms. Decodes PNG, JPEG, WebP, and other ImageIO formats into straight
 * sRGB RGBA8 pixel buffers with optional aspect-preserving downsampling.
 */

;;OVERVIEW
/**
 * ============================================================================
 * MODULE: SourceCocoa (compositor/source/source_cocoa.m)
 * ============================================================================
 * Decodes disk image assets via CGImageSource into Compositor_arena() RGBA8.
 *
 * --FUNCTIONS----------------------------
 * public   Compositor_decodeImageRgba8   decodes file path to RGBA8 buffer
 * public   Compositor_freeDecodedRgba8   frees RGBA8 scratch buffer
 * ============================================================================
 */

bool Compositor_decodeImageRgba8(string path, u32 maxDimension,
                                 u8 **outPixels, u32 *outWidth, u32 *outHeight)
{
    if (!path || path[0] == '\0' || !outPixels || !outWidth || !outHeight)
        return false;

    *outPixels = nullptr;
    *outWidth = 0u;
    *outHeight = 0u;

    CFStringRef cfPath = CFStringCreateWithCString(kCFAllocatorDefault, path, kCFStringEncodingUTF8);
    if (!cfPath)
        return false;

    CFURLRef url = CFURLCreateWithFileSystemPath(kCFAllocatorDefault, cfPath, kCFURLPOSIXPathStyle, false);
    CFRelease(cfPath);
    if (!url)
        return false;

    CGImageSourceRef src = CGImageSourceCreateWithURL(url, nullptr);
    CFRelease(url);
    if (!src)
        return false;

    CGImageRef cgImg = CGImageSourceCreateImageAtIndex(src, 0, nullptr);
    CFRelease(src);
    if (!cgImg)
        return false;

    u32 srcW = (u32) CGImageGetWidth(cgImg);
    u32 srcH = (u32) CGImageGetHeight(cgImg);
    if (srcW == 0u || srcH == 0u) {
        CGImageRelease(cgImg);
        return false;
    }

    u32 dstW = srcW;
    u32 dstH = srcH;
    if (maxDimension > 0u && (srcW > maxDimension || srcH > maxDimension)) {
        if (srcW >= srcH) {
            dstW = maxDimension;
            dstH = (u32) (((u64) srcH * (u64) maxDimension) / (u64) srcW);
        } else {
            dstH = maxDimension;
            dstW = (u32) (((u64) srcW * (u64) maxDimension) / (u64) srcH);
        }
        if (dstW == 0u)
            dstW = 1u;
        if (dstH == 0u)
            dstH = 1u;
    }

    bytes totalBytes = (bytes) dstW * (bytes) dstH * 4u;
    u8 *buf = (u8*) MemoryArena_alloc(Compositor_arena(), 0, totalBytes);
    if (!buf) {
        CGImageRelease(cgImg);
        return false;
    }
    memset(buf, 0, totalBytes);

    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (!cs)
        cs = CGColorSpaceCreateDeviceRGB();

    CGBitmapInfo info = (CGBitmapInfo) kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big;
    CGContextRef ctx = CGBitmapContextCreate(buf, dstW, dstH, 8, (bytes) dstW * 4u, cs, info);
    if (cs)
        CGColorSpaceRelease(cs);

    if (!ctx) {
        MemoryArena_free(Compositor_arena(), buf);
        CGImageRelease(cgImg);
        return false;
    }

    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, (CGFloat) dstW, (CGFloat) dstH), cgImg);
    CGContextRelease(ctx);
    CGImageRelease(cgImg);

    u32 pxCount = dstW * dstH;
    for (u32 i = 0u; i < pxCount; i++) {
        bytes off = (bytes) i * 4u;
        u8 a = buf[off + 3u];
        if (a > 0u && a < 255u) {
            u32 r = ((u32) buf[off + 0u] * 255u + (u32) (a / 2u)) / (u32) a;
            u32 g = ((u32) buf[off + 1u] * 255u + (u32) (a / 2u)) / (u32) a;
            u32 b = ((u32) buf[off + 2u] * 255u + (u32) (a / 2u)) / (u32) a;
            buf[off + 0u] = r > 255u ? 255u : (u8) r;
            buf[off + 1u] = g > 255u ? 255u : (u8) g;
            buf[off + 2u] = b > 255u ? 255u : (u8) b;
        }
    }

    *outPixels = buf;
    *outWidth = dstW;
    *outHeight = dstH;
    return true;
}

fn Compositor_freeDecodedRgba8(u8 *pixels)
{
    if (pixels)
        MemoryArena_free(Compositor_arena(), pixels);
}
