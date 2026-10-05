# Debug90: individual confirmed WiFi configuration and earlier teardown

Debug89's MM_SET_RESUME_RESTORE_REQ exceeded the PCIe shared message capacity
in debug17-kernel.log. The assertion only logged; copying continued and returned
zero. Bluetooth returned, but WiFi scan results were not demonstrated.

Debug90 retains Debug88 automatic USB 8d84 recovery and Debug87 firmware
uploads. After republishing host IPC buffers with IRQ processing stopped, it
enables message processing while holding rtnl and requires every VIF to be down.
It sends stack-start, optional TX power settings, RF calibration, MM_RESET,
ME_CONFIG and ME_CHAN_CONFIG separately, matching the core fresh-probe order.
Normal interface-up sends MM_START and adds the interface later. Enabled
configuration requests wait for firmware confirmations. Disabled optional power
settings return without a request and are logged as setup results. On an error,
pci_suspending is restored and the worker logs the failing stage.
This stage does not restore an active WiFi connection or every optional vendor
setting. Scan, association and interface-bound traffic remain required evidence.

The request gateway checks the complete transport length (including its eight
extra framing bytes) before queuing or copying. The PCIe copy routine rejects
oversized messages and the bus does not ring the doorbell on failure. Suspended
or down PCIe requests return an error instead of a false success.

Teardown now marks the PCIe device stopping, stops IRQ delivery, drains tasklets,
frees the IRQ, stops the RX replenishment thread and drains/destroys the command
worker before WiFi/IPC memory is freed. The IRQ handler and IRQ tasklet honor the
stopping flag. RX allocation retries honor stop requests. Removal avoids double
IRQ release and command manager destruction.

## Testing withdrawn after kernel panic

Do not run the previous reload/suspend procedure. The first run.sh invocation
panicked while unloading the pre-Debug90 module, before loading the new module.
The screenshot QR code was decoded locally into debug18-panic-qr.log.

The trace contains DEBUG85 teardown, rwnx_aic_deinit, aicwf_pcie_remove, and a
page fault in rwnx_task reading unmapped PCIe MMIO at ffffca6a06e5221c.
There is no Debug90 teardown or new-module initialization in this trace.
A stale IRQ tasklet survived old teardown and accessed the BAR after unmapping.
The exact late scheduling interleaving still requires source investigation.

run.sh now refuses to run setup when the PCIe module is already loaded and
rechecks before insertion. It does not call rmmod. Do not manually work around
that guard. The uploaded debug18-kernel.log starts after reboot and does not
contain the crash; the decoded QR trace supplies the missing evidence.

If the host has already rebooted and is responsive, do not reboot again solely
for diagnostics. Collect read-only module state before planning another load.
The current evidence does not establish disk or operating-system corruption.

## Validation before hardware testing

Source/diff review and whitespace checks only. The execution workspace has no
matching Arch kernel build tree, so module compilation and runtime behavior must
be checked on the host.
