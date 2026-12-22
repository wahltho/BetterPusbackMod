/* CDDL-1.0; see the project's LICENSE. */
#ifndef BP_AIRPORT_CACHE_SERVICE_H
#define BP_AIRPORT_CACHE_SERVICE_H

#include "airport_catalog.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bp_airport_cache_service bp_airport_cache_service_t;
typedef enum {
    BP_CACHE_PENDING, BP_CACHE_READY, BP_CACHE_FAILED, BP_CACHE_BUSY,
    BP_CACHE_STOPPED
} bp_airport_cache_state_t;

bp_airport_cache_service_t *bp_airport_cache_start(const char *root,
    const char *plugin_binary, int force);
// READY transfers ownership exactly once via result. Subsequent polls
// return STOPPED with a null result. Never destroy the transferred owner here.
bp_airport_cache_state_t bp_airport_cache_poll(bp_airport_cache_service_t *,
    bp_airport_catalog_t **result);
const char *bp_airport_cache_message(const bp_airport_cache_service_t *);
// Nonblocking epoch retirement: no result can be transferred after cancel.
void bp_airport_cache_cancel(bp_airport_cache_service_t *);
// Poll cancellation/reaping; 1 means process/IPC teardown will not wait
// in destroy. Destroy before starting the replacement epoch.
int bp_airport_cache_retired(bp_airport_cache_service_t *);
// Cancels without leaving code executing in the plugin after destruction.
void bp_airport_cache_destroy(bp_airport_cache_service_t *);

#ifdef __cplusplus
}
#endif
#endif
