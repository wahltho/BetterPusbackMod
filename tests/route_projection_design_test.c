/* Host-only SDK model + actual production projection and selection owners. */
#include <assert.h>
#include <float.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef strlcpy
#undef strlcpy
#endif
#include <acfutils/helpers.h>
#include <acfutils/math.h>
#include <acfutils/safe_alloc.h>
#include <XPLMScenery.h>
#include "driving.h"

#define MIN_STEERING_ARM_LEN 4
#define MAX_OFF_PATH_ANGLE 20
#define OFF_PATH_CORR_ANGLE 35
#define STEER_GATE(x, g) MIN(MAX((x), -(g)), (g))
#define BP_WARN_LOG ""
int bp_xp_ver = 12450;
void log_impl(const char *file, int line, const char *fmt, ...)
{ (void)file; (void)line; (void)fmt; }
void XPLMDebugString(const char *message) { (void)message; }
#include "projection_geometry.inc"
#include "projection_driving.inc"

static struct {
    double lat, lon, elevation, sx, sz;
    vect3_t origin;
    unsigned creates, destroys, probes, transforms;
    int fail_create, bad_world, bad_local, fail_probe_at, bad_hit_at, oscillate;
} sdk;
static double max_roundtrip, max_steer_error, max_recorded_error;
static double negative_old_shift, negative_old_steer, negative_new_steer;
static unsigned roundtrips, comparisons, failure_checks, loader_checks;
static unsigned live_copies;

/* WGS84 ENU scene model, not an emulation of X-Plane's exact earth model. */
static geo_pos3_t inverse_ecef(vect3_t p)
{
    const double radial = hypot(p.x, p.y);
    double lat = atan2(p.z, radial * (1-wgs84.ecc2));
    for (unsigned i = 0; i < 15; i++) {
        double n = wgs84.a/sqrt(1-wgs84.ecc2*POW2(sin(lat)));
        lat = atan2(p.z+wgs84.ecc2*n*sin(lat), radial);
    }
    double n = wgs84.a/sqrt(1-wgs84.ecc2*POW2(sin(lat)));
    double h = radial*cos(lat)+p.z*sin(lat)-n*(1-wgs84.ecc2*POW2(sin(lat)));
    return GEO_POS3(RAD2DEG(lat), RAD2DEG(atan2(p.y,p.x)), h);
}

void XPLMWorldToLocal(double lat, double lon, double alt,
    double *x, double *y, double *z)
{
    sdk.transforms++;
    vect3_t p = geo2ecef_mtr(GEO_POS3(lat,lon,alt), &wgs84);
    double dx=p.x-sdk.origin.x, dy=p.y-sdk.origin.y, dz=p.z-sdk.origin.z;
    double a=DEG2RAD(sdk.lat), b=DEG2RAD(sdk.lon);
    *x=-sin(b)*dx+cos(b)*dy;
    *y=cos(a)*cos(b)*dx+cos(a)*sin(b)*dy+sin(a)*dz;
    *z=sin(a)*cos(b)*dx+sin(a)*sin(b)*dy-cos(a)*dz;
    if (sdk.bad_world) *x = NAN;
}

void XPLMLocalToWorld(double x, double y, double z,
    double *lat, double *lon, double *alt)
{
    double a=DEG2RAD(sdk.lat), b=DEG2RAD(sdk.lon);
    vect3_t p=VECT3(sdk.origin.x-sin(b)*x+cos(a)*cos(b)*y+sin(a)*cos(b)*z,
        sdk.origin.y+cos(b)*x+cos(a)*sin(b)*y+sin(a)*sin(b)*z,
        sdk.origin.z+sin(a)*y-cos(a)*z);
    geo_pos3_t g=inverse_ecef(p);
    *lat=g.lat; *lon=g.lon; *alt=g.elev;
    if (sdk.bad_local) *alt=NAN;
}

XPLMProbeRef XPLMCreateProbe(XPLMProbeType type)
{
    assert(type == xplm_ProbeY);
    sdk.creates++;
    return sdk.fail_create ? NULL : &sdk;
}

void XPLMDestroyProbe(XPLMProbeRef p)
{ assert(p == &sdk); sdk.destroys++; }

