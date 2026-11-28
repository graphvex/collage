#ifndef COLLAGE_COMPOSITE_SURFACE_H
#define COLLAGE_COMPOSITE_SURFACE_H

/**
 * compose/composite_surface.h -- CompositeSurface extending graphvex Surface.
 *
 * collage owns painting, rect/text batching, damage tracking, scheduling, and
 * filter composition onto Surface. It NEVER presents to the screen; darling
 * Frame extends CompositeSurface and owns calling Surface_present.
 */

#include "graphvex.h"
#include "rect/rect.h"
#include "paint/paint.h"
#include "text/text.h"
#include "compose/compose.h"
#include "damage/damage.h"
#include "schedule/schedule.h"

;;CLASSNAME("CompositeSurface")
;;INHERITS("Surface")

/**
 * Compositing workspace inheriting graphvex Surface at offset 0.
 * Owns RectBatch, TextBatch, Compositor, DamageRegion, and CompositeScheduler
 * to paint into its inherited Surface without ever calling Surface_present.
 *
 * Surface base                 - embedded graphvex Surface at offset 0 (96B)
 * Compositor compositor        - forward compositor & pixel mapping (64B)
 * DamageRegion damage          - accumulated dirty damage bounds (64B)
 * CompositeScheduler scheduler - widget/scene invalidation scheduler (32B)
 * RectBatch *rectBatch         - owned GPU instanced rect batch
 * TextBatch *textBatch         - owned GPU instanced SDF text batch
 * CompositorArena *assetArena  - borrowed persistent GPU asset arena
 * CompositorArena *frameArena  - borrowed active per-frame GPU arena
 */
typedef struct CompositeSurface {
    Surface base;
    Compositor compositor;
    DamageRegion damage;
    CompositeScheduler scheduler;
    RectBatch *rectBatch;
    TextBatch *textBatch;
    CompositorArena *assetArena;
    CompositorArena *frameArena;
} CompositeSurface;

_Static_assert(offsetof(CompositeSurface, base) == 0, "CompositeSurface must inherit Surface at offset 0");
_Static_assert(sizeof(CompositeSurface) == 288, "CompositeSurface obeys 32-byte multiple (288B)");

bool CompositeSurface_initInPlace(CompositeSurface *self, Graphics *g,
                                  CompositorArena *assetArena, any nativeSurface,
                                  u32 width, u32 height, PixelFormat format,
                                  f32 backingScale);
fn CompositeSurface_deinit(CompositeSurface *self);

Surface *CompositeSurface_surface(CompositeSurface *self);
const Surface *CompositeSurface_surfaceConst(const CompositeSurface *self);
GraphicsBackingImage *CompositeSurface_backing(CompositeSurface *self);
Image *CompositeSurface_image(CompositeSurface *self);
Compositor *CompositeSurface_compositor(CompositeSurface *self);
DamageRegion *CompositeSurface_damage(CompositeSurface *self);
CompositeScheduler *CompositeSurface_scheduler(CompositeSurface *self);
RectBatch *CompositeSurface_rectBatch(const CompositeSurface *self);
TextBatch *CompositeSurface_textBatch(const CompositeSurface *self);
CompositorArena *CompositeSurface_assetArena(const CompositeSurface *self);
CompositorArena *CompositeSurface_frameArena(const CompositeSurface *self);

fn CompositeSurface_markDirty(CompositeSurface *self);
fn CompositeSurface_markDamage(CompositeSurface *self, RectI rect);
bool CompositeSurface_needsComposite(const CompositeSurface *self);
fn CompositeSurface_markComposed(CompositeSurface *self);

bool CompositeSurface_beginFrame(CompositeSurface *self, CompositorArena *frameArena,
                                 u32 viewportW, u32 viewportH,
                                 u32 backingW, u32 backingH,
                                 u32 clearRGBA);
bool CompositeSurface_beginOffscreen(CompositeSurface *self, CompositorArena *frameArena,
                                     u32 width, u32 height,
                                     u32 clearRGBA, GraphicsImage *outBoard);

#endif
