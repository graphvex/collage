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

static bool sourceCocoaRasterizeCGImage(CGImageRef cgImg, u32 maxDimension,
                                        u8 **outPixels, u32 *outW, u32 *outH)
{
    if (!cgImg || !outPixels || !outW || !outH)
        return false;

    u32 srcW = (u32) CGImageGetWidth(cgImg);
    u32 srcH = (u32) CGImageGetHeight(cgImg);
    if (srcW == 0u || srcH == 0u)
        return false;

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
    if (!buf)
        return false;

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
        return false;
    }

    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, (CGFloat) dstW, (CGFloat) dstH), cgImg);
    CGContextRelease(ctx);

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
    *outW = dstW;
    *outH = dstH;
    return true;
}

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

    bool ok = sourceCocoaRasterizeCGImage(cgImg, maxDimension, outPixels, outWidth, outHeight);
    CGImageRelease(cgImg);
    return ok;
}

fn Compositor_freeDecodedRgba8(u8 *pixels)
{
    if (pixels)
        MemoryArena_free(Compositor_arena(), pixels);
}

static u32 sourceCocoaReadGifDelayMs(CGImageSourceRef src, u32 idx)
{
    u32 delayMs = 100u;
    CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(src, idx, nullptr);
    if (!props)
        return delayMs;

    CFDictionaryRef gif = (CFDictionaryRef) CFDictionaryGetValue(props, kCGImagePropertyGIFDictionary);
    if (gif) {
        CFNumberRef num = (CFNumberRef) CFDictionaryGetValue(gif, kCGImagePropertyGIFUnclampedDelayTime);
        if (!num)
            num = (CFNumberRef) CFDictionaryGetValue(gif, kCGImagePropertyGIFDelayTime);
        d64 sec = 0.0;
        if (num && CFNumberGetValue(num, kCFNumberFloat64Type, &sec) && sec > 0.0)
            delayMs = (u32) (sec * 1000.0 + 0.5);
    }
    CFRelease(props);
    if (delayMs < 20u)
        delayMs = 100u;

    return delayMs;
}

bool Compositor_decodeGifFrames(string path, u32 maxDimension,
                                u8 ***outFrames, u32 **outDelaysMs,
                                u32 *outCount, u32 *outWidth, u32 *outHeight)
{
    if (!path || path[0] == '\0' || !outFrames || !outDelaysMs || !outCount || !outWidth || !outHeight)
        return false;

    *outFrames = nullptr;
    *outDelaysMs = nullptr;
    *outCount = 0u;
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

    u32 count = (u32) CGImageSourceGetCount(src);
    if (count == 0u) {
        CFRelease(src);
        return false;
    }

    u8 **frames = (u8**) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(u8*));
    u32 *delays = (u32*) MemoryArena_alloc(Compositor_arena(), 0, (bytes) count * sizeof(u32));
    if (!frames || !delays) {
        MemoryArena_free(Compositor_arena(), frames);
        MemoryArena_free(Compositor_arena(), delays);
        CFRelease(src);
        return false;
    }
    memset(frames, 0, (bytes) count * sizeof(u8*));
    memset(delays, 0, (bytes) count * sizeof(u32));

    u32 fw = 0u;
    u32 fh = 0u;
    u32 okCount = 0u;
    for (u32 i = 0u; i < count; i++) {
        CGImageRef cgImg = CGImageSourceCreateImageAtIndex(src, i, nullptr);
        if (!cgImg)
            continue;
        u8 *pix = nullptr;
        u32 w = 0u;
        u32 h = 0u;
        bool ok = sourceCocoaRasterizeCGImage(cgImg, maxDimension, &pix, &w, &h);
        CGImageRelease(cgImg);
        if (!ok || !pix)
            continue;
        if (fw == 0u) {
            fw = w;
            fh = h;
        }
        frames[okCount] = pix;
        delays[okCount] = sourceCocoaReadGifDelayMs(src, i);
        okCount = okCount + 1u;
    }
    CFRelease(src);

    if (okCount == 0u) {
        Compositor_freeDecodedGifFrames(frames, delays, count);
        return false;
    }

    *outFrames = frames;
    *outDelaysMs = delays;
    *outCount = okCount;
    *outWidth = fw;
    *outHeight = fh;
    return true;
}

fn Compositor_freeDecodedGifFrames(u8 **frames, u32 *delaysMs, u32 count)
{
    if (frames) {
        for (u32 i = 0u; i < count; i++) {
            if (frames[i])
                MemoryArena_free(Compositor_arena(), frames[i]);
        }
        MemoryArena_free(Compositor_arena(), frames);
    }
    if (delaysMs)
        MemoryArena_free(Compositor_arena(), delaysMs);
}
