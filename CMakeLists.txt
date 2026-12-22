# Firmware (default):  cmake -B build && cmake --build build
#   build/koza_flash.bin and build/switch.bin  for flash (koza_flash.py on the bench)
#   build/koza_ram.bin                         RAM image for the bench, nothing written to flash
#   build/koza.elf, koza_ram.elf, switch.elf   the same with symbols
# Host tests and the bench client:  cmake -B build/host -DKOZA_TESTS=ON
#   cmake --build build/host && ctest --test-dir build/host
cmake_minimum_required(VERSION 3.22)
option(KOZA_TESTS "Build the host tests and the bench client instead of the firmware" OFF)
if(NOT KOZA_TESTS AND NOT CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/arm.cmake)
endif()
project(koza LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_compile_options(-Wall -Wextra -Werror -Wconversion -Wshadow -Wstrict-prototypes
    -Wmissing-prototypes -Wvla)
include_directories(core)
include(cmake/tinyusb.cmake)
koza_tinyusb(tinyusb_dir)
set(tusb ${tinyusb_dir}/src)
set(dwc2 ${tusb}/portable/synopsys/dwc2)
set(usb platform/bes3005/usb)
# The USB modes of the firmware (tusb_config.h).
set(usb_modes KOZA_BES3005 KOZA_USB_ENUM KOZA_USB_TONE KOZA_USB_DUPLEX KOZA_USB_HEADSET)

if(KOZA_TESTS)
    enable_testing()
    set(common core/button.c)
    add_executable(core_test tests/core_test.c ${common} boards/kz-t1/pads.c)
    target_include_directories(core_test PRIVATE boards/kz-t1)
    add_executable(volume_test tests/volume_test.c core/volume.c)
    add_executable(mic_pcm_test tests/mic_pcm_test.c)
    add_executable(flash_image_test tests/flash_image_test.c core/flash_image.c)
    add_executable(flash_area_test tests/flash_area_test.c)
    target_include_directories(flash_area_test PRIVATE platform/bes3005)
    add_executable(settings_test tests/settings_test.c core/settings.c core/flash_image.c)
    add_executable(mic_key_test tests/mic_key_test.c core/mic_key.c)
    add_executable(sidetone_guard_test tests/sidetone_guard_test.c core/sidetone_guard.c)
    add_executable(noise_gate_test tests/noise_gate_test.c core/noise_gate.c)
    target_link_libraries(noise_gate_test PRIVATE m)
    add_executable(rfft_test tests/rfft_test.c core/rfft.c)
    target_link_libraries(rfft_test PRIVATE m)
    add_executable(spectral_ns_test tests/spectral_ns_test.c core/spectral_ns.c core/rfft.c)
    target_link_libraries(spectral_ns_test PRIVATE m)
    target_link_libraries(mic_key_test PRIVATE m)
    add_executable(mic_filter_test tests/mic_filter_test.c core/mic_filter.c)
    target_link_libraries(mic_filter_test PRIVATE m)
    add_executable(equalizer_test tests/equalizer_test.c core/equalizer.c core/button.c core/gesture.c)
    add_executable(tx_rate_test tests/tx_rate_test.c)
    add_executable(calibration_check tools/calibration_check.c boards/kz-t1/calibration.c)
    add_executable(calibration_test tests/calibration_test.c boards/kz-t1/calibration.c)
    target_include_directories(calibration_check PRIVATE boards/kz-t1)
    target_include_directories(calibration_test PRIVATE boards/kz-t1)
    foreach(test_target
        equalizer_test core_test volume_test mic_pcm_test mic_filter_test flash_image_test flash_area_test settings_test mic_key_test sidetone_guard_test noise_gate_test rfft_test spectral_ns_test
        tx_rate_test calibration_test)
        target_compile_options(${test_target} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=all -fno-omit-frame-pointer -UNDEBUG)
        target_link_options(${test_target} PRIVATE -fsanitize=address,undefined)
    endforeach()
    add_test(NAME core COMMAND core_test)
    add_test(NAME volume COMMAND volume_test)
    add_test(NAME mic_pcm COMMAND mic_pcm_test)
    add_test(NAME mic_filter COMMAND mic_filter_test)
    add_test(NAME flash_image COMMAND flash_image_test)
    add_test(NAME flash_area COMMAND flash_area_test)
    add_test(NAME settings COMMAND settings_test)
    add_test(NAME mic_key COMMAND mic_key_test)
    add_test(NAME sidetone_guard COMMAND sidetone_guard_test)
    add_test(NAME noise_gate COMMAND noise_gate_test)
    add_test(NAME rfft COMMAND rfft_test)
    add_test(NAME spectral_ns COMMAND spectral_ns_test)
    add_test(NAME equalizer COMMAND equalizer_test)
    add_test(NAME tx_rate COMMAND tx_rate_test)
    add_test(NAME calibration COMMAND calibration_test)

    # The capture path on the host: the product's mode, and with 40 ms blocks.
    function(capture_test name source)
        add_executable(${name} ${source} ${usb}/capture_pcm.c ${usb}/capture_stats.c core/noise_gate.c)
        target_include_directories(${name} PRIVATE ${usb})
        target_compile_definitions(${name} PRIVATE KOZA_USB_CAPTURE_STATS ${ARGN})
        target_link_libraries(${name} PRIVATE m)
        target_compile_options(${name} PRIVATE -Wno-conversion) # the tests mix floating point and enums
        list(APPEND sanitized ${name})
        set(sanitized ${sanitized} PARENT_SCOPE)
        add_test(NAME ${name} COMMAND ${name})
    endfunction()
    set(sanitized)
    capture_test(capture_pcm_test tests/usb/capture_pcm_test.c KOZA_CAPTURE_MS=40)
    capture_test(capture_hw_test tests/usb/capture_hw_test.c KOZA_USB_CAPTURE_HW_RATE)
    capture_test(capture_hw40_test tests/usb/capture_hw_test.c KOZA_USB_CAPTURE_HW_RATE KOZA_CAPTURE_MS=40)
    add_executable(capture_stats_test tests/usb/capture_stats_test.c ${usb}/capture_stats.c)
    target_include_directories(capture_stats_test PRIVATE ${usb})
    add_test(NAME capture_stats COMMAND capture_stats_test)
    # The DWC2 driver's controller profile against a register fixture.
    add_executable(dwc2_test tests/usb/dwc2_test.c)
    set_target_properties(dwc2_test PROPERTIES C_EXTENSIONS ON)
    target_include_directories(dwc2_test PRIVATE ${usb} ${tusb} ${dwc2})
    target_compile_definitions(dwc2_test PRIVATE ${usb_modes} KOZA_USB_HOST_TEST)
    # Only the profile is linked; the driver's hooks stay unresolved.
    target_compile_options(dwc2_test PRIVATE -w -ffunction-sections -fdata-sections)
    target_link_options(dwc2_test PRIVATE -Wl,--gc-sections)
    add_test(NAME dwc2 COMMAND dwc2_test)
    foreach(test_target ${sanitized} capture_stats_test dwc2_test)
        target_compile_options(${test_target} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=all -fno-omit-frame-pointer -UNDEBUG)
        target_link_options(${test_target} PRIVATE -fsanitize=address,undefined)
    endforeach()
    # The bench client: plays and records on the Koza ALSA card.
    add_executable(headset_check tools/headset_check.c)
    target_link_libraries(headset_check PRIVATE asound m)
    target_compile_options(headset_check PRIVATE -Wno-conversion)
    add_test(NAME headset_check COMMAND headset_check --self-test)
    return()
endif()

# TinyUSB; its own warnings stay out of -Werror.
set(tusb_sources ${tusb}/tusb.c ${tusb}/device/usbd.c ${tusb}/common/tusb_fifo.c
    ${tusb}/class/audio/audio_device.c ${tusb}/class/hid/hid_device.c ${dwc2}/dwc2_common.c
    ${dwc2}/dcd_dwc2.c)
set_source_files_properties(${tusb_sources} PROPERTIES COMPILE_OPTIONS "-w")

# The spectral suppression runs on the FPU (FPv4-SP, docs/hardware.md);
# softfp keeps the soft-float calling convention of the rest.
set_source_files_properties(core/spectral_ns.c core/rfft.c PROPERTIES COMPILE_OPTIONS
    "-mfloat-abi=softfp;-mfpu=fpv4-sp-d16;-O2")

# The linker scripts take their addresses from platform/bes3005/memory_map.h.
function(linker_script name source)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/${name}.ld)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_C_COMPILER} -E -P -x c -I${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005
            ${CMAKE_CURRENT_SOURCE_DIR}/${source} -o ${out}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${source}
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/memory_map.h VERBATIM)
    add_custom_target(${name}_ld DEPENDS ${out})
