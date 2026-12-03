"""Apply only the approved Legacy cache diff to a frozen source oracle."""


def with_legacy_pose_limits(source):
    old = '''    return (vect3_dist(route->pos_ecef, anchor->pos_ecef) <= 30 &&
        fabs(rel_hdg(route->hdg, anchor->hdg)) <= 10);'''
    new = '''    /* Recall and replacement must not cross into a neighboring stand. */
    return (isfinite(route->hdg) && isfinite(anchor->hdg) &&
        vect3_dist(route->pos_ecef, anchor->pos_ecef) <= 1.0 &&
        fabs(rel_hdg(route->hdg, anchor->hdg)) <= 1.0);'''
    old_comment = "apply 1.13 tolerances separately."
    assert source.count(old) == 1 and source.count(old_comment) == 1
    return source.replace(old, new).replace(
        old_comment, "apply the pose limits separately.")
