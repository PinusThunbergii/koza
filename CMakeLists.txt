cmake_minimum_required(VERSION 3.22)
project(koza LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()
add_compile_options($<$<COMPILE_LANGUAGE:C>:-Wall>
    -Wextra -Werror -Wconversion -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wvla)
include_directories(core)
set(common core/button.c)

if(CMAKE_CROSSCOMPILING)
    enable_language(ASM)
    set(linker ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/ram.ld)
    add_executable(koza.elf platform/cortex-m4/start.S app/main.c ${common}
        platform/cortex-m4/timer.c boards/kz-t1/virtual.c)
    target_include_directories(koza.elf PRIVATE platform/cortex-m4 boards/kz-t1)
    target_compile_options(koza.elf PRIVATE -ffreestanding -fno-builtin -fstack-usage
        -ffunction-sections -fdata-sections)
    target_link_options(koza.elf PRIVATE -nostdlib -T${linker}
        -Wl,-Map=koza.map,--gc-sections,--print-memory-usage,--fatal-warnings)
    set_property(TARGET koza.elf PROPERTY LINK_DEPENDS ${linker})
    # The same callable Thumb bytes are used by the simulator and the lab fixture.
    add_executable(probe.elf app/probe.c)
    target_compile_options(probe.elf PRIVATE -Os -ffreestanding -fno-stack-protector -fstack-usage)
    target_link_options(probe.elf PRIVATE -nostdlib -Wl,-Ttext=0x20006000,-e,koza_probe,-Map=probe.map)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/probe.bin
        COMMAND ${CMAKE_OBJCOPY} -O binary -j .text $<TARGET_FILE:probe.elf> probe.bin
        DEPENDS probe.elf VERBATIM)
    add_custom_target(probe_bytes ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/probe.bin)
    add_dependencies(koza.elf probe_bytes)
    set_property(SOURCE platform/cortex-m4/start.S PROPERTY OBJECT_DEPENDS
        ${CMAKE_CURRENT_BINARY_DIR}/probe.bin)
    find_program(RENODE renode REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME renode COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/sim.py ${RENODE} $<TARGET_FILE:koza.elf>)
    set_tests_properties(renode PROPERTIES TIMEOUT 45)
else()
    add_executable(core_test tests/core_test.c ${common})
    target_compile_options(core_test PRIVATE -fsanitize=address,undefined
        -fno-sanitize-recover=all -fno-omit-frame-pointer -UNDEBUG)
    target_link_options(core_test PRIVATE -fsanitize=address,undefined)
    add_test(NAME core COMMAND core_test)
endif()
