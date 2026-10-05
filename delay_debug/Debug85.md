# Debug85: reset only after USB returns to 8d84

Debug84-B recovered Bluetooth after a full PCIe driver reload. Debug85 isolates
the skipped firmware reset: keep the Debug84 firmware-only resume, wait until
USB is at a69c:8d84 with no bound driver, then execute only the existing
pcie_reset_firmware() sequence through a root-only, write-only sysfs attribute.
No firmware re-upload, driver reload, or WiFi recovery occurs at the trigger.

The trigger is armed only at PM completion following a successful firmware-only
resume. It accepts exactly `1`, consumes one attempt per resume, and is disarmed
before another suspend begins. It supports normal testmode=0, D80, one BAR only.
The sysfs entry is removed/drained before WiFi state is freed.

## Build and load

Start from a fresh boot to avoid carrying the Debug84-B teardown warning state
into this experiment. Update the dev checkout, build against the running kernel,
then use the existing scripts/run.sh to load the new module and prepare capture.

```bash
cd ~/dev/WiFi_Bluetooth_Debug
git pull --ff-only origin dev
cd aic8800_linux_drvier/drivers
make clean
make -j"$(nproc)" KDIR="/usr/lib/modules/$(uname -r)/build"
cd ../../scripts
./run.sh
```

Before suspending, verify Bluetooth is at 8d85 and a controller is listed.

```bash
lsusb | grep -i a69c
lsusb -t
bluetoothctl list
sudo systemctl suspend
```

## After waking

Verify USB has settled at 8d84 with Driver=[none] and the journal contains
`AICPM DEBUG85: manual reset armed`. Do not unload/reload either driver.
If this baseline differs, capture the log and stop this test.

```bash
lsusb | grep -i a69c
lsusb -t
sudo journalctl -k -b --no-pager | grep 'AICPM DEBUG85'
```

Trigger once, then wait about three seconds for USB enumeration:

```bash
printf '1\n' | sudo tee /sys/bus/pci/devices/0000:05:00.0/debug85_reset >/dev/null
```

Capture the result:

```bash
lsusb | grep -i a69c
lsusb -t
bluetoothctl list
sudo journalctl -k -b --no-pager > ~/dev/WiFi_Bluetooth_Debug/delay_debug/debug85-kernel.log
```

Look for manual reset ENTER/EXIT, USB disconnect/re-enumeration, 8d85,
aic_btusb binding, and a Bluetooth controller. `ret=0` reports the reset helper
returned; it does not confirm firmware started. USB/controller results determine
the outcome. WiFi remains deliberately unrecovered in this test.

If reset restores Bluetooth, that supports delaying the firmware start/reset
until after USB resume. If it does not, full probe performs another necessary
operation; do not infer that reset alone is sufficient from Debug84-B.

## IRQ teardown change

In rwnx_platform_off(), disable_irq() now stops the scheduling source before
tasklet_kill() drains both tasklets. This runs while rwnx_hw is alive, after the
normal firmware-dependent shutdown requests. The additional disable depth keeps
the IRQ stopped even if an in-flight tasklet balances its own disable_irq_nosync().
Later PCI removal frees the IRQ and MSI resources. This targets the Debug84-B
enable_irq()/pci_disable_msi() warning race; hardware verification remains needed.

Run any unload/reload verification separately, after recording Debug85's result,
so it cannot affect the reset-only experiment.

## Validation

Source diff reviewed and git diff --check passed. This authoring environment has
no kernel build headers or AIC8800 hardware. Compilation, suspend/resume, and IRQ
teardown verification must run on the Arch host.
