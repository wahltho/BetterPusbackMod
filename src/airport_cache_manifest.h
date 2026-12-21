#ifndef _AIRPORT_CACHE_MANIFEST_H_
#define _AIRPORT_CACHE_MANIFEST_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AIRPORT_CACHE_MANIFEST_FILENAME "scenery_inputs_v1"

typedef struct {
    uint64_t fingerprint;
    size_t input_count;
} airport_cache_manifest_t;

typedef enum {
    AIRPORT_CACHE_MATCHED,
    AIRPORT_CACHE_MISSING,
    AIRPORT_CACHE_MALFORMED,
    AIRPORT_CACHE_UNSUPPORTED,
    AIRPORT_CACHE_CHANGED,
    AIRPORT_CACHE_READ_ERROR,
    AIRPORT_CACHE_INSPECTION_FAILED
} airport_cache_check_t;

typedef struct {
    bool available;
    unsigned version;
    uint64_t input_count;
    uint64_t fingerprint;
} airport_cache_previous_t;

/* Caller owns the returned path. POSIX resolution failures retain sdk_path. */
char *airport_cache_resolve_root(const char *sdk_path, int *resolution_error);
bool airport_cache_manifest_compute(const char *xplane_directory,
    airport_cache_manifest_t *manifest);
airport_cache_check_t airport_cache_manifest_check(const char *cache_directory,
    const airport_cache_manifest_t *manifest, airport_cache_previous_t *previous);
const char *airport_cache_check_name(airport_cache_check_t result);
bool airport_cache_manifest_matches(const char *cache_directory,
    const airport_cache_manifest_t *manifest);
bool airport_cache_manifest_write(const char *cache_directory,
    const airport_cache_manifest_t *manifest);
bool airport_cache_manifest_invalidate(const char *cache_directory);

#ifdef __cplusplus
}
#endif

#endif
