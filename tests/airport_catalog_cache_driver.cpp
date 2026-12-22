/* CDDL-1.0; standalone cache transaction driver (no SDK or transport). */
#include "../src/airport_catalog/cache_store.hpp"
#include "../src/airport_catalog/source_io.hpp"
#include <cassert>
#include <iostream>
#include <stdexcept>

namespace bpapt {
bool test_real_parse_apt(FILE *, Airports &, std::string &);
bool test_real_parse_cifp(FILE *, CifpFacts &, std::string &);
#if defined(_WIN32) && defined(BPB_TEST_SOURCE_IO)
namespace cache_detail {
bool test_win_name_probe(const std::string &, Metadata &);
}
#endif
}

namespace {
std::string mode;
unsigned apt_reads = 0, cifp_reads = 0;
bool in_p2 = false;
void pause(const char *point)
{
    std::cout << "PAUSED " << point << std::endl;
    std::string command;
    if (!std::getline(std::cin, command) || command != "continue")
        throw std::runtime_error("test cancelled");
}
void progress(const char *message, void *)
{
    std::string s(message);
    std::cout << "PROGRESS " << s << std::endl;
    if (mode == "p1" && s == "P1: revalidate source plan") pause("P1");
    if (s == "P2: revalidate source plan") {
        in_p2 = true;
        if (mode == "p2") pause("P2");
    }
    if (s == "APT plan validated; discover relevant CIFP sources" &&
        ((mode == "mid-p1" && !in_p2) || (mode == "mid-p2" && in_p2)))
        pause(in_p2 ? "MID-P2" : "MID-P1");
    if (in_p2 && mode == "p2-custom-enum" && s == "CIFP: inspecting custom candidates")
        pause("CUSTOM-CIFP");
    if (in_p2 && mode == "p2-default-enum" && s == "CIFP: inspecting default candidates")
        pause("DEFAULT-CIFP");
}
bool authorize(void *)
{
    if (mode != "before-commit") return mode != "deny-auth";
    std::cout << "PAUSED COMMIT" << std::endl;
    std::string command;
    return std::getline(std::cin, command) && command == "continue";
}
void path_tests()
{
    using namespace bpapt::cache_detail;
    assert(scenery_path("D:/") == "D:/");
    assert(scenery_path("D:\\") == "D:/");
    assert(scenery_path("D:////") == "D:/");
    assert(scenery_path("//?/D:/") == "//?/D:/");
    assert(scenery_path("\\\\?\\D:\\") == "//?/D:/");
    assert(scenery_path("//?/D:/Scenery///") == "//?/D:/Scenery");
    assert(join("D:/", "Earth nav data/apt.dat") == "D:/Earth nav data/apt.dat");
    assert(join("//?/D:/", "Earth nav data/apt.dat") == "//?/D:/Earth nav data/apt.dat");
    assert(windows_path_kind("D:/") == WinPathKind::drive_absolute);
    assert(windows_path_kind("D:") == WinPathKind::drive_relative);
    assert(windows_path_kind("D:Scenery") == WinPathKind::drive_relative);
    assert(windows_path_kind("//?/D:/Scenery") == WinPathKind::extended_drive);
    assert(windows_path_kind("//?/D:") == WinPathKind::unsupported_namespace);
    assert(windows_path_kind("//?/unc/server/share") == WinPathKind::extended_unc);
    assert(windows_path_kind("//server/share") == WinPathKind::unc);
    assert(!windows_legacy_prefix_possible(windows_path_kind("D:/")));
    assert(!windows_legacy_prefix_possible(windows_path_kind("//?/D:/Scenery")));
    assert(!windows_legacy_prefix_possible(windows_path_kind("//?/UNC/server/share")));
    assert(windows_legacy_prefix_possible(windows_path_kind("//server/share")));
    assert(windows_legacy_prefix_possible(windows_path_kind("/Scenery")));
#ifdef _WIN32
    assert(wide_path("D:/") == L"\\\\?\\D:\\");
    assert(wide_path("//?/D:/Scenery") == L"\\\\?\\D:\\Scenery");
    assert(wide_path("//?/unc/server/share/Scenery") ==
        L"\\\\?\\UNC\\server\\share\\Scenery");
#endif
    std::cout << "Windows scenery path classification passed" << std::endl;
}
}

namespace bpapt {
bool parse_apt(FILE *file, Airports &a, std::string &error)
{
    ++apt_reads;
    bool ok = test_real_parse_apt(file, a, error);
    if (mode == "p0" && apt_reads == 1) pause("P0");
    return ok;
}
bool parse_cifp(FILE *file, CifpFacts &f, std::string &error)
{
    ++cifp_reads;
    return test_real_parse_cifp(file, f, error);
}
}

int main(int argc, char **argv)
{
    if (argc == 2 && std::string(argv[1]) == "path-tests") {
        path_tests();
        return 0;
    }
#if defined(_WIN32) && defined(BPB_TEST_SOURCE_IO)
    if (argc == 2 && (std::string(argv[1]) == "metadata-probe" ||
        std::string(argv[1]) == "metadata-probe-denied")) {
        using namespace bpapt::cache_detail;
        std::string path;
        assert(std::getline(std::cin, path));
        try {
            Metadata fast, probed;
            const bool available = test_win_name_probe(path, fast);
            if (std::string(argv[1]) == "metadata-probe-denied") {
                if (available) return 4;
                return probe_file(path, probed) ? 4 : 3;
            }
            if (!probe_file(path, probed)) return 3;
            if (available) assert(fast == probed);
            SourceFile opened(path);
            assert(probed == opened.metadata());
            opened.finish(false);
            std::cout << (available ? "BY_NAME" : "HANDLE_FALLBACK") << std::endl;
            return 0;
        } catch (const std::runtime_error &e) {
            std::cout << "ERROR " << e.what() << std::endl;
            return 2;
        }
    }
#endif
    if (argc != 3) return 99;
    mode = argv[1];
    std::string root, error;
    if (!std::getline(std::cin, root)) return 99;
    auto tx = bpapt::prepare_cache(root, std::string(argv[2]) == "force",
        progress, nullptr, error);
    if (!tx) {
        std::cout << "ERROR " << error << std::endl;
        return 2;
    }
    std::cout << (tx->hit() ? "HIT " : "MISS ") << tx->key() << " "
        << tx->persistent_digest() << " " << apt_reads << " " << cifp_reads << " "
        << tx->image().airports.size() << " " << tx->image().ramps.size() << std::endl;
    for (const auto &a : tx->image().airports) {
        std::cout << "AIRPORT " << a.ident << ":";
        for (uint32_t i = 0; i < a.ramp_count; ++i)
            std::cout << tx->image().ramps[a.first_ramp + i].name << ";";
        std::cout << std::endl;
    }
    if (mode == "cancel") return 0;
    if (mode == "grant") {
        std::cout << "PAUSED GRANT" << std::endl;
        std::string command;
        if (!std::getline(std::cin, command) || command != "continue") return 0;
    }
    if (!tx->publish(mode == "no-auth" ? nullptr : authorize, nullptr, error)) {
        std::cout << "ERROR " << error << std::endl;
        return 3;
    }
    std::cout << "PUBLISHED" << std::endl;
    if (mode == "done") pause("DONE");
    return 0;
}
