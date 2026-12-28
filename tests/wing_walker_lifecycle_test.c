#include <assert.h>
#include <stdio.h>
#include "wing_walker.c"
#include "clear_signal_gate.h"

static int handles[6], probes, objects, instances, scheduled, paused;
static float clock_sec, ground;
static bool ridge;
static XPLMDrawInfo_t pose;
static float data[4];
static XPLMFlightLoop_f tick;
static XPLMObjectLoaded_f loaded;
static void *context;

void log_impl(const char *file, int line, const char *fmt, ...)
{
    (void)file; (void)line; (void)fmt;
}

XPLMDataRef XPLMFindDataRef(const char *name)
{
    return &handles[strcmp(name, "sim/time/paused") == 0];
}
int XPLMGetDatai(XPLMDataRef ref) { assert(ref == &handles[1]); return paused; }
float XPLMGetDataf(XPLMDataRef ref) { assert(ref == handles); return clock_sec; }
XPLMFlightLoopID XPLMCreateFlightLoop(XPLMCreateFlightLoop_t *params)
{
    tick = params->callbackFunc;
    return &handles[2];
}
void XPLMDestroyFlightLoop(XPLMFlightLoopID id)
{
    assert(id == &handles[2]);
    tick = NULL;
}
void XPLMScheduleFlightLoop(XPLMFlightLoopID id, float interval, int relative)
{
    assert(id == &handles[2] && interval == -1 && relative);
    scheduled++;
}
XPLMProbeRef XPLMCreateProbe(XPLMProbeType type)
{
    assert(type == xplm_ProbeY);
    probes++;
    return &handles[3];
}
void XPLMDestroyProbe(XPLMProbeRef probe)
{
    assert(probe == &handles[3] && probes-- > 0);
}
XPLMProbeResult XPLMProbeTerrainXYZ(XPLMProbeRef probe, float x, float y,
    float z, XPLMProbeInfo_t *info)
{
    assert(probe == &handles[3] && isfinite(x) && y == 0 && isfinite(z));
    info->normalY = 1;
    info->locationY = ground + (ridge && x < -1.65f && x > -1.85f ? 1 : 0);
    return xplm_ProbeHitTerrain;
}
void XPLMLoadObjectAsync(const char *path, XPLMObjectLoaded_f callback, void *arg)
{
    assert(path);
    loaded = callback;
    context = arg;
}
static void finish_load(void)
{
    objects++;
    loaded(&handles[4], context);
}
void XPLMUnloadObject(XPLMObjectRef object)
{
    assert(object == &handles[4] && objects-- > 0 && !instances);
}
XPLMInstanceRef XPLMCreateInstance(XPLMObjectRef obj, const char **refs)
{
    assert(obj == &handles[4] && !refs[4]);
    assert(!strcmp(refs[0], WING_WALKER_SIGNAL_DATAREF));
    assert(!strcmp(refs[1], WING_WALKER_GESTURE_DATAREF));
    assert(!strcmp(refs[2], WING_WALKER_TURN_DATAREF));
    assert(!strcmp(refs[3], WING_WALKER_STRIDE_DATAREF));
    instances++;
    return &handles[5];
}
void XPLMDestroyInstance(XPLMInstanceRef instance)
{
    assert(instance == &handles[5] && instances-- == 1);
}
void XPLMInstanceSetPosition(XPLMInstanceRef instance, const XPLMDrawInfo_t *p,
    const float *values)
{
    assert(instance == &handles[5] && instances);
    pose = *p;
    memcpy(data, values, sizeof(data));
}
static wing_walker_t *begin_walk_after(tug_t *tug, int clear_frames)
{
    wing_walker_t *owner = wing_walker_alloc("walker.obj");
    finish_load();
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_MOVING2CLEAR, B_FALSE);
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL, B_FALSE);
    assert(data[0] == 3 && data[1] == 1);
    for (int i = 0; i < clear_frames; i++) {
        clock_sec += .05f;
        wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL,
            B_FALSE);
    }
    if (clear_frames >= 10)
        assert(data[1] == 2);
    wing_walker_depart(&owner, tug, B_TRUE);
    assert(!owner && departing && instances == 1);
    return departing;
}
static wing_walker_t *begin_walk(tug_t *tug)
{
    return begin_walk_after(tug, 0);
}
static float frame(void)
{
    clock_sec += .05f;
    return tick(0, 0, 0, NULL);
}
static void check_clear_duration(tug_t *tug, int clear_frames)
{
    wing_walker_t *walker = begin_walk_after(tug, clear_frames);
    assert(walker->motion.side == -1);
    assert(frame() == -1 && instances == 1);
    assert(walker->motion.departure_time <= .051);
    assert(data[2] == 0 && data[3] == 0);
    if (clear_frames >= 20)
        assert(data[1] > 2 && data[1] < 3);
    bool walked = false;
    for (int i = 0; i < 140 && frame() != 0; i++)
        walked |= data[3] > 0;
    assert(walked && !departing && !instances && !objects);
    assert(fabs(pose.x + 5.1) < .001);
    clock_sec = 0;
}
static void check_routes(tug_t *tug, seg_t *seg)
{
    const wing_walker_anchor_t anchor = {.captured = true, .y = 24};
    seg->end_pos = VECT2(0, 20);
    assert(walker_departure_side(&anchor, tug, true) == 0);
    seg->end_pos = VECT2(0, 10);
    assert(walker_departure_side(&anchor, tug, true) == -1);
    assert(walker_departure_side(&anchor, tug, false) == 1);
    seg->type = SEG_TYPE_TURN;
    seg->turn.r = 10;
    seg->turn.right = true;
    seg->end_hdg = 90;
    seg->end_pos = VECT2(10, 10);
    assert(walker_departure_side(&anchor, tug, true) == -1);
    seg->backward = true;
    seg->end_hdg = 270;
    seg->end_pos = VECT2(10, -10);
    assert(walker_departure_side(&anchor, tug, false) == 1);
    seg->end_pos = VECT2(0, 1);
    assert(walker_departure_side(&anchor, tug, true) == 0);
    seg->end_pos = VECT2(10, -10);
    tug->info->tug = "unknown.obj";
    assert(walker_departure_side(&anchor, tug, true) == 0);
}

