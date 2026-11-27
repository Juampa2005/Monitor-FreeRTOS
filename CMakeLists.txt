# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(PICO_BOARD pico CACHE STRING "Tarjeta")

# Ruta del Pico SDK: variable de CMake o de entorno
if (NOT PICO_SDK_PATH)
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
if (NOT PICO_SDK_PATH)
    message(FATAL_ERROR "Define PICO_SDK_PATH (ver README.md)")
endif()
include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

# Ruta del kernel: por defecto, la carpeta FreeRTOS-Kernel dentro del proyecto
if (NOT FREERTOS_KERNEL_PATH)
    set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/FreeRTOS-Kernel)
endif()
include(${FREERTOS_KERNEL_PATH}/portable/ThirdParty/GCC/RP2040/FreeRTOS_Kernel_import.cmake)

project(monitor_freertos C CXX ASM)
pico_sdk_init()
set(FREERTOS_KERNEL_PATH ${CMAKE_CURRENT_LIST_DIR}/FreeRTOS-Kernel)
include(${FREERTOS_KERNEL_PATH}/portable/ThirdParty/GCC/RP2040/FreeRTOS_Kernel_import.cmake)
add_executable(monitor_freertos src/main.c)

target_include_directories(monitor_freertos PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include)

target_link_libraries(monitor_freertos
    pico_stdlib
    FreeRTOS-Kernel-Heap4
)

# Monitor serial por USB CDC
pico_enable_stdio_usb(monitor_freertos 1)
pico_enable_stdio_uart(monitor_freertos 0)

pico_add_extra_outputs(monitor_freertos)
