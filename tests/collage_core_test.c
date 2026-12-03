/**
 * collage_core_test.c, tests for collage (graphvex/compositor):
 * - Rect & native Retina PixelMapping (Seam Canvas Pixel Mapping Law)
 * - ElementNode eventBound vs absoluteBound (Absolute Rendering & Event Bound Law)
 * - FilterToken ID16|payload48 & expanded allocation origin translation
 * - Independent Scene Cadence Law (CompositeScheduler + SceneSource over Image currency)
 * - CompositorPool / CompositorArena domain isolation & CompositeSurface inheritance
 */

#include "collage.h"
#include <string.h>

static i32 failures;

static fn check(i32 ok, string what)
{
    if (ok)
        return;

    fprint(stderr, "collage_core_test: FAIL ", what);
    failures++;
}

i32 main()
{
    Compositor comp = Compositor(2.0f);
    Rect logical = Rect(10.0f, 20.0f, 100.0f, 50.0f);
    RectI native = PixelMapping_toNativeRectI(&comp.pixelMapping, logical);
    check(native.x == 20 && native.y == 40 && native.width == 200 && native.height == 100,
          "Retina 2.0 PixelMapping maps logical (10,20,100,50) to native (20,40,200,100)");

    Rect parentWorld = Rect(50.0f, 50.0f, 500.0f, 500.0f);
    ElementNode node = ElementNode_1(Rect(50.0f, 50.0f, 200.0f, 80.0f));
    node.property.shadowRadius = 12.0f;
    node.property.blurRadius = 8.0f;

    Rect ev = ElementNode_eventBound(&node, parentWorld);
    Rect ab = ElementNode_absoluteBound(&node, parentWorld);
    check(ev.x == 100.0f && ev.y == 100.0f && ev.width == 200.0f && ev.height == 80.0f,
          "eventBound is (100,100,200,80) and is unaltered by filters/shadows");
    check(ab.x == 80.0f && ab.y == 80.0f && ab.width == 240.0f && ab.height == 120.0f,
          "absoluteBound expands by shadow+blur (20px) on all sides to (80,80,240,120)");

    FilterStack stack;
    memset(&stack, 0, sizeof(FilterStack));
    FilterStack_push(&stack, FilterToken_blurBox(12u));
    FilterStack_push(&stack, FilterToken_blurBox(8u));
    RectI baseI = RectI(100, 100, 200, 80);
    RectI expI = Compositor_expandedSupport(baseI, &stack);
    check(expI.x == 80 && expI.y == 80 && expI.width == 240 && expI.height == 120,
          "Chained box blurs (12+8=20) translate allocation origin to (80,80) and extent to 240x120");

    CompositeScheduler sched = CompositeScheduler_0();
    check(CompositeScheduler_needsComposite(&sched), "Initial widget tree needs composite");
    CompositeScheduler_markComposed(&sched);
    check(!CompositeScheduler_needsComposite(&sched), "Clean after markComposed");

    ImagePool imgPool = ImagePool_software(4u * 1024u * 1024u);
    Graphics g = Graphics(imgPool);
    CompositorArena cAsset = Compositor_assetArena();
    CompositorArena cFrame = Compositor_frameArena();
    check(cAsset.pointer != nullptr && cFrame.pointer != nullptr, "Compositor owns standalone CompositorPool/CompositorArena");

    GraphicsImage sceneImg = GraphicsImage(g, cAsset, 64u, 48u, PIXEL_FORMAT_RGBA8_UNORM);
    check(GraphicsImage_isValid(&sceneImg), "Scene GraphicsImage allocates cleanly");
    SceneSource src = SceneSource_3(GraphicsImage_imageConst(&sceneImg), 1u, ev);
    CompositeScheduler_observeSceneVersion(&sched, src.sceneVersion);
    check(CompositeScheduler_needsComposite(&sched), "Completed scene version invalidates composite independently");
    CompositeScheduler_markComposed(&sched);
    check(!CompositeScheduler_needsComposite(&sched), "Clean after composing new scene version");

    GraphicsBackingImage backing = GraphicsBackingImage(g, 64u, 48u, PIXEL_FORMAT_NV12);
    check(GraphicsBackingImage_isValid(&backing), "GraphicsBackingImage allocates cleanly");
    SceneSource backingSrc = SceneSource_3(GraphicsBackingImage_imageConst(&backing), 2u, ev);
    check(Image_isBacking(backingSrc.sceneImage), "SceneSource accepts GraphicsBackingImage via Image currency");

    CompositeSurface cs;
    check(CompositeSurface_initInPlace(&cs, g, cAsset, nullptr, 128u, 96u, PIXEL_FORMAT_RGBA8_UNORM, 1.0f),
          "CompositeSurface initializes inheriting double-buffered Surface/GraphicsBackingImage");
    check(Image_isBacking(CompositeSurface_image(&cs)), "CompositeSurface base Image is IMAGE_KIND_BACKING");

    GraphicsImage board = GraphicsImage();
    check(CompositeSurface_beginOffscreen(&cs, cFrame, 64u, 48u, COLOR_BLACK_RGBA, &board),
          "CompositeSurface_beginOffscreen clears offscreen GraphicsImage");
    check(Compositor_drawImage(g, cFrame, GraphicsImage_image(&board),
                               GraphicsImage_imageConst(&sceneImg),
                               Rect(0.0f, 0.0f, 64.0f, 48.0f), CornerRadius(0.0f),
                               1.0f, 0.0f, 0.0f, 0.0f, Rect(0.0f, 0.0f, 64.0f, 48.0f), 3u),
          "Compositor_drawImage draws GraphicsImage onto Image target");
    check(Compositor_drawImage(g, cFrame, GraphicsImage_image(&board),
                               GraphicsBackingImage_imageConst(&backing),
                               Rect(0.0f, 0.0f, 64.0f, 48.0f), CornerRadius(0.0f),
                               1.0f, 0.0f, 0.0f, 0.0f, Rect(0.0f, 0.0f, 64.0f, 48.0f), 3u),
          "Compositor_drawImage accepts GraphicsBackingImage via Image currency");

    CompositeSurface_deinit(&cs);
    GraphicsBackingImage_destroy(&backing);
    Graphics_destroy(&g);
    ImagePool_destroy(&imgPool);
    Compositor_arenaShutdown();

    if (failures != 0)
        return 1;

    puts("collage_core_test: PASS");
    return 0;
}
