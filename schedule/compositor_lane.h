#ifndef COLLAGE_SCHEDULE_COMPOSITOR_LANE_H
#define COLLAGE_SCHEDULE_COMPOSITOR_LANE_H

/**
 * schedule/compositor_lane.h -- dedicated off-Thread-0 vthread lane for
 * collage composition passes and zero-CPU-stall GPU handoffs from datamosh
 * and meld producers.
 */

#include "vex.h"
#include "graphvex.h"

;;CLASSNAME("CompositorLane")

typedef struct CompositorLane CompositorLane;

CompositorLane *CompositorLane_1(Graphics *g);
#define CompositorLane(...) CONSTRUCTOR_DISPATCH(CompositorLane, __VA_ARGS__)
fn CompositorLane_destroy(CompositorLane *lane);

bool CompositorLane_submit(CompositorLane *lane, VThreadTaskFn passFn, any userdata);
bool CompositorLane_waitProducer(CompositorLane *lane, vthread producer, u64 fenceValue);
u64 CompositorLane_signal(CompositorLane *lane);
bool CompositorLane_flush(CompositorLane *lane, u32 timeoutMs);

vthread CompositorLane_vthread(const CompositorLane *lane);
u64 CompositorLane_fenceValue(const CompositorLane *lane);

#endif
