#!/usr/bin/env bash
set -e

# Prepare a minimal environment for AIC8800 suspend/resume testing.

# Keep NetworkManager running for wired netconsole, but isolate the AIC WiFi interface.
sudo nmcli device disconnect wlp5s0 >/dev/null
sudo nmcli device set wlp5s0 managed no

# Remove NVIDIA modules.
sudo modprobe -r nvidia_drm nvidia_uvm nvidia_modeset nvidia
