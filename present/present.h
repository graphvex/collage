#ifndef COLLAGE_PRESENT_H
#define COLLAGE_PRESENT_H

/**
 * present/present.h -- swapchain-free Presenter into a native surface via Graphics.
 *
 * collage owns pure rendering and presentation; windowing, input, hit-testing,
 * and interactive event loops live above in darling.
 */

#include "graphvex.h"

;;CLASSNAME("Presenter")

/**
 * Swapchain-free presentation bridge from a Graphics context to a native surface.
 *
 * Graphics *graphics - borrowed active Graphics context
 * any nativeSurface  - borrowed opaque platform surface (NSView or CAMetalLayer)
 * u64 _pad[2]        - 32-byte alignment padding
 */
typedef struct Presenter {
    Graphics *graphics;
    any nativeSurface;
    u64 _pad[2];
} Presenter;

_Static_assert(sizeof(Presenter) == 32, "Presenter obeys 32-byte floor");

/**
 * Creates a Presenter binding a Graphics context to a native surface.
 * @param graphics      active Graphics context
 * @param nativeSurface opaque platform surface handle
 * @return initialized Presenter value
 */
Presenter Presenter_2(Graphics *graphics, any nativeSurface);
#define Presenter(...) CONSTRUCTOR_DISPATCH(Presenter, __VA_ARGS__)

/**
 * Presents a rendered GraphicsImage to the bound native surface via Graphics_present.
 * On Metal this runs a GPU compute blit into CAMetalLayer's nextDrawable.
 * @param self  Presenter handle
 * @param image rendered RGBA8 GraphicsImage to present
 * @return true on success, false on invalid handles or presentation failure
 */
bool Presenter_present(const Presenter *self, const GraphicsImage *image);
bool Presenter_presentSync(const Presenter *self, const GraphicsImage *image);
bool Presenter_submitDirect(const Presenter *self, u32 viewportW, u32 viewportH,
                            u32 surfaceW, u32 surfaceH, bool sync);

#endif
