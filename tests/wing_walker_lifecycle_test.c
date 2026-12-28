#include <assert.h>
#include <stdio.h>
#include "wing_walker.c"
#include "clear_signal_gate.h"

static int handles[6], probes, objects, instances, scheduled, paused;
static float clock_sec, ground;
static bool ridge;
static XPLMDrawInfo_t pose;
static float data[5];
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
    assert(obj == &handles[4] && !refs[5]);
    assert(!strcmp(refs[0], WING_WALKER_SIGNAL_DATAREF));
    assert(!strcmp(refs[1], WING_WALKER_GESTURE_DATAREF));
    assert(!strcmp(refs[2], WING_WALKER_TURN_DATAREF));
    assert(!strcmp(refs[3], WING_WALKER_STRIDE_DATAREF));
    assert(!strcmp(refs[4], WING_WALKER_GAZE_DATAREF));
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
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_MOVING2CLEAR, B_FALSE, NULL);
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL, B_FALSE, NULL);
    assert(data[0] == 3 && data[1] == 1);
    for (int i = 0; i < clear_frames; i++) {
        clock_sec += .05f;
        wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL,
            B_FALSE, NULL);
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

static void check_approach(bool fast, bool classic, double speed)
{
    vect2_t points[] = {{2, -5}, {18, 8}, {1, 21}};
    acf_outline_t outline = {.pts = points, .num_pts = 3};
    tug_info_t info = {.tug = "AST-3F.obj", .apch_dist = 4};
    tug_t tug = {.info = &info, .pos.pos = VECT2(0, 7)};
    seg_t seg = {.type = SEG_TYPE_STRAIGHT, .backward = B_TRUE, .len = 8,
        .start_pos = VECT2(0, -2), .end_pos = VECT2(0, -10)};
    list_t route;
    list_create(&route, sizeof(seg), offsetof(seg_t, node));
    list_create(&tug.segs, sizeof(seg), offsetof(seg_t, node));
    list_insert_tail(&route, &seg);
    wing_walker_scene_t scene = {.route = &route, .outline = &outline,
        .tug = &tug, .fixed_offset = -2, .nosewheel_forward = 3, .max_speed = speed};
    wing_walker_t *owner = wing_walker_alloc("walker.obj");
    finish_load();
    clock_sec = 0;
    const int scheduled_before = scheduled;
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_GRABBING, B_FALSE, &scene);
    assert(data[0] == 2 && data[1] == 3 && !owner->anchor.captured);
    assert(fabs(pose.x + 5.1) < .001 && fabs(pose.z + 24.432) < .001);
    assert(pose.heading == 90 && scheduled == scheduled_before);
    bool walked = false, pivoted = false;
    for (int i = 1; i <= 100; i++) {
        const double y = -8 * i / 100.;
        clock_sec += .05f;
        tug.pos.pos.y = y + 7;
        wing_walker_update(owner, VECT2(0, y), 0, 5, PB_STEP_PUSHING, B_FALSE, &scene);
        assert(data[0] == 2 && data[1] == 3 && !owner->clear_sent);
        assert(data[2] == 0 || data[3] == 0);
        walked |= data[3] > 0;
        pivoted |= data[2] != 0;
    }
    assert(walked && pivoted && owner->entry.phase == WALKER_WATCH);
    assert(pose.heading == 180 && data[4] < 0 && fabs(pose.x + 1.5) < .001);
    assert(list_count(&route) == 1 && scheduled == scheduled_before);
    list_remove(&route, &seg);
    wing_walker_update(owner, VECT2(0, -8), 0, 5, PB_STEP_STOPPING, B_FALSE, &scene);
    assert(owner->entry.phase == WALKER_WATCH);
    wing_walker_update(owner, VECT2(0, -8), 0, 5, PB_STEP_STOPPED, B_FALSE, &scene);
    assert(data[0] == 1 && data[1] == 3 && data[4] < 0 && pose.heading == 180);
    assert(fabs(pose.x + 1.5) < .001 && fabs(pose.z + 24.432) < .001);
    for (int i = 0; i < 30; i++) {
        clock_sec += .05f;
        wing_walker_update(owner, VECT2(0, -8), 0, 5, PB_STEP_STOPPED, B_FALSE, &scene);
        assert(data[1] >= 3 || data[1] == 0);
    }
    assert(data[1] == 0 && fabs(data[4]) < .01);
    wing_walker_update(owner, VECT2(0, -8), 0, 5, PB_STEP_MOVING2CLEAR, B_FALSE, NULL);
    bp_clear_signal_gate_t gate = {.displayed = true, .acknowledged = classic};
    const int frames = fast ? 1 : (int)(BP_CLEAR_SIGNAL_MIN_SECONDS * 20);
    for (int i = 0; i <= frames; i++) {
        clock_sec += .05f;
        wing_walker_update(owner, VECT2(0, -8), 0, 5, PB_STEP_CLEAR_SIGNAL, B_FALSE, NULL);
        if (!classic && i == 1)
            assert(bp_clear_signal_acknowledge(&gate, true));
        if (i > 0)
            assert(bp_clear_signal_can_depart_after(&gate, i / 20., fast ? 0 :
                BP_CLEAR_SIGNAL_MIN_SECONDS) == (i == frames));
    }
    assert(scheduled == scheduled_before && owner->clear_sent);
    seg = (seg_t){.type = SEG_TYPE_STRAIGHT, .start_pos = tug.pos.pos,
        .end_pos = VECT2(20, -1), .start_hdg = 90, .end_hdg = 90};
    list_insert_tail(&tug.segs, &seg);
    wing_walker_depart(&owner, &tug, B_TRUE);
    assert(!owner && scheduled == scheduled_before + 1);
    for (int i = 0; i < 140 && frame() != 0; i++) {}
    assert(!departing && fabs(pose.x + 5.1) < .001 && pose.heading == 270);
    list_remove(&tug.segs, &seg);
    list_destroy(&tug.segs);
    list_destroy(&route);
    clock_sec = 0;
}

