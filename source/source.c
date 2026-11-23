/** source/source.c, SceneSource construction and rect fit. */

#include "vex.h"
#include "source/source.h"

;;DEFINITION
/**
 * SceneSource descriptor binding a published GraphicsImage and its monotonic
 * sceneVersion to a compositor event rectangle.
 */
;;OVERVIEW
/**
 * ============================================================================
 * CLASS: SceneSource (compositor/source/source.c)
 * ============================================================================
 * Lightweight value descriptor referencing a rendered scene image.
 *
 * FUNCTION REGISTRY:
 *   - SceneSource_3(sceneImage, sceneVersion, eventRect)
 * ============================================================================
 */

SceneSource SceneSource_3(const GraphicsImage *sceneImage, u64 sceneVersion, Rect eventRect) {
    return (SceneSource){
        .sceneImage = sceneImage,
        .sceneVersion = sceneVersion,
        .eventRect = eventRect,
        ._pad = { 0u, 0u }
    };
}