XPLMProbeResult XPLMProbeTerrainXYZ(XPLMProbeRef p, float x, float y,
    float z, XPLMProbeInfo_t *hit)
{
    assert(p == &sdk && y == 0 && hit->structSize == sizeof(*hit));
    sdk.probes++;
    if ((int)sdk.probes == sdk.fail_probe_at) return xplm_ProbeMissed;
    double target=sdk.elevation+sdk.sx*x+sdk.sz*z;
    if (sdk.oscillate) target += sdk.probes%2 ? 3000 : -3000;
    double lo=-100000, hi=100000;
    /* A vertical ray through a constant-MSL or sloping-MSL surface. */
    for (unsigned i=0; i<55; i++) {
        double lat,lon,alt, mid=(lo+hi)/2;
        XPLMLocalToWorld(x,mid,z,&lat,&lon,&alt);
        if (alt < target) lo=mid; else hi=mid;
    }
    hit->locationX=x; hit->locationY=(lo+hi)/2; hit->locationZ=z;
    if ((int)sdk.probes == sdk.bad_hit_at) hit->locationY=NAN;
    return xplm_ProbeHitTerrain;
}

#include "projection_original.inc"
static void *tracked_calloc(size_t count, size_t size)
{ void *p=calloc(count,size); assert(p); live_copies++; return p; }
static void tracked_free(void *p)
{ assert(p && live_copies); live_copies--; free(p); }
#define safe_calloc tracked_calloc
#define free tracked_free
#include "projection_conversion.inc"
#undef free
#undef safe_calloc

static list_t cache;
static avl_tree_t *routes_load(void);
static void routes_free(avl_tree_t *);
#include "projection_loaders.inc"

static avl_tree_t *routes_load(void)
{
    avl_tree_t *tree=calloc(1,sizeof(*tree));
    route_table_create(tree);
    if (list_head(&cache)) {
        route_t *r=calloc(1,sizeof(*r));
        list_create(&r->segs,sizeof(seg_t),offsetof(seg_t,node));
        for (seg_t *s=list_head(&cache); s; s=list_next(&cache,s)) {
            seg_t *copy=calloc(1,sizeof(*copy)); *copy=*s;
            memset(&copy->node,0,sizeof(copy->node));
            list_insert_tail(&r->segs,copy);
        }
        seg_t *first=list_head(&r->segs);
        r->pos=first->start_pos_geo; r->hdg=first->start_hdg;
        r->pos_ecef=geo2ecef_mtr(GEO_POS3(r->pos.lat,r->pos.lon,0),&wgs84);
        avl_add(tree,r);
    }
    return tree;
}

static void reset_sdk(double lat, double lon, double elevation)
{
    assert(live_copies == 0);
    memset(&sdk,0,sizeof(sdk));
    sdk.lat=lat; sdk.lon=lon; sdk.elevation=elevation;
    sdk.origin=geo2ecef_mtr(GEO_POS3(lat,lon,0),&wgs84);
}

static void list_init(list_t *l)
{ list_create(l,sizeof(seg_t),offsetof(seg_t,node)); }
static void dispose(list_t *l, bool_t tracked)
{
    seg_t *s;
    while ((s=list_remove_head(l)) != NULL) {
        if (tracked) tracked_free(s); else free(s);
    }
    list_destroy(l);
}
static void append(list_t *l, seg_t s)
{
    seg_t *copy=calloc(1,sizeof(*copy)); *copy=s;
    memset(&copy->node,0,sizeof(copy->node)); list_insert_tail(l,copy);
}

static seg_t save_segment(vect2_t start, vect2_t end, bool_t turn)
{
    seg_t s={.type=turn ? SEG_TYPE_TURN : SEG_TYPE_STRAIGHT,
        .start_pos=start,.end_pos=end,.start_hdg=310.9,.end_hdg=280.9,
        .have_local_coords=B_TRUE,.backward=B_TRUE,.user_placed=B_TRUE};
    if (turn) {s.turn.r=6.649; s.turn.right=B_TRUE;}
    else s.len=vect2_dist(start,end);
    original_seg_local2world(&s);
    assert(s.have_world_coords);
    s.have_local_coords=B_FALSE;
    if (!turn) s.len=vect3_dist(geo2ecef_mtr(GEO_POS3(s.start_pos_geo.lat,
        s.start_pos_geo.lon,0),&wgs84),geo2ecef_mtr(GEO_POS3(s.end_pos_geo.lat,
        s.end_pos_geo.lon,0),&wgs84));
    return s;
}

