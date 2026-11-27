# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(gelcoat_matcher)

target_sources(app PRIVATE
  src/main.c
  src/as7343.c
  src/measure.c
  src/protocol.c
  src/transport_usb.c
  src/status_led.c
)

target_sources_ifdef(CONFIG_GELCOAT_BLE app PRIVATE src/transport_ble.c)
