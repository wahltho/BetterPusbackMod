# The numeric prefix identifies the reviewed upstream release, not full parity.
# Keep the fork revision visible without relying on the nearest ancestor tag.
file(READ "${CMAKE_CURRENT_LIST_DIR}/../VERSION" BP_PLUGIN_VERSION)
string(STRIP "${BP_PLUGIN_VERSION}" BP_PLUGIN_VERSION)
if(NOT BP_PLUGIN_VERSION MATCHES
    "^(v[0-9]+\\.[0-9]+(\\.[0-9]+)?)-wahltho\\.[1-9][0-9]*$")
    message(FATAL_ERROR "Invalid fork VERSION: ${BP_PLUGIN_VERSION}")
endif()
set(BP_UPSTREAM_VERSION "${CMAKE_MATCH_1}")
