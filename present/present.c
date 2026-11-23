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
Presenter Presenter_2(Graphics *graphics, any nativeSurface) {
    Presenter p = { 0 };
    p.graphics = graphics;
    p.nativeSurface = nativeSurface;
    return p;
}

;;GETTER
static Graphics *Presenter_graphics(const Presenter *self) {
    return self ? (*self).graphics : nullptr;
}

;;GETTER
static any Presenter_surface(const Presenter *self) {
    return self ? (*self).nativeSurface : nullptr;
}

bool Presenter_present(const Presenter *self, const GraphicsImage *image) {
    Graphics *g = Presenter_graphics(self);
    if (!g || !GraphicsImage_isValid(image))
        return false;
    return Graphics_present(g, Presenter_surface(self), image);
}
