#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
DRIVER_DIR="${REPO_ROOT}/aic8800_linux_drvier/drivers"

show_bt_state() {
    local label="$1"

    echo
    echo "===== ${label} ====="
    echo "-- AIC USB devices --"
    lsusb | grep -i 'a69c' || echo "no AIC USB device found"

    echo "-- USB topology --"
    lsusb -t

    echo "-- Bluetooth class --"
    if [[ -d /sys/class/bluetooth ]]; then
        ls -la /sys/class/bluetooth
    else
        echo "/sys/class/bluetooth does not exist"
    fi

    echo "-- AIC/Bluetooth modules --"
    lsmod | grep -E '^(aic|bluetooth)' || echo "no matching modules loaded"
}

sudo -v

show_bt_state "CHECKPOINT A: cold-boot state before PCIe WiFi initialization"

echo
echo "===== BUILD: normal CONFIG_USB_BT path ====="
echo "For this baseline, the command-line CFLAGS override disables the current"
echo "DEBUG78 per-object -UCONFIG_USB_BT flag without changing the source tree."

make -C "${DRIVER_DIR}" clean
make -C "${DRIVER_DIR}" CFLAGS_aicwf_pcie.o=-DCONFIG_USB_BT

echo
echo "===== LOAD: normal PCIe WiFi initialization ====="
bash "${SCRIPT_DIR}/run.sh"

show_bt_state "CHECKPOINT B: after PCIe WiFi initialization, before suspend"

echo
echo "Baseline capture complete. DO NOT SUSPEND YET."
echo "Compare the AIC USB PID at CHECKPOINT A and CHECKPOINT B first."
