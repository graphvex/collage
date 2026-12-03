#include "type/re_type.h"
#include "vex.h"
#include "schedule/compositor_lane_internal.h"
#include "nio/compositor_memory.h"

#include <string.h>

;;DEFINITION
/**
 * ============================================================================
 * DEFINITION: CompositorLane (graphvex/compositor/schedule/compositor_lane.c)
 * ============================================================================
 * Owns collage's dedicated VTHREAD_ROLE_COLLAGE CPU+GPU lane so UI composition
 * executes off Thread 0 and synchronizes with upstream datamosh/meld vthreads
 * via GPU timeline fences while Thread 0 handles only live-resize and present.
 * ============================================================================
 */

;;OVERVIEW
/**
 * ============================================================================
 * CLASS: CompositorLane (schedule/compositor_lane.c)
 * ============================================================================
 * Thin wrapper around a VTHREAD_ROLE_COLLAGE vthread allocated in Compositor_arena.
 *
 * --CONSTRUCTORS-------------------------
 * public   CompositorLane_1          opens a VTHREAD_ROLE_COLLAGE lane
 *
 * --FUNCTIONS----------------------------
 * public   CompositorLane_destroy    tears down vthread and frees lane
 * public   CompositorLane_submit     queues a composition pass off Thread 0
 * public   CompositorLane_waitProducer encodes GPU wait on upstream vthread
 * public   CompositorLane_signal     signals compositor output fence
 * public   CompositorLane_flush      bounded drain wait
 *
 * --GETTERS------------------------------
 * public   CompositorLane_vthread    returns owned vthread handle
 * public   CompositorLane_fenceValue reads latest compositor fence value
 * ============================================================================
 */

;;GETTER
private vthread compLaneWorker(CompositorLane lane)
{
    CompositorLaneData *x = lane.pointer;

    if (!x || x == FREED) {
        vthread empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return (*x).worker;
}

;;SETTER
private fn compLaneSetWorker(CompositorLane lane, vthread vt)
{
    CompositorLaneData *x = lane.pointer;

    if (!x || x == FREED)
        return;

    (*x).worker = vt;
}

;;CONSTRUCTOR
CompositorLane CompositorLane_1(Graphics g)
{
    CompositorLane empty;
    empty.id = 0u;
    empty.pointer = nullptr;

    CompositorLaneData *data = (CompositorLaneData*) MemoryArena_alloc(
        Compositor_arena(), TYPE_BYTE_ARRAY, sizeof(CompositorLaneData));
    if (!data)
        return empty;

    memset(data, 0, sizeof(CompositorLaneData));
    CompositorLane lane;
    lane.id = TYPE_BYTE_ARRAY;
    lane.pointer = data;

    vthread vt = vthread(g, VTHREAD_ROLE_COLLAGE, "collage.compose");
    if (!vt.pointer || vt.pointer == FREED) {
        Object_free(lane);
        return empty;
    }

    compLaneSetWorker(lane, vt);
    return lane;
}

;;DECONSTRUCT
fn CompositorLane_destroy(CompositorLane *lane)
{
    if (!lane)
        return;

    CompositorLane handle = *lane;
    if (!handle.pointer || handle.pointer == FREED)
        return;

    vthread vt = compLaneWorker(handle);
    vthread empty;
    empty.id = 0u;
    empty.pointer = nullptr;
    compLaneSetWorker(handle, empty);

    if (vt.pointer && vt.pointer != FREED)
        vthread_destroy(&vt);

    Object_free(*lane);
}

bool CompositorLane_submit(CompositorLane lane, VThreadTaskFn passFn, any userdata)
{
    if (!lane.pointer || lane.pointer == FREED)
        return false;

    return vthread_submit(compLaneWorker(lane), passFn, userdata);
}

bool CompositorLane_waitProducer(CompositorLane lane, vthread producer, u64 fenceValue)
{
    if (!lane.pointer || lane.pointer == FREED)
        return false;

    return vthread_wait(compLaneWorker(lane), producer, fenceValue);
}

u64 CompositorLane_signal(CompositorLane lane)
{
    if (!lane.pointer || lane.pointer == FREED)
        return 0u;

    return vthread_signal(compLaneWorker(lane));
}

bool CompositorLane_flush(CompositorLane lane, u32 timeoutMs)
{
    if (!lane.pointer || lane.pointer == FREED)
        return false;

    return vthread_flush(compLaneWorker(lane), timeoutMs);
}

;;GETTER
vthread CompositorLane_vthread(CompositorLane lane)
{
    if (!lane.pointer || lane.pointer == FREED) {
        vthread empty;
        empty.id = 0u;
        empty.pointer = nullptr;
        return empty;
    }

    return compLaneWorker(lane);
}

;;GETTER
u64 CompositorLane_fenceValue(CompositorLane lane)
{
    if (!lane.pointer || lane.pointer == FREED)
        return 0u;

    return vthread_fenceValue(compLaneWorker(lane));
}
