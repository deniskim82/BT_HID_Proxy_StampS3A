# BT_HID_Proxy - Bluetooth Keyboard to Native USB HID Proxy
# Target: M5Stamp-S3A (ESP32-S3FN8)

cmake_minimum_required(VERSION 3.16)

# No custom components needed - all code is in main/
# set(EXTRA_COMPONENT_DIRS "components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(bt_hid_proxy)
