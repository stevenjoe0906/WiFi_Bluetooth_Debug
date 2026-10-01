#!/usr/bin/env bash
set -e

# Prepare a minimal environment for AIC8800 suspend/resume testing.

# Remove NVIDIA modules.
sudo modprobe -r nvidia_drm nvidia_uvm nvidia_modeset nvidia
