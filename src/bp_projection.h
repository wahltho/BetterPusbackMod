/* Clip planner geometry before the perspective divide. Column-major P * V. */
#ifndef BP_PROJECTION_H
#define BP_PROJECTION_H

#include <math.h>
#include <stdbool.h>

typedef struct {
    double x, y, z, w;
} bp_clip_point_t;

typedef struct {
    float x, y;
} bp_screen_point_t;

typedef struct {
    float matrix[16];
    float viewport[4];
} bp_projection_t;

static inline bp_clip_point_t
bp_clip_point(const bp_projection_t *p, double x, double y, double z)
{
    const float *m = p->matrix;
    return (bp_clip_point_t){
        m[0]*x + m[4]*y + m[8]*z + m[12],
        m[1]*x + m[5]*y + m[9]*z + m[13],
        m[2]*x + m[6]*y + m[10]*z + m[14],
        m[3]*x + m[7]*y + m[11]*z + m[15]};
}

static inline double
bp_clip_distance(bp_clip_point_t a, int plane)
{
    const double axis = plane < 2 ? a.x : plane < 4 ? a.y : a.z;
    return a.w + (plane & 1 ? -axis : axis);
}

static inline bp_clip_point_t
bp_clip_lerp(bp_clip_point_t a, bp_clip_point_t b, double t)
{
    return (bp_clip_point_t){a.x + t*(b.x - a.x), a.y + t*(b.y - a.y),
        a.z + t*(b.z - a.z), a.w + t*(b.w - a.w)};
}

static inline bool
bp_project_point(const bp_projection_t *p, bp_clip_point_t a, bp_screen_point_t *out)
{
    if (!(a.w > 1e-8) || !isfinite(a.w) || !isfinite(a.z))
        return false;
    out->x = p->viewport[0] + (a.x / a.w + 1) * 0.5 * p->viewport[2];
    out->y = p->viewport[1] + (a.y / a.w + 1) * 0.5 * p->viewport[3];
    return isfinite(out->x) && isfinite(out->y);
}

static inline bool
bp_project_line(const bp_projection_t *p, bp_clip_point_t a, bp_clip_point_t b,
    bp_screen_point_t *start, bp_screen_point_t *end)
{
    for (int plane = 0; plane < 6; plane++) {
        const double da = bp_clip_distance(a, plane);
        const double db = bp_clip_distance(b, plane);
        if (!isfinite(da) || !isfinite(db) || (da < 0 && db < 0))
            return false;
        if (da < 0)
            a = bp_clip_lerp(a, b, da / (da - db));
        else if (db < 0)
            b = bp_clip_lerp(a, b, da / (da - db));
    }
    return bp_project_point(p, a, start) && bp_project_point(p, b, end);
}

/* Clipping a convex quad against six planes adds at most six vertices. */
static inline int
bp_project_quad(const bp_projection_t *p, const bp_clip_point_t quad[4],
    bp_screen_point_t out[10])
{
    bp_clip_point_t buffer[2][10];
    for (int i = 0; i < 4; i++)
        buffer[0][i] = quad[i];
    int n = 4;
    for (int plane = 0; plane < 6; plane++) {
        const bp_clip_point_t *src = buffer[plane & 1];
        bp_clip_point_t *dst = buffer[1 - (plane & 1)];
        int count = 0;
        for (int i = 0; i < n; i++) {
            const bp_clip_point_t a = src[i], b = src[(i + 1) % n];
            const double da = bp_clip_distance(a, plane);
            const double db = bp_clip_distance(b, plane);
            if (!isfinite(da) || !isfinite(db))
                return 0;
            if ((da < 0) != (db < 0))
                dst[count++] = bp_clip_lerp(a, b, da / (da - db));
            if (db >= 0)
                dst[count++] = b;
        }
        n = count;
        if (n < 3)
            return 0;
    }
    for (int i = 0; i < n; i++)
        if (!bp_project_point(p, buffer[0][i], &out[i]))
            return 0;
    return n;
}
#endif