static void roundtrip_cases(void)
{
    const double origins[][2]={{0,0},{50,-119},{78,15},{-34,151},{0,179.9}};
    const double heights[]={-400,0,430,2000,7000};
    const vect2_t starts[]={{0,0},{-27279,50101},{90000,-80000},
        {150000,-160000},{150000.0078125,-160000.0078125}};
    for (unsigned o=0;o<5;o++) for (unsigned h=0;h<5;h++)
    for (unsigned p=0;p<5;p++) for (unsigned slope=0;slope<2;slope++)
    for (unsigned turn=0;turn<2;turn++) {
        reset_sdk(origins[o][0],origins[o][1],heights[h]);
        sdk.sx=slope*.005; sdk.sz=slope*-.003;
        vect2_t end=vect2_add(starts[p],VECT2(300,127));
        seg_t s=save_segment(starts[p],end,turn), before=s;
        unsigned calls=sdk.probes;
        assert(seg_world2local(&s));
        assert(sdk.probes-calls >= 4 && sdk.probes-calls <= 8 &&
            sdk.creates == sdk.destroys);
        double error=fmax(vect2_dist(s.start_pos,starts[p]),vect2_dist(s.end_pos,end));
        max_roundtrip=fmax(max_roundtrip,error); assert(error < .01);
        assert(memcmp(&s.start_pos_geo,&before.start_pos_geo,sizeof(geo_pos2_t)) == 0);
        assert(memcmp(&s.end_pos_geo,&before.end_pos_geo,sizeof(geo_pos2_t)) == 0);
        assert(s.start_hdg==before.start_hdg && s.end_hdg==before.end_hdg &&
            s.backward==before.backward && s.user_placed==before.user_placed);
        if (turn) assert(memcmp(&s.turn,&before.turn,sizeof(s.turn)) == 0);
        else assert(s.len == vect2_dist(s.start_pos,s.end_pos));
        seg_t local=s; calls=sdk.probes;
        assert(seg_world2local(&s) && sdk.probes==calls &&
            memcmp(&s,&local,sizeof(s))==0);
        roundtrips++;
    }
}

static void failure_cases(void)
{
    for (unsigned mode=0;mode<10;mode++) {
        reset_sdk(50,-119,430);
        seg_t s=save_segment(VECT2(-27000,50000),VECT2(-26700,50100),B_FALSE);
        if (mode==0) sdk.fail_create=1;
        if (mode==1) sdk.bad_world=1;
        if (mode==2) sdk.bad_local=1;
        if (mode==3) sdk.fail_probe_at=sdk.probes+1;
        if (mode==4) sdk.bad_hit_at=sdk.probes+1;
        if (mode==5) sdk.oscillate=1;
        if (mode==6) s.start_pos_geo.lat=NAN;
        if (mode==7) s.end_pos_geo.lon=181;
        if (mode==8) s.have_world_coords=B_FALSE;
        if (mode==9) sdk.fail_probe_at=sdk.probes+3; /* end after converged start */
        seg_t before=s;
        unsigned calls=sdk.probes;
        assert(!seg_world2local(&s));
        if (mode==5) assert(sdk.probes-calls==ROUTE_PROJECTION_MAX_PASSES);
        if (mode==9) assert(sdk.probes-calls==3);
        assert(memcmp(&s,&before,sizeof(s))==0);
        assert(sdk.creates == sdk.destroys+(sdk.fail_create ? 1u:0u));
        failure_checks++;
    }
}

static void loader_cases(void)
{
    for (unsigned legacy=0;legacy<2;legacy++) for (unsigned fail=0;fail<3;fail++) {
        reset_sdk(50,-119,430); list_init(&cache);
        seg_t s=save_segment(VECT2(-27279,50101),VECT2(-27276,50099),B_TRUE);
        append(&cache,s);
        append(&cache,save_segment(s.end_pos,VECT2(-27200,50080),B_FALSE));
        seg_t before=*(seg_t *)list_head(&cache);
        list_t out; list_init(&out);
        if (fail==1) sdk.fail_probe_at=sdk.probes+1;
        if (fail==2) ((seg_t *)list_tail(&cache))->end_pos_geo.lat=NAN;
        if (legacy) route_load_legacy(s.start_pos_geo,s.start_hdg,&out);
        else route_load(s.start_pos_geo,s.start_hdg,&out);
        assert(list_count(&out)==(fail ? 0u:2u));
        assert(memcmp(list_head(&cache),&before,sizeof(before))==0);
        if (!fail) {
            seg_t *first=list_head(&out), *last=list_tail(&out);
            assert(vect2_dist(first->start_pos,s.start_pos)<.01);
            assert(last->len==vect2_dist(last->start_pos,last->end_pos));
            dispose(&out,B_TRUE);
        } else list_destroy(&out);
        assert(live_copies==0 && sdk.creates==sdk.destroys);
        dispose(&cache,B_FALSE); loader_checks++;
    }
    /* Geographic match at the correct stand, then local projection diverges. */
    reset_sdk(50,-119,430); list_init(&cache);
    seg_t s=save_segment(VECT2(-27279,50101),VECT2(-27200,50080),B_FALSE);
    append(&cache,s);
    seg_t old=s; original_seg_world2local(&old);
    assert(vect2_dist(old.start_pos,s.start_pos)>3.7);
    list_t out; list_init(&out);
    route_load_legacy(s.start_pos_geo,s.start_hdg,&out);
    assert(list_count(&out)==1 && vect2_dist(((seg_t *)list_head(&out))->start_pos,s.start_pos)<.01);
    dispose(&out,B_TRUE);
    /* Selection remains geographic: reject a neighboring stand, no probing. */
    double lat,lon,alt;
    XPLMLocalToWorld(s.start_pos.x+28.252,430,-s.start_pos.y,&lat,&lon,&alt);
    list_init(&out); unsigned probes=sdk.probes;
    route_load_legacy(GEO_POS2(lat,lon),s.start_hdg,&out);
    assert(list_head(&out)==NULL && sdk.probes==probes);
    list_destroy(&out); dispose(&cache,B_FALSE); loader_checks+=2;
}

