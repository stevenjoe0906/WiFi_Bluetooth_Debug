# Remove NVIDIA and Bluetooth AIC drivers before running the script

# 1. Stop NetworkManager
sudo systemctl stop NetworkManager
systemctl is-active NetworkManager
# expected: inactive

# 2. Make sure NVIDIA modules are gone
sudo modprobe -r nvidia_drm nvidia_uvm nvidia_modeset nvidia

# 3. Make sure Bluetooth AIC driver isn't loaded
lsmod | grep -E '^(aic8800D80_fdrv|aic_btusb|nvidia)'
# expected: no output
