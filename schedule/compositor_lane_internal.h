#ifndef COLLAGE_SCHEDULE_COMPOSITOR_LANE_INTERNAL_H
#define COLLAGE_SCHEDULE_COMPOSITOR_LANE_INTERNAL_H

#include "schedule/compositor_lane.h"

/**
 * Internal state for collage's off-Thread-0 CompositorLane.
 *
 * vthread worker - owned VTHREAD_ROLE_COLLAGE CPU+GPU lane
 */
struct CompositorLaneData {
    vthread worker;
};

#endif
