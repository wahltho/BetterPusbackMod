#include "airport_cache_service.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {
struct Result {
    bp_airport_catalog_t *catalog;
    unsigned airports, ramps;
    bool sample;
};
void visitor(const bp_airport_view_t *a, void *user)
{
    auto &r = *static_cast<Result *>(user);
    if (!r.sample)
        assert(!std::strcmp(a->ident, "KAAA"));
    ++r.airports;
    for (uint32_t i = 0; i < a->ramp_count; ++i) {
        bp_ramp_view_t ramp{};
        assert(bp_airport_catalog_get_ramp(r.catalog, a->first_ramp + i, &ramp));
        ++r.ramps;
        if (!r.sample)
            std::puts(ramp.name);
    }
}
}

int main(int argc, char **argv)
{
    assert(argc == 4 || argc == 5);
    const bool sample = argc == 5;
    using Clock = std::chrono::steady_clock;
    auto *service = bp_airport_cache_start(argv[1], argv[2], !std::strcmp(argv[3], "force"));
    assert(service);
    bp_airport_catalog_t *catalog = nullptr;
    const auto deadline = Clock::now() + std::chrono::seconds(sample ? 300 : 30);
    bp_airport_cache_state_t state = BP_CACHE_PENDING;
    long long maximum_us = 0;
    while (state == BP_CACHE_PENDING && Clock::now() < deadline) {
        const auto start = Clock::now();
        state = bp_airport_cache_poll(service, &catalog);
        auto us = std::chrono::duration_cast<std::chrono::microseconds>(
            Clock::now() - start).count();
        if (us > maximum_us) maximum_us = us;
        if (state == BP_CACHE_PENDING)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    std::printf("state %d: %s; max poll %lld us\n", state,
        bp_airport_cache_message(service), maximum_us);
    bp_airport_cache_destroy(service);
    if (state != BP_CACHE_READY || !catalog)
        return 1;
    Result result{catalog, 0, 0, sample};
    assert(bp_airport_catalog_visit_near(catalog, sample ? 47.449 : 40,
        sample ? -122.309 : -100, visitor, &result));
    if (sample) {
        std::printf("KSEA neighbourhood: %u airports, %u ramps\n",
            result.airports, result.ramps);
        assert(result.airports && result.ramps);
    } else {
        assert(result.airports == 1 && result.ramps == 1);
    }
    bp_airport_catalog_destroy(catalog);
}
