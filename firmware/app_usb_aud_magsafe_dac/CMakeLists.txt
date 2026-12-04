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

# Firmware 3.2: lib_xua's audio hub with the upsampling hooks; firmware 3.3: its USB MIDI task,
# which carries the control console as SysEx (firmware/patches/README.md). The library is fetched
# above; the two sources are replaced before anything is compiled.
set(XUA_DIR ${XMOS_SANDBOX_DIR}/lib_xua/lib_xua)
file(STRINGS ${XUA_DIR}/lib_build_info.cmake XUA_VERSION_LINE REGEX "LIB_VERSION")
if(NOT XUA_VERSION_LINE MATCHES "5\\.5\\.0")
    message(FATAL_ERROR "firmware/patches/lib_xua_5.5.0 is for lib_xua 5.5.0; found: ${XUA_VERSION_LINE}")
endif()
configure_file(${CMAKE_CURRENT_LIST_DIR}/../patches/lib_xua_5.5.0/src/core/audiohub/xua_audiohub.xc
               ${XUA_DIR}/src/core/audiohub/xua_audiohub.xc COPYONLY)
configure_file(${CMAKE_CURRENT_LIST_DIR}/../patches/lib_xua_5.5.0/src/midi/usb_midi.xc
               ${XUA_DIR}/src/midi/usb_midi.xc COPYONLY)
