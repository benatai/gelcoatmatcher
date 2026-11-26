#!/usr/bin/env bash
set -euo pipefail

cd /workspace

if [ ! -d .west ]; then
  west init -l app
fi

west update --narrow -o=--depth=1
west zephyr-export
pip install --no-cache-dir -r zephyr/scripts/requirements.txt

# Espressif binary blobs (Wi-Fi / BLE PHY libraries)
west blobs fetch hal_espressif
