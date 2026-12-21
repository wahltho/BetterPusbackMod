#define _GNU_SOURCE

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "airport_cache_manifest.h"

#define TEST_PATH_CAPACITY 4096

static void
path_join(char *destination, const char *root, const char *relative)
{
    int written = snprintf(destination, TEST_PATH_CAPACITY, "%s/%s", root,
        relative);
    assert(written >= 0 && written < TEST_PATH_CAPACITY);
}

static void
make_directory(const char *root, const char *relative)
{
    char path[TEST_PATH_CAPACITY];

    path_join(path, root, relative);
    assert(mkdir(path, 0700) == 0);
}

static void
write_file(const char *root, const char *relative, const char *contents)
{
    char path[TEST_PATH_CAPACITY];
    FILE *file;

    path_join(path, root, relative);
    file = fopen(path, "wb");
    assert(file != NULL);
    assert(fputs(contents, file) >= 0);
    assert(fclose(file) == 0);
}

static void
remove_file(const char *root, const char *relative)
{
    char path[TEST_PATH_CAPACITY];

    path_join(path, root, relative);
    assert(remove(path) == 0);
}

static void
remove_directory(const char *root, const char *relative)
{
    char path[TEST_PATH_CAPACITY];

    path_join(path, root, relative);
    assert(rmdir(path) == 0);
}

