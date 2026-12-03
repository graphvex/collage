/** compose/composite_surface.c -- CompositeSurface inheriting graphvex Surface. */

#include "vex.h"
#include "compose/composite_surface.h"

#include <string.h>

#define COMPOSITE_SURFACE_INIT_RECTS 32u
#define COMPOSITE_SURFACE_INIT_GLYPHS 128u

_Static_assert(offsetof(CompositeSurface, base) == 0, "CompositeSurface must inherit Surface at offset 0");

;;INHERITS(Surface)
;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: CompositeSurface
 * ============================================================================
 * Painting and compositing surface owned by collage inheriting graphvex
 * Surface at offset 0. Coordinates RectBatch, TextBatch, Compositor,
 * DamageRegion, and CompositeScheduler to clear and paint onto the reused
 * Surface buffer. Strictly never presents; darling Frame extends
 * CompositeSurface and invokes Surface_present directly.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: CompositeSurface (compose/composite_surface.c)
 * ============================================================================
 * Compositing workspace extending Surface at offset 0.
 *
 * --CONSTANTS----------------------------
 * private  COMPOSITE_SURFACE_INIT_RECTS   initial RectBatch capacity (32)
 * private  COMPOSITE_SURFACE_INIT_GLYPHS  initial TextBatch capacity (128)
 *
 * --FIELDS-------------------------------
 * public   Surface base                   embedded Surface at offset 0
 * private  Compositor compositor          forward compositor state
 * private  DamageRegion damage            accumulated dirty damage region
 * private  CompositeScheduler scheduler   widget/scene invalidation state
 * private  RectBatch *rectBatch           owns RectBatch, 1:1
 * private  TextBatch *textBatch           owns TextBatch, 1:1
 * private  CompositorArena *assetArena    borrows persistent CompositorArena, 1:1
 * private  CompositorArena *frameArena    borrows active per-frame CompositorArena, 1:1
 *
 * --CONSTRUCTORS-------------------------
 * public   CompositeSurface_initInPlace   in-place initializer for Frame
 *
 * --FUNCTIONS----------------------------
 * public   CompositeSurface_deinit        destroys batches and deinits Surface
 * public   CompositeSurface_markDirty     marks scheduler dirty
 * public   CompositeSurface_markDamage    unions dirty rect and marks dirty
 * public   CompositeSurface_needsComposite queries pending composition demand
 * public   CompositeSurface_markComposed  clears dirty/damage state after frame
 * public   CompositeSurface_beginFrame    resizes and clears reused Surface
 * public   CompositeSurface_beginOffscreen allocates and clears offscreen board
 *
 * --GETTERS------------------------------
 * public   CompositeSurface_surface       mutable base Surface pointer
 * public   CompositeSurface_surfaceConst  const base Surface pointer
 * public   CompositeSurface_image         mutable base GraphicsImage pointer
 * public   CompositeSurface_compositor    mutable Compositor pointer
 * public   CompositeSurface_damage        mutable DamageRegion pointer
 * public   CompositeSurface_scheduler     mutable CompositeScheduler pointer
 * public   CompositeSurface_rectBatch     owned RectBatch pointer
 * public   CompositeSurface_textBatch     owned TextBatch pointer
 * public   CompositeSurface_assetArena    borrowed asset CompositorArena
 * public   CompositeSurface_frameArena    borrowed active frame CompositorArena
 * ============================================================================
 */

;;GETTER
Surface *CompositeSurface_surface(CompositeSurface *self)
{
    if (!self)
        return nullptr;

    return &(*self).base;
}

;;GETTER
const Surface *CompositeSurface_surfaceConst(const CompositeSurface *self)
{
    if (!self)
        return nullptr;

    return &(*self).base;
}

;;GETTER
GraphicsBackingImage *CompositeSurface_backing(CompositeSurface *self)
{
    return Surface_backing(CompositeSurface_surface(self));
}

