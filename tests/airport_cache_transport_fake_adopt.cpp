/* CDDL-1.0; see the project's LICENSE. */
#include "airport_catalog/catalog_owner.hpp"
#include <cassert>
#include <algorithm>

struct bp_airport_catalog { bpapt::QueryImage image; };
size_t fake_adopt_steps = 0, fake_releases = 0, fake_live_catalogs = 0;

namespace bpapt {
struct CatalogAdopter::State {
    std::unique_ptr<bp_airport_catalog> catalog;
    size_t visited = 0;
    bool ready = false;
    ~State() { if (catalog) --fake_live_catalogs; }
};
CatalogAdopter::CatalogAdopter(QueryImage &&image) : state_(new State) {
    state_->catalog.reset(new bp_airport_catalog{std::move(image)});
    ++fake_live_catalogs;
}
CatalogAdopter::~CatalogAdopter() = default;
AdoptResult CatalogAdopter::step(size_t max_records, std::string &error) {
    assert(max_records > 0 && max_records <= 256);
    ++fake_adopt_steps;
    const auto &image = state_->catalog->image;
    if (!image.airports.empty() && image.airports[0].elev_ft == 999) {
        error = "injected adoption failure"; return AdoptResult::Failed;
    }
    size_t count = image.airports.size()+image.ramps.size();
    state_->visited += std::min(max_records, count-state_->visited);
    state_->ready = state_->visited == count;
    return state_->ready ? AdoptResult::Ready : AdoptResult::More;
}
bp_airport_catalog_t *CatalogAdopter::release() {
    assert(state_->ready);
    ++fake_releases;
    return state_->catalog.release();
}
bp_airport_catalog_t *adopt_image(QueryImage &&image, std::string &error) {
    CatalogAdopter adopter(std::move(image));
    for (;;) {
        auto result = adopter.step(256, error);
        if (result == AdoptResult::Ready) return adopter.release();
        if (result == AdoptResult::Failed) return nullptr;
    }
}
}

extern "C" void bp_airport_catalog_destroy(bp_airport_catalog_t *catalog) {
    if (catalog) { --fake_live_catalogs; delete catalog; }
}
