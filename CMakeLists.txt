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
    add_library(pcm_arm OBJECT core/pcm.c core/cadence.c)
    target_compile_options(pcm_arm PRIVATE -Os -ffreestanding -fstack-usage)
    set(linker ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/ram.ld)
    add_executable(koza.elf platform/cortex-m4/start.S app/main.c ${common}
        platform/cortex-m4/timer.c boards/kz-t1/io.c)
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
    set(call_script ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/interactive.ld)
    add_executable(interactive.elf app/interactive.c ${common} boards/kz-t1/io.c boards/kz-t1/pads.c)
    target_include_directories(interactive.elf PRIVATE boards/kz-t1 platform/bes3005)
    target_compile_options(interactive.elf PRIVATE -Os -ffreestanding -fstack-usage -ffunction-sections)
    target_link_options(interactive.elf PRIVATE -nostdlib -T${call_script} -Wl,--gc-sections,--fatal-warnings)
    set_property(TARGET interactive.elf PROPERTY LINK_DEPENDS ${call_script})
    add_custom_command(OUTPUT interactive.bin
        COMMAND ${CMAKE_OBJCOPY} -O binary -j .text $<TARGET_FILE:interactive.elf> interactive.bin
        DEPENDS interactive.elf VERBATIM)
    add_custom_target(interactive_bytes ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/interactive.bin)
    set(irq_script ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/irq.ld)
    add_executable(irq.elf platform/cortex-m4/irq_call.S platform/bes3005/irq_window.c
        platform/cortex-m4/timer.c)
    target_include_directories(irq.elf PRIVATE platform/bes3005 platform/cortex-m4)
    target_compile_definitions(irq.elf PRIVATE KOZA_SYSTICK_HZ=80000000u)
    target_compile_options(irq.elf PRIVATE -Os -ffreestanding -fstack-usage -ffunction-sections)
    target_link_options(irq.elf PRIVATE -nostdlib -T${irq_script} -Wl,--gc-sections,--fatal-warnings,-Map=irq.map)
    set_property(TARGET irq.elf PROPERTY LINK_DEPENDS ${irq_script})
    add_custom_command(OUTPUT irq.bin
        COMMAND ${CMAKE_OBJCOPY} -O binary -j .text -j .workspace $<TARGET_FILE:irq.elf> irq.bin
        DEPENDS irq.elf VERBATIM)
    add_custom_target(irq_bytes ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/irq.bin)
    set(irq_sim_script ${CMAKE_CURRENT_SOURCE_DIR}/sim/irq.ld)
    add_executable(irq_sim.elf sim/irq.S)
    target_link_options(irq_sim.elf PRIVATE -nostdlib -T${irq_sim_script})
    set_property(TARGET irq_sim.elf PROPERTY LINK_DEPENDS ${irq_sim_script})
    add_dependencies(irq_sim.elf irq_bytes)
    set_property(SOURCE sim/irq.S PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/irq.bin)
    add_executable(wait_sim.elf platform/cortex-m4/start.S sim/wait.c platform/cortex-m4/timer.c)
    target_include_directories(wait_sim.elf PRIVATE platform/cortex-m4)
    target_compile_options(wait_sim.elf PRIVATE -ffreestanding -fno-builtin)
    target_link_options(wait_sim.elf PRIVATE -nostdlib -T${linker})
    set_property(TARGET wait_sim.elf PROPERTY LINK_DEPENDS ${linker})
    add_dependencies(wait_sim.elf probe_bytes)
    find_program(RENODE renode REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME renode COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/sim.py ${RENODE} $<TARGET_FILE:koza.elf>)
    add_test(NAME irq_window COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/irq_sim.py ${RENODE} $<TARGET_FILE:irq_sim.elf>)
    add_test(NAME wait_race COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/wait_sim.py ${RENODE} $<TARGET_FILE:wait_sim.elf>)
    set_tests_properties(renode irq_window wait_race PROPERTIES TIMEOUT 45)
else()
    add_executable(core_test tests/core_test.c ${common} boards/kz-t1/pads.c)
    target_include_directories(core_test PRIVATE boards/kz-t1)
    add_executable(pcm_test tests/pcm_test.c core/pcm.c)
    add_executable(cadence_test tests/cadence_test.c core/pcm.c core/cadence.c)
    foreach(test_target core_test pcm_test cadence_test)
        target_compile_options(${test_target} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=all -fno-omit-frame-pointer -UNDEBUG)
        target_link_options(${test_target} PRIVATE -fsanitize=address,undefined)
    endforeach()
    add_test(NAME core COMMAND core_test)
    add_test(NAME pcm COMMAND pcm_test)
    add_test(NAME cadence COMMAND cadence_test)
endif()
