#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <acfutils/airportdb.h>
#include <acfutils/crc64.h>
#include <acfutils/helpers.h>
#include <acfutils/log.h>
#include <acfutils/safe_alloc.h>
#include <acfutils/time.h>
#include "airport_cache_manifest.h"

#define BP_INFO_LOG ""
#define BP_WARN_LOG ""
#define BP_ERROR_LOG ""
static const char *bp_xpdir;
static airportdb_t *airportdb;

#include "airport_cache_init.inc"

static void test_log(const char *text) { fputs(text, stdout); }

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    bp_xpdir = argv[1];
    log_init(test_log, "Airport cache test");
    crc64_init();
    bool_t initialized = init_airport_database();
    if (argc == 3) {
        assert(!initialized);
        if (airportdb != NULL) {
            airportdb_destroy(airportdb);
            free(airportdb);
        }
        log_fini();
        return 0;
    }
    assert(initialized);
    geo_pos2_t position = GEO_POS2(40.0, -100.0);
    load_nearest_airport_tiles(airportdb, position);
    list_t *airports = find_nearest_airports(airportdb, position);
    bool found = false;
    for (airport_t *airport = list_head(airports); airport != NULL;
        airport = list_next(airports, airport)) {
        if (strcmp(airport->icao, "KZZZ") != 0)
            continue;
        for (ramp_start_t *ramp = avl_first(&airport->ramp_starts); ramp != NULL;
            ramp = AVL_NEXT(&airport->ramp_starts, ramp)) {
            if (strcmp(ramp->name, "Test Gate") == 0)
                found = true;
        }
    }
    assert(found);
    free_nearest_airport_list(airports);
    airportdb_destroy(airportdb);
    free(airportdb);
    log_fini();
    return 0;
}
