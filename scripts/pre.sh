# Prepare a minimal environment for AIC8800 suspend/resume testing

# 1. Keep NetworkManager running for wired netconsole, but isolate the AIC WiFi interface
sudo nmcli device disconnect wlp5s0
sudo nmcli device set wlp5s0 managed no

# 2. Make sure NVIDIA modules are gone
sudo modprobe -r nvidia_drm nvidia_uvm nvidia_modeset nvidia

# 3. Verify the AIC WiFi driver is loaded and unwanted modules are absent
lsmod | grep '^aic8800D80_fdrv'
lsmod | grep -E '^(aic_btusb|nvidia)' || true
# expected: aic8800D80_fdrv appears above; aic_btusb/nvidia produce no output