endfunction()
linker_script(headset ${usb}/headset.lds)
linker_script(switch platform/bes3005/boot/switch.lds)

# An ELF and its raw .bin, built by default.
function(firmware name script)
    target_link_options(${name}.elf PRIVATE -nostdlib -T${CMAKE_CURRENT_BINARY_DIR}/${script}.ld
        -Wl,--gc-sections)
    set_property(TARGET ${name}.elf PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${script}.ld)
    add_dependencies(${name}.elf ${script}_ld)
    add_custom_command(OUTPUT ${name}.bin
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}.elf> ${name}.bin
        DEPENDS ${name}.elf VERBATIM)
    add_custom_target(${name}_bin ALL DEPENDS ${name}.bin)
endfunction()

# koza-headset. koza: started from flash by the switch, with stored
# settings. koza_ram: loaded into RAM by the bench; it never writes flash.
function(koza_image name)
    add_executable(${name}.elf app/main.c app/standalone.c app/loader_entry.c ${usb}/headset.c ${usb}/port.c
        ${usb}/duplex.c ${usb}/capture_pcm.c ${usb}/speaker.c ${usb}/audio_clock.c ${usb}/update.c
        core/volume.c core/button.c core/gesture.c core/equalizer.c core/mic_filter.c
        core/settings.c core/flash_image.c core/mic_key.c core/sidetone_guard.c core/noise_gate.c
        core/spectral_ns.c core/rfft.c platform/bes3005/flash.c
        boards/kz-t1/pads.c boards/kz-t1/io.c boards/kz-t1/analog.c boards/kz-t1/dre.c
        boards/kz-t1/calibration.c platform/bes3005/engine.c platform/bes3005/ispi.c
        ${tusb_sources})
    set_target_properties(${name}.elf PROPERTIES C_EXTENSIONS ON)
    target_include_directories(${name}.elf PRIVATE ${usb} ${tusb} ${dwc2} core boards/kz-t1)
    target_compile_definitions(${name}.elf PRIVATE ${usb_modes} KOZA_USB_CAPTURE
        KOZA_USB_CAPTURE_HW_RATE KOZA_USB_MIXER KOZA_SPECTRAL_NS KOZA_HEADSET_OUTPUT ${ARGN})
    target_compile_options(${name}.elf PRIVATE -Os -ffreestanding -ffunction-sections
        -fdata-sections)
    target_link_libraries(${name}.elf PRIVATE c gcc)
    firmware(${name} headset)
endfunction()
koza_image(koza KOZA_STANDALONE KOZA_SETTINGS)
koza_image(koza_ram)

# The flash switch for slot B (docs/standalone-boot.md).
add_executable(switch.elf platform/bes3005/boot/switch.c core/flash_image.c)
target_compile_options(switch.elf PRIVATE -Os -ffreestanding -ffunction-sections
    -fdata-sections -fno-stack-protector)
firmware(switch switch)

# koza.bin with the header the switch checks. Nothing here writes flash.
add_custom_command(OUTPUT koza_flash.bin
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/flash_image.py
        $<TARGET_FILE:koza.elf> koza.bin koza_flash.bin
    DEPENDS koza_bin ${CMAKE_CURRENT_BINARY_DIR}/koza.bin
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/flash_image.py VERBATIM)
add_custom_target(koza_flash_bin ALL DEPENDS koza_flash.bin)