static void check_late_entry(void)
{
    vect2_t points[] = {{2, -5}, {18, 8}, {1, 21}};
    acf_outline_t outline = {.pts = points, .num_pts = 3};
    tug_info_t info = {.tug = "tevy-towbar-animated.obj", .lift_type = LIFT_TOWBAR,
        .rear_z = -1, .bar = {.hitch_z = -2.6, .hitch_h = .5, .pin_z = 4.5,
            .min_pitch = -15, .max_pitch = 15, .max_yaw = 60}};
    tug_t tug = {.info = &info, .pos.pos = VECT2(0, 10)};
    seg_t seg = {.type = SEG_TYPE_STRAIGHT, .backward = B_TRUE, .len = 30,
        .start_pos = VECT2(0, 0), .end_pos = VECT2(0, -30)};
    list_t route;
    list_create(&route, sizeof(seg), offsetof(seg_t, node));
    list_insert_tail(&route, &seg);
    wing_walker_scene_t scene = {.route = &route, .outline = &outline,
        .tug = &tug, .nosewheel_forward = 3, .max_speed = 2};
    wing_walker_t *owner = wing_walker_alloc("walker.obj");
    finish_load();
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_GRABBING, B_FALSE, &scene);
    assert(!data[0] && owner->entry.phase == WALKER_IDLE);
    tug.pos.pos.y = -10;
    clock_sec += .05f;
    wing_walker_update(owner, VECT2(0, -20), 0, 5, PB_STEP_PUSHING, B_FALSE, &scene);
    assert(data[0] == 2 && owner->entry.phase == WALKER_APPROACH);
    paused = 1;
    clock_sec += .25f;
    wing_walker_update(owner, VECT2(0, -20), 0, 5, PB_STEP_PUSHING, B_FALSE, &scene);
    assert(owner->entry.time == 0);
    paused = 0;
    clock_sec += .05f;
    wing_walker_update(owner, VECT2(0, -30), 0, 5, PB_STEP_STOPPED, B_FALSE, &scene);
    assert(!data[0] && owner->entry.phase == WALKER_RETIRED);
    clock_sec += .05f;
    wing_walker_update(owner, VECT2(0, -30), 0, 5, PB_STEP_STOPPED, B_FALSE, &scene);
    assert(data[0] == 1 && pose.heading == 180 && fabs(pose.x + 1.5) < .001);
    wing_walker_free(owner);
    for (int i = 0; i < 5; i++) {
        owner = wing_walker_alloc("walker.obj");
        finish_load();
        clock_sec = 0;
        tug.pos.pos.y = -10;
        wing_walker_update(owner, VECT2(0, -20), 0, 5, PB_STEP_PUSHING, B_FALSE, &scene);
        assert(data[0] == 2);
        clock_sec = i == 0 ? 1 : .05f;
        if (i == 1)
            tug.pos.pos = VECT2(-1.5, 2.432);
        if (i == 2)
            seg.end_pos.y = -29;
        wing_walker_update(owner, VECT2(0, -20), 0, 5,
            i == 4 ? PB_STEP_GRABBING : PB_STEP_PUSHING, i == 4,
            i == 3 ? NULL : &scene);
        assert(!data[0] && !data[4] && owner->entry.phase == WALKER_RETIRED);
        if (i == 4) {
            clock_sec += .05f;
            wing_walker_update(owner, VECT2(0, -20), 0, 5, PB_STEP_CONNECTED, B_TRUE, NULL);
            assert(data[0] == 1 && pose.heading == 180);
            wing_walker_update(owner, VECT2(0, -20), 0, 5, PB_STEP_STARTING, B_TRUE, NULL);
            assert(!data[0]);
        }
        seg.end_pos.y = -30;
        wing_walker_free(owner);
    }
    owner = wing_walker_alloc("walker.obj");
    finish_load();
    clock_sec = 0;
    seg.end_pos = VECT2(0, 30);
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_GRABBING, B_FALSE, &scene);
    assert(!data[0] && owner->entry.phase == WALKER_IDLE);
    wing_walker_free(owner);
    list_remove(&route, &seg);
    list_destroy(&route);
    clock_sec = 0;
}

int main(void)
{
    wing_walker_init();
    check_late_entry();
    for (int fast = 0; fast <= 1; fast++)
        for (int classic = 0; classic <= 1; classic++)
            for (int i = 0; i < 3; i++)
                check_approach(fast, classic, 1 + .5 * i);
    wing_walker_t *owner = wing_walker_alloc("walker.obj");
    wing_walker_depart(&owner, NULL, B_FALSE);
    assert(!owner && !probes && scheduled == 12);
    finish_load();
    assert(!objects && !instances && !pending);
    owner = wing_walker_alloc("walker.obj");
    finish_load();
    wing_walker_update(owner, VECT2(0, 0), 0, 5, PB_STEP_CLEAR_SIGNAL, B_FALSE, NULL);
    XPLMFlightLoopID loop = departure_loop;
    departure_loop = NULL;
    wing_walker_depart(&owner, NULL, B_FALSE);
    assert(!owner && !instances && scheduled == 12);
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
    assert(data[2] == 1 && data[3] > 0 && pose.x < -1.5);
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
