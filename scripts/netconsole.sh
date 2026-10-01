#!/usr/bin/env bash
set -e

# Set up netconsole to send kernel messages to a remote host.

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/.env.local"

if [[ -z "${NETCONSOLE_REMOTE_IP:-}" ]]; then
    echo "ERROR: NETCONSOLE_REMOTE_IP is not set." >&2
    exit 1
fi

if [[ -z "${NETCONSOLE_LOCAL_IP:-}" ]]; then
    echo "ERROR: NETCONSOLE_LOCAL_IP is not set." >&2
    exit 1
fi

echo N | sudo tee /sys/module/printk/parameters/console_suspend >/dev/null

sudo modprobe -r netconsole 2>/dev/null || true

sudo modprobe netconsole netconsole="6665@${NETCONSOLE_LOCAL_IP}/enp0s31f6,6666@${NETCONSOLE_REMOTE_IP}/10:7c:61:1a:b2:48"

sudo dmesg -n 8
