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
bool Presenter_present(const Presenter *self, const GraphicsImage *image);

#endif
