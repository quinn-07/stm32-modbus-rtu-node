cmake_minimum_required(VERSION 3.18)
project(SensorNode LANGUAGES C ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(hal Drivers/STM32F1xx_HAL_Driver)
set(device Drivers/CMSIS/Device/ST/STM32F1xx)
file(GLOB hal_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${hal}/Src/*.c")
add_executable(SensorNode
    Core/Src/main.c Core/Src/stm32f1xx_hal_msp.c Core/Src/stm32f1xx_it.c
    Core/Src/system_stm32f1xx.c gcc/startup_stm32f103xb.s gcc/runtime.c
    App/node.c App/modbus.c App/transport.c App/dht11.c App/dht_decode.c App/oled.c
    ${hal_sources})
set_target_properties(SensorNode PROPERTIES SUFFIX ".elf")
target_include_directories(SensorNode PRIVATE App Core/Inc ${hal}/Inc ${hal}/Inc/Legacy
    ${device}/Include Drivers/CMSIS/Include)
target_compile_definitions(SensorNode PRIVATE USE_HAL_DRIVER STM32F103xB)
target_compile_options(SensorNode PRIVATE -mcpu=cortex-m3 -mthumb -Os -g3
    -ffunction-sections -fdata-sections -Wall -Wextra)
set(linker "${CMAKE_CURRENT_SOURCE_DIR}/gcc/STM32F103C8.ld")
set_property(TARGET SensorNode APPEND PROPERTY LINK_DEPENDS "${linker}")
target_link_options(SensorNode PRIVATE -mcpu=cortex-m3 -mthumb -T${linker}
    -nostartfiles --specs=nano.specs --specs=nosys.specs
    -Wl,--gc-sections,-Map=SensorNode.map,--print-memory-usage)
add_custom_command(TARGET SensorNode POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:SensorNode> SensorNode.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:SensorNode> SensorNode.bin
    VERBATIM)
