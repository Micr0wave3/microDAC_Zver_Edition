cmake_minimum_required(VERSION 3.21)
include($ENV{XMOS_CMAKE_PATH}/xcommon.cmake)
project(app_usb_aud_magsafe_dac)

# Board description (ports, flash, 24 MHz crystal)
set(APP_HW_TARGET magsafe_dac.xn)

# Libraries are fetched into the firmware/ folder on the first configure
set(XMOS_SANDBOX_DIR ${CMAKE_CURRENT_LIST_DIR}/..)
include(${CMAKE_CURRENT_LIST_DIR}/../deps.cmake)

set(APP_INCLUDES src src/core src/extensions)

set(APP_COMPILER_FLAGS ${EXTRA_BUILD_FLAGS}
                       -O3
                       -report
                       -lquadflash
                       -g
                       -Wall
                       -fxscope)

XMOS_REGISTER_APP()