;;GETTER
Image *CompositeSurface_image(CompositeSurface *self)
{
    return Surface_image(CompositeSurface_surface(self));
}

;;GETTER
Compositor *CompositeSurface_compositor(CompositeSurface *self)
{
    if (!self)
        return nullptr;

    return &(*self).compositor;
}

;;SETTER
static fn CompositeSurface_setCompositorField(CompositeSurface *self, Compositor c)
{
    if (!self)
        return;

    (*self).compositor = c;
}

;;GETTER
DamageRegion *CompositeSurface_damage(CompositeSurface *self)
{
    if (!self)
        return nullptr;

    return &(*self).damage;
}

;;SETTER
static fn CompositeSurface_resetDamageField(CompositeSurface *self)
{
    if (!self)
        return;

    DamageRegion zero;
    memset(&zero, 0, sizeof(DamageRegion));
    (*self).damage = zero;
}

;;SETTER
static fn CompositeSurface_setDamageField(CompositeSurface *self, DamageRegion reg)
{
    if (!self)
        return;

    (*self).damage = reg;
}

static fn CompositeSurface_unionDamageField(CompositeSurface *self, RectI rect)
{
    if (!self)
        return;

    DamageRegion cur = *CompositeSurface_damage(self);
    if (!cur.dirty) {
        cur.bounds = rect;
        cur.dirty = true;
        CompositeSurface_setDamageField(self, cur);
        return;
    }

    RectI b = cur.bounds;
    i32 x0 = b.x < rect.x ? b.x : rect.x;
    i32 y0 = b.y < rect.y ? b.y : rect.y;
    i32 curX1 = b.x + b.width;
    i32 curY1 = b.y + b.height;
    i32 rectX1 = rect.x + rect.width;
    i32 rectY1 = rect.y + rect.height;
    i32 x1 = curX1 > rectX1 ? curX1 : rectX1;
    i32 y1 = curY1 > rectY1 ? curY1 : rectY1;

    b.x = x0;
    b.y = y0;
    b.width = x1 > x0 ? (x1 - x0) : 0;
    b.height = y1 > y0 ? (y1 - y0) : 0;
    cur.bounds = b;
    CompositeSurface_setDamageField(self, cur);
}

;;GETTER
CompositeScheduler *CompositeSurface_scheduler(CompositeSurface *self)
{
    if (!self)
        return nullptr;

    return &(*self).scheduler;
}

;;SETTER
static fn CompositeSurface_setSchedulerField(CompositeSurface *self, CompositeScheduler s)
{
    if (!self)
        return;

    (*self).scheduler = s;
}

;;GETTER
RectBatch CompositeSurface_rectBatch(const CompositeSurface *self)
{
    if (!self) {
        RectBatch empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*self).rectBatch;
}

;;SETTER
private fn CompositeSurface_setRectBatchField(CompositeSurface *self, RectBatch b)
{
    if (!self)
        return;

    (*self).rectBatch = b;
}

;;GETTER
TextBatch CompositeSurface_textBatch(const CompositeSurface *self)
{
    if (!self) {
        TextBatch empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*self).textBatch;
}

;;SETTER
private fn CompositeSurface_setTextBatchField(CompositeSurface *self, TextBatch b)
{
    if (!self)
        return;

    (*self).textBatch = b;
}

;;GETTER
CompositorArena CompositeSurface_assetArena(const CompositeSurface *self)
{
    if (!self) {
        CompositorArena empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*self).assetArena;
}

;;SETTER
private fn CompositeSurface_setAssetArenaField(CompositeSurface *self, CompositorArena arena)
{
    if (!self)
        return;

    (*self).assetArena = arena;
}

;;GETTER
CompositorArena CompositeSurface_frameArena(const CompositeSurface *self)
{
    if (!self) {
        CompositorArena empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*self).frameArena;
}

;;SETTER
private fn CompositeSurface_setFrameArenaField(CompositeSurface *self, CompositorArena arena)
{
    if (!self)
        return;

    (*self).frameArena = arena;
}

