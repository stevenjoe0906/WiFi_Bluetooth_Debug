#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
DRIVER_DIR="${REPO_ROOT}/aic8800_linux_drvier/drivers"

# Authenticate sudo once for the complete setup.
sudo -v

# bash "${SCRIPT_DIR}/pre.sh"
bash "${SCRIPT_DIR}/kernel.sh"
bash "${SCRIPT_DIR}/netconsole.sh"

# Always test the exact locally built module.
if lsmod | grep -q '^aic8800D80_fdrv'; then
    sudo modprobe -r aic8800D80_fdrv
fi

sudo modprobe cfg80211
sudo insmod "${DRIVER_DIR}/aic8800D80_fdrv.ko"

# Keep NetworkManager running for wired netconsole, but isolate the AIC WiFi interface.
sudo nmcli device disconnect wlp5s0 >/dev/null 2>&1 || true
sudo nmcli device set wlp5s0 managed no

bash "${SCRIPT_DIR}/check.sh"
