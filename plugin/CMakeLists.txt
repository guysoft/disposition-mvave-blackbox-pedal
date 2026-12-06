# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.15)
project(disposition_plugin C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DPF_PATH)
    set(DPF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../artifacts/dpf")
endif()
if(NOT EXISTS "${DPF_PATH}/distrho/DistrhoPlugin.hpp")
    message(FATAL_ERROR "DPF not found at ${DPF_PATH}; run tools/fetch_dpf.sh")
endif()

include_directories("${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/..")

add_subdirectory("${DPF_PATH}" "${CMAKE_BINARY_DIR}/dpf")

dpf_add_plugin(Disposition
    TARGETS lv2 vst3 clap
    FILES_DSP
        DispositionPlugin.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/dsp/realtime.c
    FILES_UI
        DispositionUI.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/pedal/controls.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/dsp/realtime.c)
