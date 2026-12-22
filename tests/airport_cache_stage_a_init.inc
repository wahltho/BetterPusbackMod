/* Frozen Stage A initializer from fdf9f8f, used only as a regression oracle. */
static bool_t
init_airport_database(void)
{
    int resolution_error;
    char *airport_root = airport_cache_resolve_root(bp_xpdir, &resolution_error);
    if (airport_root == NULL) {
        logMsg(BP_ERROR_LOG "Unable to allocate airport database path");
        return (B_FALSE);
    }
    if (resolution_error != 0)
        logMsg(BP_WARN_LOG "Unable to resolve airport database root %s: %s; "
            "using SDK path", bp_xpdir, strerror(resolution_error));
    char *cachedir = mkpathname(airport_root, "Output", "caches",
                                "BetterPushbackAirports.cache", NULL);
    airport_cache_manifest_t scenery_before = {0}, scenery_after = {0};
    airport_cache_previous_t previous = {0};
    bool_t success = B_FALSE;
    uint64_t start = nanoclock();
    bool have_scenery_manifest = airport_cache_manifest_compute(airport_root,
        &scenery_before);
    airport_cache_check_t result = airport_cache_manifest_check(cachedir,
        have_scenery_manifest ? &scenery_before : NULL, &previous);
    double inspection_ms = (nanoclock() - start) / 1000000.0;

    if (!have_scenery_manifest) {
        logMsg(BP_WARN_LOG "Airport cache %s: %s (%.1f ms); "
            "falling back to the library's path-only cache check", cachedir,
            airport_cache_check_name(result), inspection_ms);
    } else {
        char identity[96];
        snprintf(identity, sizeof(identity), "%" PRIu64
            " inputs, fingerprint %016" PRIx64, (uint64_t)scenery_before.input_count,
            scenery_before.fingerprint);
        logMsg(BP_INFO_LOG "Airport cache %s: manifest %s "
            "(%s, %.1f ms); %s", cachedir,
            airport_cache_check_name(result), identity, inspection_ms,
            result == AIRPORT_CACHE_MATCHED ? "checking library cache" :
            "invalidating library cache");
        if (result != AIRPORT_CACHE_MATCHED && previous.available) {
            snprintf(identity, sizeof(identity), "%" PRIu64
                " inputs, fingerprint %016" PRIx64, previous.input_count,
                previous.fingerprint);
            logMsg(BP_INFO_LOG "Previous airport cache manifest: format %u, "
                "%s", previous.version, identity);
        }
        if (result != AIRPORT_CACHE_MATCHED &&
            !airport_cache_manifest_invalidate(cachedir)) {
            logMsg(BP_ERROR_LOG "Unable to invalidate the stale "
                "BetterPushback airport cache");
            goto out;
        }
    }

    airportdb = safe_calloc(1, sizeof(*airportdb));
    airportdb_create(airportdb, airport_root, cachedir);
    start = nanoclock();
    success = recreate_cache(airportdb);
    logMsg(BP_INFO_LOG "Airport database library initialization %s (%.1f ms)",
        success ? "succeeded" : "failed", (nanoclock() - start) / 1000000.0);
    if (!success || !have_scenery_manifest)
        goto out;

    start = nanoclock();
    bool stable = airport_cache_manifest_compute(airport_root, &scenery_after) &&
        scenery_after.fingerprint == scenery_before.fingerprint &&
        scenery_after.input_count == scenery_before.input_count;
    double post_ms = (nanoclock() - start) / 1000000.0;
    const char *publication = "unchanged";
    start = nanoclock();
    if (!stable) {
        publication = "skipped";
        logMsg(BP_WARN_LOG "Airport scenery changed or could not be inspected "
            "during cache initialization; it will be validated again at the "
            "next simulator start");
    } else if (!airport_cache_manifest_matches(cachedir, &scenery_after)) {
        if (airport_cache_manifest_write(cachedir, &scenery_after)) {
            publication = "written";
        } else {
            publication = "failed";
            logMsg(BP_WARN_LOG "Unable to save the airport scenery cache "
                "manifest; it will be rebuilt at the next simulator start");
        }
    }
    logMsg(BP_INFO_LOG "Airport cache post-check %.1f ms; manifest %s (%.1f ms)",
        post_ms, publication, (nanoclock() - start) / 1000000.0);

out:
    free(cachedir);
    free(airport_root);
    return (success);
}