int
main(void)
{
    char temporary[] = "/tmp/betterpushback-airport-cache-XXXXXX";
    char cache[TEST_PATH_CAPACITY];
    char version[TEST_PATH_CAPACITY];
    airport_cache_manifest_t original, changed, disabled_change;
    FILE *file;
    char value[16] = {0};

    assert(mkdtemp(temporary) != NULL);
    make_directory(temporary, "Custom Scenery");
    make_directory(temporary, "Custom Scenery/A");
    make_directory(temporary, "Custom Scenery/A/Earth nav data");
    make_directory(temporary, "Custom Scenery/B");
    make_directory(temporary, "Custom Scenery/B/Earth nav data");
    make_directory(temporary, "Global Scenery");
    make_directory(temporary, "Global Scenery/Global Airports");
    make_directory(temporary, "Global Scenery/Global Airports/Earth nav data");
    make_directory(temporary, "cache");
    path_join(cache, temporary, "cache");

    write_file(temporary, "Custom Scenery/scenery_packs.ini",
        "I\n1000 Version\nSCENERY\n\n"
        "SCENERY_PACK Custom Scenery/A/\n"
        "SCENERY_PACK_DISABLED Custom Scenery/B/\n");
    write_file(temporary, "Custom Scenery/A/Earth nav data/apt.dat",
        "A airport data\n");
    write_file(temporary, "Custom Scenery/B/Earth nav data/apt.dat",
        "B airport data\n");
    write_file(temporary,
        "Global Scenery/Global Airports/Earth nav data/apt.dat",
        "global airport data\n");

    assert(airport_cache_manifest_compute(temporary, &original));
    assert(original.input_count == 2);
    airport_cache_previous_t previous = {0};
    assert(airport_cache_manifest_check(cache, &original, &previous) ==
        AIRPORT_CACHE_MISSING && !previous.available);
    assert(airport_cache_manifest_check(cache, NULL, &previous) ==
        AIRPORT_CACHE_INSPECTION_FAILED);
    assert(!airport_cache_manifest_matches(cache, &original));
    assert(airport_cache_manifest_write(cache, &original));
    assert(airport_cache_manifest_matches(cache, &original));
    assert(airport_cache_manifest_check(cache, &original, &previous) ==
        AIRPORT_CACHE_MATCHED && previous.available && previous.version == 1 &&
        previous.fingerprint == original.fingerprint &&
        previous.input_count == original.input_count);

    char alias[TEST_PATH_CAPACITY], alias2[TEST_PATH_CAPACITY];
    path_join(alias, temporary, "alias one");
    path_join(alias2, temporary, "alias two");
    assert(symlink(temporary, alias) == 0);
    assert(symlink(alias, alias2) == 0);
    int error = -1;
    char *real_root = airport_cache_resolve_root(temporary, &error);
    assert(real_root && error == 0);
    char *first_root = airport_cache_resolve_root(alias, &error);
    assert(first_root && error == 0 && strcmp(first_root, real_root) == 0);
    char *second_root = airport_cache_resolve_root(alias2, &error);
    assert(second_root && error == 0 && strcmp(second_root, real_root) == 0);
    assert(airport_cache_manifest_compute(first_root, &original));
    assert(airport_cache_manifest_compute(second_root, &changed));
    assert(original.fingerprint == changed.fingerprint);
    assert(original.input_count == changed.input_count);
    free(first_root);
    free(second_root);
    char *distinct = airport_cache_resolve_root(cache, &error);
    assert(distinct && error == 0 && strcmp(distinct, real_root) != 0);
    free(distinct);
    free(real_root);
    assert(unlink(alias2) == 0 && unlink(alias) == 0);
    char missing[TEST_PATH_CAPACITY];
    path_join(missing, temporary, "missing");
    char *fallback = airport_cache_resolve_root(missing, &error);
    assert(fallback && error != 0 && strcmp(fallback, missing) == 0);
    free(fallback);
    char not_dir[TEST_PATH_CAPACITY];
    path_join(not_dir, temporary, "Custom Scenery/scenery_packs.ini");
    fallback = airport_cache_resolve_root(not_dir, &error);
    assert(fallback && error != 0 && strcmp(fallback, not_dir) == 0);
    free(fallback);
    assert(airport_cache_resolve_root(NULL, &error) == NULL);
    assert(airport_cache_manifest_compute(temporary, &original));
    assert(airport_cache_manifest_write(cache, &original));

    const char *invalid[] = {"", "1 2", "1 -2 0", "1 2 0 extra",
        "1 18446744073709551616 0", "1 2 10000000000000000"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); i++) {
        write_file(temporary, "cache/scenery_inputs_v1", invalid[i]);
        assert(airport_cache_manifest_check(cache, &original, &previous) ==
            AIRPORT_CACHE_MALFORMED && !previous.available);
    }
    write_file(temporary, "cache/scenery_inputs_v1", "2 2 0\n");
    assert(airport_cache_manifest_check(cache, &original, &previous) ==
        AIRPORT_CACHE_UNSUPPORTED && previous.available && previous.version == 2);
    remove_file(temporary, "cache/scenery_inputs_v1");
    make_directory(temporary, "cache/scenery_inputs_v1");
    assert(airport_cache_manifest_check(cache, &original, &previous) ==
        AIRPORT_CACHE_READ_ERROR && !previous.available);
    remove_directory(temporary, "cache/scenery_inputs_v1");
    assert(airport_cache_manifest_write(cache, &original));

    write_file(temporary, "Custom Scenery/B/Earth nav data/apt.dat",
        "disabled B airport data changed\n");
    assert(airport_cache_manifest_compute(temporary, &disabled_change));
    assert(disabled_change.fingerprint == original.fingerprint);
    assert(disabled_change.input_count == original.input_count);

    write_file(temporary, "Custom Scenery/A/Earth nav data/apt.dat",
        "active A airport data changed and grew\n");
    assert(airport_cache_manifest_compute(temporary, &changed));
    assert(changed.fingerprint != original.fingerprint);
    assert(airport_cache_manifest_check(cache, &changed, &previous) ==
        AIRPORT_CACHE_CHANGED && previous.available &&
        previous.fingerprint == original.fingerprint);
    assert(!airport_cache_manifest_matches(cache, &changed));
    assert(airport_cache_manifest_write(cache, &changed));
    assert(airport_cache_manifest_matches(cache, &changed));

    write_file(temporary, "Custom Scenery/scenery_packs.ini",
        "I\n1000 Version\nSCENERY\n\n"
        "SCENERY_PACK Custom Scenery/B/\n"
        "SCENERY_PACK Custom Scenery/A/\n");
    assert(airport_cache_manifest_compute(temporary, &original));
    assert(original.input_count == 3);
    assert(original.fingerprint != changed.fingerprint);

    write_file(temporary, "cache/version", "21");
    assert(airport_cache_manifest_invalidate(cache));
    path_join(version, temporary, "cache/version");
    file = fopen(version, "rb");
    assert(file != NULL);
    assert(fgets(value, sizeof(value), file) != NULL);
    assert(fclose(file) == 0);
    assert(strcmp(value, "-1\n") == 0);

    remove_file(temporary, "cache/version");
    remove_file(temporary, "cache/scenery_inputs_v1");
    remove_file(temporary, "Custom Scenery/scenery_packs.ini");
    remove_file(temporary, "Custom Scenery/A/Earth nav data/apt.dat");
    remove_file(temporary, "Custom Scenery/B/Earth nav data/apt.dat");
    remove_file(temporary,
        "Global Scenery/Global Airports/Earth nav data/apt.dat");
    remove_directory(temporary, "cache");
    remove_directory(temporary, "Custom Scenery/A/Earth nav data");
    remove_directory(temporary, "Custom Scenery/A");
    remove_directory(temporary, "Custom Scenery/B/Earth nav data");
    remove_directory(temporary, "Custom Scenery/B");
    remove_directory(temporary, "Custom Scenery");
    remove_directory(temporary, "Global Scenery/Global Airports/Earth nav data");
    remove_directory(temporary, "Global Scenery/Global Airports");
    remove_directory(temporary, "Global Scenery");
    assert(rmdir(temporary) == 0);

    puts("airport cache manifest tests passed");
    return 0;
}
