/** present/present.c -- swapchain-free Presenter into a native surface via Graphics. */

#include "vex.h"
#include "present/present.h"

;;DEFINITION
/**
 * Swapchain-free Presenter binding a Graphics context to a native surface.
 * Owns no GPU resources; delegates presentation to Graphics_present.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASS: Presenter (compositor/present/present.c)
 * ============================================================================
 * Thin presentation bridge handing a GraphicsImage to Graphics_present.
 *
 * FUNCTION REGISTRY:
 *   - Presenter_2(graphics, nativeSurface)
 *   - Presenter_present(self, image)
 * ============================================================================
 */

;;CONSTRUCTOR
/**
 * Creates a Presenter binding a Graphics context to a native surface.
 * @param graphics      active Graphics context
 * @param nativeSurface opaque platform surface handle
 * @return initialized Presenter value
 */
Presenter Presenter_2(Graphics *graphics, any nativeSurface) {
    Presenter p = { 0 };
    p.graphics = graphics;
    p.nativeSurface = nativeSurface;
    return p;
}

;;GETTER
/**
 * Returns the borrowed Graphics context from a Presenter.
 * @param self Presenter handle
 * @return borrowed Graphics pointer or nullptr
 */
static Graphics *Presenter_graphics(const Presenter *self) {
    return self ? (*self).graphics : nullptr;
}

;;GETTER
/**
 * Returns the borrowed opaque native surface handle from a Presenter.
 * @param self Presenter handle
 * @return opaque platform surface pointer or nullptr
 */
static any Presenter_surface(const Presenter *self) {
    return self ? (*self).nativeSurface : nullptr;
}

/**
 * Presents a rendered GraphicsImage to the bound native surface via Graphics_present.
 * @param self  Presenter handle
 * @param image rendered RGBA8 GraphicsImage to present
 * @return true on success, false on invalid handles or presentation failure
 */
bool Presenter_present(const Presenter *self, const GraphicsImage *image) {
    Graphics *g = Presenter_graphics(self);
    if (!g || !GraphicsImage_isValid(image))
        return false;
    return Graphics_present(g, Presenter_surface(self), image);
}

/**
 * Presents a rendered GraphicsImage synchronously (presentsWithTransaction)
 * for tear-free programmatic or live window resizes.
 * @param self  Presenter handle
 * @param image rendered RGBA8 GraphicsImage to present
 * @return true on success, false on invalid handles or presentation failure
 */
bool Presenter_presentSync(const Presenter *self, const GraphicsImage *image) {
    Graphics *g = Presenter_graphics(self);
    if (!g || !GraphicsImage_isValid(image))
        return false;
    return Graphics_presentSync(g, Presenter_surface(self), image);
}

/**
 * Submits all recorded Graphics commands directly to the bound native surface
 * drawable without allocating an intermediate VideoPool framebuffer.
 * @param self      Presenter handle
 * @param viewportW active window viewport width in pixels
 * @param viewportH active window viewport height in pixels
 * @param surfaceW  fixed backing drawable width in pixels
 * @param surfaceH  fixed backing drawable height in pixels
 * @param sync      true for synchronous transactional present
 * @return true on success, false on invalid handles or submission failure
 */
bool Presenter_submitDirect(const Presenter *self, u32 viewportW, u32 viewportH,
                            u32 surfaceW, u32 surfaceH, bool sync) {
    Graphics *g = Presenter_graphics(self);
    any surface = Presenter_surface(self);
    if (!g || !surface)
        return false;
    return Graphics_submitToSurface(g, surface, viewportW, viewportH, surfaceW, surfaceH, sync);
}
