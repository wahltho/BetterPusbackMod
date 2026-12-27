#!/bin/bash
set -eu
exec python3 -B "$(dirname "$0")/tools/install_xplane.py" "$@"
