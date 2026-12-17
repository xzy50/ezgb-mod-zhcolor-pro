#!/usr/bin/env bash
# ==============================================================================
#  EZ-Flash Junior 1.06 Chinese Color Custom Kernel Pro (ezgb-mod-zhcolor-pro)
#  One-Click Reproducible Build Script (Requires GBDK-2020 v4.5.0 & Python 3)
# ==============================================================================
set -euo pipefail

cd "$(dirname "$0")"

if [ -n "${GBDK_HOME:-}" ] && [ -x "${GBDK_HOME}/bin/lcc" ]; then
  export GBDK="${GBDK_HOME}"
elif [ -n "${GBDK:-}" ] && [ -x "${GBDK}/bin/lcc" ]; then
  export GBDK="${GBDK}"
elif [ -x "${HOME}/gbdk/bin/lcc" ]; then
  export GBDK="${HOME}/gbdk"
elif [ -x "${HOME}/tools/gbdk/bin/lcc" ]; then
  export GBDK="${HOME}/tools/gbdk"
elif [ -x "/opt/gbdk/bin/lcc" ]; then
  export GBDK="/opt/gbdk"
elif command -v lcc >/dev/null 2>&1; then
  LCC_BIN="$(command -v lcc)"
  export GBDK="$(cd "$(dirname "${LCC_BIN}")/.." && pwd)"
else
  echo "[ERROR] GBDK-2020 v4.5.0 (bin/lcc) not found." >&2
  echo "Please install GBDK-2020 v4.5.0 and set: export GBDK_HOME=/path/to/gbdk" >&2
  exit 1
fi

JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
echo ">>> Using GBDK-2020 at: ${GBDK}"
make clean
make LANG=zh GBDK_HOME="${GBDK}" -j"${JOBS}"
echo ">>> Build succeeded: release/zh/ezgb.dat ($(wc -c < release/zh/ezgb.dat | tr -d ' ') bytes)"
