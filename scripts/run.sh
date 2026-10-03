#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
DRIVER_DIR="${REPO_ROOT}/aic8800_linux_drvier/drivers"

# Authenticate sudo once for the complete setup.
sudo -v

# If an older debug build is already loaded, stop its console spam before the
# source cleanup/rebuild below.
if lsmod | grep -q '^aic8800D80_fdrv'; then
    sudo modprobe -r aic8800D80_fdrv
fi

# Remove the two temporary high-frequency traces before Debug53. They are useful
# for IRQ debugging, but with ignore_loglevel enabled they continuously flood the
# physical TTY. Keep all AICPM suspend/resume markers unchanged.
python3 - "${DRIVER_DIR}" <<'PY'
from pathlib import Path
import sys

driver_dir = Path(sys.argv[1])

edits = {
    driver_dir / "aicwf_pcie.c": '''    pr_info_ratelimited("AICIRQ: irq=%d suspending=%d disabled=%d\\n",
        irq,
        pciedev->rwnx_hw ? pciedev->rwnx_hw->pci_suspending : -1,
        pciedev->rwnx_hw ? pciedev->rwnx_hw->is_irq_disable : -1);

''',
    driver_dir / "rwnx_irqs.c": '''    pr_info_ratelimited(
        "AICTASK: enter suspending=%d irq_disabled=%d\\n",
        rwnx_hw->pci_suspending,
        rwnx_hw->is_irq_disable);

''',
}

changed = False
for path, block in edits.items():
    text = path.read_text()
    if block in text:
        path.write_text(text.replace(block, "", 1))
        changed = True

# Rebuild only when this run actually removed the noisy instrumentation.
if changed:
    (driver_dir / ".debug53-needs-rebuild").touch()
PY

if [[ -f "${DRIVER_DIR}/.debug53-needs-rebuild" ]]; then
    make -C "${DRIVER_DIR}" clean
    make -C "${DRIVER_DIR}"
    rm -f "${DRIVER_DIR}/.debug53-needs-rebuild"
fi

bash "${SCRIPT_DIR}/pre.sh"
bash "${SCRIPT_DIR}/kernel.sh"
bash "${SCRIPT_DIR}/netconsole.sh"

# Always test the exact locally built module.
sudo modprobe cfg80211
sudo insmod "${DRIVER_DIR}/aic8800D80_fdrv.ko"

# Keep NetworkManager running for wired netconsole, but isolate the AIC WiFi interface.
sudo nmcli device disconnect wlp5s0 >/dev/null
sudo nmcli device set wlp5s0 managed no

bash "${SCRIPT_DIR}/check.sh"
