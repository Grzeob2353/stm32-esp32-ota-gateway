cmake_minimum_required(VERSION 3.16)
project(stm32_gateway_fw C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../common ${CMAKE_CURRENT_BINARY_DIR}/common)

set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/ld/STM32F401CCUx_FLASH.ld)

add_executable(${PROJECT_NAME}.elf
    startup/startup_stm32f401xc.s
    src/system_stm32f401.c
    src/uart1.c
    src/iwdg.c
    src/hcsr04.c
    src/rfid_rc522.c
    src/io_board.c
    src/main.c
)

target_link_libraries(${PROJECT_NAME}.elf PRIVATE gateway_proto)

target_compile_options(${PROJECT_NAME}.elf PRIVATE
    -Wall -Wextra -Werror
    $<$<CONFIG:Debug>:-Og -g3>
    $<$<NOT:$<CONFIG:Debug>>:-Os>
)

target_link_options(${PROJECT_NAME}.elf PRIVATE
    -T${LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.map
    -Wl,--print-memory-usage
)

set_target_properties(${PROJECT_NAME}.elf PROPERTIES
    LINK_DEPENDS ${LINKER_SCRIPT}
)

add_custom_command(TARGET ${PROJECT_NAME}.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${PROJECT_NAME}.elf> ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:${PROJECT_NAME}.elf> ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${PROJECT_NAME}.elf>
    COMMENT "Generating .bin and .hex images for STM32F401CCU6"
)
