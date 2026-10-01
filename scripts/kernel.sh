#!/usr/bin/env bash
set -e

# Set kernel parameters for debugging suspend/resume issues.

echo none | sudo tee /sys/power/pm_test >/dev/null
echo 1 | sudo tee /sys/power/pm_debug_messages >/dev/null
echo 1 | sudo tee /sys/power/pm_print_times >/dev/null
echo 1 | sudo tee /proc/sys/kernel/sysrq >/dev/null
