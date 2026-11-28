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
static vthread compLaneWorker(const CompositorLane *lane)
{
    return (*lane).worker;
}

;;SETTER
static fn compLaneSetWorker(CompositorLane *lane, vthread vt)
{
    (*lane).worker = vt;
}

;;CONSTRUCTOR
CompositorLane *CompositorLane_1(Graphics *g)
{
    CompositorLane *lane = (CompositorLane*) MemoryArena_alloc(
        Compositor_arena(), 0u, sizeof(CompositorLane));
    if (!lane)
        return nullptr;

    memset(lane, 0, sizeof(CompositorLane));
    vthread vt = vthread(g, VTHREAD_ROLE_COLLAGE, "collage.compose");
    if (!vt) {
        MemoryArena_free(Compositor_arena(), lane);
        return nullptr;
    }

    compLaneSetWorker(lane, vt);
    return lane;
}

;;DECONSTRUCT
fn CompositorLane_destroy(CompositorLane *lane)
{
    if (!lane)
        return;

    vthread vt = compLaneWorker(lane);
    compLaneSetWorker(lane, nullptr);
    if (vt)
        vthread_destroy(vt);

    MemoryArena_free(Compositor_arena(), lane);
}

bool CompositorLane_submit(CompositorLane *lane, VThreadTaskFn passFn, any userdata)
{
    if (!lane)
        return false;

    return vthread_submit(compLaneWorker(lane), passFn, userdata);
}

bool CompositorLane_waitProducer(CompositorLane *lane, vthread producer, u64 fenceValue)
{
    if (!lane)
        return false;

    return vthread_wait(compLaneWorker(lane), producer, fenceValue);
}

u64 CompositorLane_signal(CompositorLane *lane)
{
    if (!lane)
        return 0u;

    return vthread_signal(compLaneWorker(lane));
}

bool CompositorLane_flush(CompositorLane *lane, u32 timeoutMs)
{
    if (!lane)
        return false;

    return vthread_flush(compLaneWorker(lane), timeoutMs);
}

;;GETTER
vthread CompositorLane_vthread(const CompositorLane *lane)
{
    if (!lane)
        return nullptr;

    return compLaneWorker(lane);
}

;;GETTER
u64 CompositorLane_fenceValue(const CompositorLane *lane)
{
    if (!lane)
        return 0u;

    return vthread_fenceValue(compLaneWorker(lane));
}