#include "projection_trace_cases.inc"

static vehicle_t comparison_vehicle(void)
{
    return (vehicle_t){.wheelbase=15.7368706465,.max_steer=75,
        .max_fwd_spd=2,.max_rev_spd=1.11,.max_fwd_ang_vel=6,
        .max_rev_ang_vel=4,.max_centr_accel=.1,.max_accel=.25,.max_decel=.17};
}

static size_t sample_command(const seg_t *segments, size_t count,
    vehicle_pos_t p, vehicle_t veh, double factor, double dt,
    double *steer, double *speed)
{
    list_t l; list_init(&l);
    for (size_t i=0;i<count;i++) append(&l,segments[i]);
    double mis=0; bool_t decel=B_FALSE;
    p.spd/=factor;
    /* Match bp_run_push: consumed heads are retried in the same frame. */
    while (list_head(&l) && !drive_segs(&p,&veh,&l,&mis,dt*factor,
        steer,speed,&decel)) {}
    size_t remaining=list_count(&l);
    if (!remaining) *steer=*speed=0;
    *speed*=factor; dispose(&l,B_FALSE);
    return remaining;
}

static void entry_comparisons(void)
{
    const vect2_t offsets[]={{0,0},{.5,0},{-.5,0},{0,.5},{0,-.5},
        {.99,0},{1.01,0},{1.8387731,-3.3699287},{16.357,23.036}};
    const double factors[]={1,1.5,2}, headings[]={-1,0,1};
    for (unsigned direction=0;direction<2;direction++)
    for (unsigned mirror=0;mirror<2;mirror++) {
        reset_sdk(50,-119,430);
        seg_t fresh[4], projected[4];
        for (unsigned i=0;i<4;i++) {
            fresh[i]=trace_segments[i];
            fresh[i].start_pos.x=-27279+(mirror ? -1:1)*fresh[i].start_pos.x;
            fresh[i].start_pos.y+=50101;
            fresh[i].end_pos.x=-27279+(mirror ? -1:1)*fresh[i].end_pos.x;
            fresh[i].end_pos.y+=50101;
            if (mirror) {
                fresh[i].start_hdg=normalize_hdg(-fresh[i].start_hdg);
                fresh[i].end_hdg=normalize_hdg(-fresh[i].end_hdg);
                if (fresh[i].type==SEG_TYPE_TURN) fresh[i].turn.right=!fresh[i].turn.right;
            }
            if (direction) {
                fresh[i].backward=B_FALSE;
                fresh[i].start_hdg=normalize_hdg(fresh[i].start_hdg+180);
                fresh[i].end_hdg=normalize_hdg(fresh[i].end_hdg+180);
                if (fresh[i].type==SEG_TYPE_TURN) fresh[i].turn.right=!fresh[i].turn.right;
            }
            fresh[i].have_world_coords=B_FALSE;
            original_seg_local2world(&fresh[i]);
            projected[i]=fresh[i]; projected[i].have_local_coords=B_FALSE;
            assert(seg_world2local(&projected[i]));
        }
        for (unsigned head=0;head<4;head++)
        for (unsigned offset=0;offset<9;offset++) for (unsigned f=0;f<3;f++)
        for (unsigned h=0;h<3;h++) for (unsigned cadence=0;cadence<3;cadence++) {
            vehicle_pos_t p={.pos=vect2_add(fresh[head].start_pos,offsets[offset]),
                .hdg=normalize_hdg(fresh[head].start_hdg+headings[h]),
                .spd=(direction ? 1:-1)*.4*factors[f]};
            double a,b,sa,sb,dt=1.0/(cadence==0 ? 20:cadence==1 ? 60:120);
            size_t na=sample_command(fresh+head,4-head,p,comparison_vehicle(),factors[f],dt,&a,&sa);
            size_t nb=sample_command(projected+head,4-head,p,comparison_vehicle(),factors[f],dt,&b,&sb);
            assert(na==nb);
            max_steer_error=fmax(max_steer_error,fabs(a-b));
            assert(fabs(a-b)<.001 && fabs(sa-sb)<.00001);
            /* Pose/route offset is not silently removed by projection. */
            assert(vect2_dist(p.pos,projected[head].start_pos) >=
                vect2_abs(offsets[offset])-.01);
            comparisons++;
        }
    }
    /* Recorded observations, not a resimulation or endpoint/stability proof. */
    vehicle_t veh=comparison_vehicle();
    for (unsigned i=0;i<sizeof(frozen_samples)/sizeof(frozen_samples[0]);i++) {
        const frozen_sample_t *s=&frozen_samples[i];
        double steer,speed;
        assert(sample_command(trace_segments,4,s->position,veh,2,s->dt,&steer,&speed));
        max_recorded_error=fmax(max_recorded_error,fabs(steer-s->recorded));
        assert(fabs(steer-s->recorded)<.00001);
    }
}