/**
 * Initializes a CompositeSurface in place for embedding at offset 0 inside Frame.
 * @param self          target CompositeSurface storage
 * @param g             borrowed Graphics context
 * @param assetArena    borrowed persistent GPU asset arena (empty uses Compositor_assetArena)
 * @param nativeSurface optional opaque OS surface (may be nullptr until Surface_attach)
 * @param width         initial viewport width in pixels
 * @param height        initial viewport height in pixels
 * @param format        surface pixel format
 * @param backingScale  initial backing scale factor
 * @return true on success, false on allocation or argument failure
 */
bool CompositeSurface_initInPlace(CompositeSurface *self, Graphics g,
                                  CompositorArena assetArena, any nativeSurface,
                                  u32 width, u32 height, PixelFormat format,
                                  f32 backingScale)
{
    if (!self || !g.pointer || g.pointer == FREED)
        return false;

    memset(self, 0, sizeof(CompositeSurface));
    if (!Surface_initInPlace(CompositeSurface_surface(self), g, nativeSurface, width, height, format))
        return false;

    CompositorArena effAsset = (assetArena.pointer && assetArena.pointer != FREED)
        ? assetArena
        : Compositor_assetArena();
    if (effAsset.pointer && effAsset.pointer != FREED)
        (discard) Graphics_attachPool(g, ImageArena_pool(effAsset));

    RectBatch rb = RectBatch(COMPOSITE_SURFACE_INIT_RECTS);
    TextBatch tb = TextBatch(COMPOSITE_SURFACE_INIT_GLYPHS);
    if (!rb.pointer || rb.pointer == FREED || !tb.pointer || tb.pointer == FREED) {
        TextBatch_destroy(&tb);
        RectBatch_destroy(&rb);
        Surface_deinit(CompositeSurface_surface(self));
        return false;
    }

    CompositorArena emptyArena;
    emptyArena.id = 0u;
    emptyArena.pointer = nullptr;

    f32 scale = backingScale > 0.0f ? backingScale : 1.0f;
    CompositeSurface_setCompositorField(self, Compositor(scale));
    CompositeSurface_resetDamageField(self);
    CompositeSurface_setSchedulerField(self, CompositeScheduler());
    CompositeSurface_setRectBatchField(self, rb);
    CompositeSurface_setTextBatchField(self, tb);
    CompositeSurface_setAssetArenaField(self, effAsset);
    CompositeSurface_setFrameArenaField(self, emptyArena);
    return true;
}

;;DECONSTRUCT
/**
 * Releases owned RectBatch/TextBatch resources and deinits the embedded Surface.
 * @param self target CompositeSurface
 */
fn CompositeSurface_deinit(CompositeSurface *self)
{
    if (!self)
        return;

    TextBatch tb = CompositeSurface_textBatch(self);
    RectBatch rb = CompositeSurface_rectBatch(self);
    TextBatch_destroy(&tb);
    RectBatch_destroy(&rb);

    TextBatch emptyTb;
    emptyTb.id = 0u;
    emptyTb.pointer = nullptr;
    RectBatch emptyRb;
    emptyRb.id = 0u;
    emptyRb.pointer = nullptr;
    CompositorArena emptyArena;
    emptyArena.id = 0u;
    emptyArena.pointer = nullptr;

    CompositeSurface_setTextBatchField(self, emptyTb);
    CompositeSurface_setRectBatchField(self, emptyRb);
    CompositeSurface_setAssetArenaField(self, emptyArena);
    CompositeSurface_setFrameArenaField(self, emptyArena);
    Surface_deinit(CompositeSurface_surface(self));
}

/**
 * Marks the widget tree dirty so the owning Frame schedules a composite pass.
 * @param self target CompositeSurface
 */
fn CompositeSurface_markDirty(CompositeSurface *self)
{
    if (!self)
        return;

    CompositeScheduler_markWidgetDirty(CompositeSurface_scheduler(self));
}

