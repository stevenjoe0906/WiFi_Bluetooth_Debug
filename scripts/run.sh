#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
DRIVER_DIR="${REPO_ROOT}/aic8800_linux_drvier/drivers"

# Authenticate sudo once for the complete setup.
sudo -v

bash "${SCRIPT_DIR}/pre.sh"
bash "${SCRIPT_DIR}/kernel.sh"
bash "${SCRIPT_DIR}/netconsole.sh"

sudo modprobe cfg80211

# Do not accidentally test a previously loaded copy of the driver.
if lsmod | grep -q '^aic8800D80_fdrv'; then
    echo "ERROR: aic8800D80_fdrv is already loaded. Refusing to test a potentially stale module." >&2
    exit 1
fi

sudo insmod "${DRIVER_DIR}/aic8800D80_fdrv.ko"

bash "${SCRIPT_DIR}/check.sh"