static void negative_entry_control(void)
{
    reset_sdk(50,-119,429.702667);
    seg_t fresh[4], old[4], corrected[4];
    const vect2_t origin=VECT2(-27279.1939577,50101.4978109);
    for (unsigned i=0;i<4;i++) {
        fresh[i]=trace_segments[i];
        fresh[i].start_pos=vect2_add(origin,fresh[i].start_pos);
        fresh[i].end_pos=vect2_add(origin,fresh[i].end_pos);
        original_seg_local2world(&fresh[i]);
        old[i]=corrected[i]=fresh[i];
        old[i].have_local_coords=corrected[i].have_local_coords=B_FALSE;
        original_seg_world2local(&old[i]);
        assert(seg_world2local(&corrected[i]));
    }
    negative_old_shift=vect2_dist(old[0].start_pos,origin);
    assert(negative_old_shift>3.7);
    assert(vect2_dist(corrected[0].start_pos,origin)<.01);
    vehicle_pos_t p=frozen_samples[0].position;
    /* Approximate observed entry state, held fixed across all three routes. */
    p.pos=vect2_add(p.pos,vect2_add(origin,VECT2(1.8387731,-3.3699287)));
    double fresh_steer,speed;
    assert(sample_command(fresh,4,p,comparison_vehicle(),2,frozen_samples[0].dt,
        &fresh_steer,&speed));
    assert(sample_command(old,4,p,comparison_vehicle(),2,frozen_samples[0].dt,
        &negative_old_steer,&speed));
    assert(sample_command(corrected,4,p,comparison_vehicle(),2,frozen_samples[0].dt,
        &negative_new_steer,&speed));
    assert(negative_old_steer<0 && negative_new_steer>0);
    assert(fabs(negative_new_steer-fresh_steer)<.001);
}

int main(void)
{
    roundtrip_cases(); failure_cases(); loader_cases(); entry_comparisons();
    negative_entry_control();
    assert(live_copies==0 && sdk.creates==sdk.destroys);
    printf("{\"roundtrips\":%u,\"failure_checks\":%u,\"loader_checks\":%u,"
        "\"entry_comparisons\":%u,\"frozen_samples\":%zu,"
        "\"max_roundtrip_m\":%.12g,\"max_steer_parity_deg\":%.12g,"
        "\"max_recorded_reconstruction_deg\":%.12g,"
        "\"negative_old_shift_m\":%.12g,\"negative_old_steer_deg\":%.12g,"
        "\"negative_corrected_steer_deg\":%.12g}\n",
        roundtrips,failure_checks,loader_checks,comparisons,
        sizeof(frozen_samples)/sizeof(frozen_samples[0]),max_roundtrip,
        max_steer_error,max_recorded_error,negative_old_shift,
        negative_old_steer,negative_new_steer);
    return 0;
}