int main(void)
{
    wing_walker_init();
    wing_walker_t *owner = wing_walker_alloc("walker.obj");
    wing_walker_depart(&owner, NULL, B_FALSE);
    assert(!owner && !probes && !scheduled);
    finish_load();
    assert(!objects && !instances && !pending);
    owner = wing_walker_alloc("walker.obj");
    finish_load();
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL, B_FALSE);
    XPLMFlightLoopID loop = departure_loop;
    departure_loop = NULL;
    wing_walker_depart(&owner, NULL, B_FALSE);
    assert(!owner && !instances && !scheduled);
    departure_loop = loop;
    tug_info_t info = {.tug = "AST-3F.obj"};
    tug_t tug = {.info = &info};
    seg_t seg = {.type = SEG_TYPE_STRAIGHT, .end_pos = VECT2(20, 0)};
    list_create(&tug.segs, sizeof(seg), offsetof(seg_t, node));
    list_insert_tail(&tug.segs, &seg);
    char *const models[] = {
        "AST-3F.obj", "TEVY-Towbar.tug/tevy-towbar-animated.obj"
    };
    for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); i++) {
        info.tug = models[i];
        check_clear_duration(&tug, 1);  /* Fast: depart on the next frame. */
        check_clear_duration(&tug, 20); /* Acknowledgement after one second. */
        check_clear_duration(&tug, (int)(BP_CLEAR_SIGNAL_MIN_SECONDS * 20));
        check_clear_duration(&tug, 600); /* Late acknowledgement. */
    }
    info.tug = models[0];
    assert(begin_walk(&tug)->motion.side == -1);
    list_remove(&tug.segs, &seg);
    paused = 1;
    for (int i = 0; i < 30; i++)
        assert(frame() == -1 && data[1] == 1);
    paused = 0;
    for (int i = 0; i < 100 && data[3] == 0; i++)
        assert(frame() == -1);
    assert(data[2] == -1 && data[3] > 0 && pose.x < -1.5);
    assert(pose.heading == 270);
    for (int i = 0; i < 120 && frame() != 0; i++) {}
    assert(fabs(pose.x + 5.1) < .001 && !departing && !instances && !objects);
    list_insert_tail(&tug.segs, &seg);
    begin_walk(&tug);
    for (int i = 0; i < 39; i++)
        assert(frame() == -1);
    ridge = true;
    clock_sec += .49f;
    assert(tick(0, 0, 0, NULL) == 0 && !departing);
    ridge = false;
    check_routes(&tug, &seg);
    list_remove(&tug.segs, &seg);
    list_destroy(&tug.segs);
    assert(begin_walk(NULL)->motion.side == 0);
    ground = 1;
    assert(frame() == 0 && !departing);
    begin_walk(NULL);
    clock_sec -= 5;
    assert(frame() == 0 && !departing);
    begin_walk(NULL);
    wing_walker_cancel_departure();
    wing_walker_cancel_departure();
    assert(frame() == 0 && !probes);
    owner = wing_walker_alloc("walker.obj");
    wing_walker_free(owner);
    wing_walker_shutdown();
    assert(!tick && !pending && !instances && !probes && !objects);
    puts("wing walker lifecycle tests passed");
    return 0;
}