/**
 * Unions rect into the pending DamageRegion and marks the widget tree dirty.
 * @param self target CompositeSurface
 * @param rect dirty integer pixel bounds
 */
fn CompositeSurface_markDamage(CompositeSurface *self, RectI rect)
{
    if (!self)
        return;

    CompositeSurface_unionDamageField(self, rect);
    CompositeScheduler_markWidgetDirty(CompositeSurface_scheduler(self));
}

/**
 * Reports whether widget or scene state requires a new composite pass.
 * @param self target CompositeSurface
 * @return true if a composite pass is needed
 */
bool CompositeSurface_needsComposite(const CompositeSurface *self)
{
    if (!self)
        return false;

    return CompositeScheduler_needsComposite(CompositeSurface_scheduler((CompositeSurface*) self));
}

/**
 * Marks the current composite pass complete and clears accumulated damage.
 * @param self target CompositeSurface
 */
fn CompositeSurface_markComposed(CompositeSurface *self)
{
    if (!self)
        return;

    CompositeScheduler_markComposed(CompositeSurface_scheduler(self));
    CompositeSurface_resetDamageField(self);
}

/**
 * Begins direct painting onto the reused Surface: updates viewport/backing
 * dimensions without rebuilding, binds frameArena, and clears Surface in place.
 * @param self       target CompositeSurface
 * @param frameArena active per-frame CompositorArena for uniforms and instances
 * @param viewportW  active window viewport width in pixels
 * @param viewportH  active window viewport height in pixels
 * @param backingW   reusable OS backing surface width in pixels
 * @param backingH   reusable OS backing surface height in pixels
 * @param clearRGBA  packed RGBA8 background clear color
 * @return true on success, false on invalid handles or clear failure
 */
bool CompositeSurface_beginFrame(CompositeSurface *self, CompositorArena frameArena,
                                 u32 viewportW, u32 viewportH,
                                 u32 backingW, u32 backingH,
                                 u32 clearRGBA)
{
    if (!self || !frameArena.pointer || frameArena.pointer == FREED || viewportW == 0u || viewportH == 0u)
        return false;

    Surface *surf = CompositeSurface_surface(self);
    Graphics g = Surface_graphics(surf);
    if (g.pointer && g.pointer != FREED)
        (discard) Graphics_attachPool(g, ImageArena_pool(frameArena));

    if (!Surface_resize(surf, viewportW, viewportH, backingW, backingH))
        return false;

    CompositeSurface_setFrameArenaField(self, frameArena);
    return Surface_begin(surf, clearRGBA);
}

/**
 * Begins an offscreen ImagePool-backed composite pass (used when filter scopes
 * or offscreen capture require a linear GraphicsImage target).
 * @param self       target CompositeSurface
 * @param frameArena active per-frame CompositorArena
 * @param width      target width in pixels
 * @param height     target height in pixels
 * @param clearRGBA  packed RGBA8 background clear color
 * @param outBoard   receives the allocated GraphicsImage target
 * @return true on success, false on allocation or clear failure
 */
bool CompositeSurface_beginOffscreen(CompositeSurface *self, CompositorArena frameArena,
                                     u32 width, u32 height,
                                     u32 clearRGBA, GraphicsImage *outBoard)
{
    if (!self || !frameArena.pointer || frameArena.pointer == FREED || !outBoard || width == 0u || height == 0u)
        return false;

    Graphics g = Surface_graphics(CompositeSurface_surface(self));
    if (!g.pointer || g.pointer == FREED)
        return false;

    (discard) Graphics_attachPool(g, ImageArena_pool(frameArena));
    CompositeSurface_setFrameArenaField(self, frameArena);
    GraphicsImage board = GraphicsImage(g, frameArena, width, height, PIXEL_FORMAT_RGBA8_UNORM);
    if (!GraphicsImage_isValid(&board))
        return false;

    *outBoard = board;
    Graphics_setTarget(g, GraphicsImage_image(outBoard));
    return Graphics_clear(g, clearRGBA);
}
