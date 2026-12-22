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
    add_library(calibration_arm OBJECT boards/kz-t1/calibration.c)
    target_compile_options(calibration_arm PRIVATE -Os -ffreestanding -fstack-usage)
else()
    add_executable(core_test tests/core_test.c ${common} boards/kz-t1/pads.c)
    target_include_directories(core_test PRIVATE boards/kz-t1)
    add_executable(volume_test tests/volume_test.c core/volume.c)
    add_executable(mic_pcm_test tests/mic_pcm_test.c)
    add_executable(flash_image_test tests/flash_image_test.c core/flash_image.c)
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
        equalizer_test core_test volume_test mic_pcm_test mic_filter_test flash_image_test settings_test mic_key_test sidetone_guard_test noise_gate_test rfft_test spectral_ns_test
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
    add_test(NAME settings COMMAND settings_test)
    add_test(NAME mic_key COMMAND mic_key_test)
    add_test(NAME sidetone_guard COMMAND sidetone_guard_test)
    add_test(NAME noise_gate COMMAND noise_gate_test)
    add_test(NAME rfft COMMAND rfft_test)
    add_test(NAME spectral_ns COMMAND spectral_ns_test)
    add_test(NAME equalizer COMMAND equalizer_test)
    add_test(NAME tx_rate COMMAND tx_rate_test)
    add_test(NAME calibration COMMAND calibration_test)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME koza_profile COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/koza_profile_test.py)
endif()

# koza-headset images for T1, with TinyUSB from the submodule
# (cmake/tinyusb.cmake). tools/check-usb.sh builds the headset_images target;
# the bench loads build/usb/headset*.bin.
option(KOZA_HEADSET "Build the koza-headset images and the flash switch" ON)
if(CMAKE_CROSSCOMPILING AND KOZA_HEADSET)
    include(cmake/tinyusb.cmake)
    koza_tinyusb(tinyusb_dir)
    set(tusb ${tinyusb_dir}/src)
    set(dwc2 ${tusb}/portable/synopsys/dwc2)
    set(usb platform/bes3005/usb)
    set(tusb_sources ${tusb}/tusb.c ${tusb}/device/usbd.c ${tusb}/common/tusb_fifo.c
        ${tusb}/class/audio/audio_device.c ${tusb}/class/hid/hid_device.c ${dwc2}/dwc2_common.c ${dwc2}/dcd_dwc2.c)
    # Third-party code keeps its own warnings out of -Werror.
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
    set(headset_script ${CMAKE_CURRENT_BINARY_DIR}/headset.ld)
    add_custom_target(headset_images)
    function(headset_image name session)
        add_executable(${name}.elf app/main.c app/standalone.c ${usb}/headset.c ${usb}/port.c ${usb}/duplex.c
            ${usb}/capture_pcm.c ${usb}/speaker.c ${usb}/audio_clock.c
            core/volume.c core/button.c core/gesture.c core/equalizer.c core/mic_filter.c
            core/settings.c core/flash_image.c core/mic_key.c core/sidetone_guard.c core/noise_gate.c
            core/spectral_ns.c core/rfft.c platform/bes3005/flash.c
            boards/kz-t1/pads.c boards/kz-t1/io.c boards/kz-t1/analog.c boards/kz-t1/dre.c
            boards/kz-t1/calibration.c platform/bes3005/engine.c platform/bes3005/ispi.c
            ${tusb_sources})
        set_target_properties(${name}.elf PROPERTIES C_EXTENSIONS ON)
        target_include_directories(${name}.elf PRIVATE ${usb} ${tusb} ${dwc2} core boards/kz-t1)
        target_compile_definitions(${name}.elf PRIVATE KOZA_BES3005 KOZA_USB_ENUM KOZA_USB_TONE
            KOZA_USB_DUPLEX KOZA_USB_CAPTURE KOZA_USB_CAPTURE_HW_RATE KOZA_USB_HEADSET
            KOZA_USB_MIXER KOZA_SPECTRAL_NS KOZA_SESSION_MS=${session}u ${ARGN})
        target_compile_options(${name}.elf PRIVATE -Os -ffreestanding -ffunction-sections
            -fdata-sections)
        target_link_options(${name}.elf PRIVATE -nostdlib -T${headset_script} -Wl,--gc-sections)
        target_link_libraries(${name}.elf PRIVATE c gcc)
        set_property(TARGET ${name}.elf PROPERTY LINK_DEPENDS ${headset_script})
        add_dependencies(${name}.elf headset_ld)
        add_custom_command(OUTPUT ${name}.bin
            COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}.elf> ${name}.bin
            DEPENDS ${name}.elf VERBATIM)
        add_custom_target(${name}_bin DEPENDS ${name}.bin)
        add_dependencies(headset_images ${name}_bin)
    endfunction()
    # The flash switch for slot B and the headset image wrapped for it
    # (docs/standalone-boot.md). Nothing here is written to flash by the build.
    set(switch_script ${CMAKE_CURRENT_BINARY_DIR}/switch.ld)
    add_executable(flash_switch.elf platform/bes3005/boot/switch.c core/flash_image.c)
    target_compile_options(flash_switch.elf PRIVATE -Os -ffreestanding -ffunction-sections
        -fdata-sections -fno-stack-protector)
    target_link_options(flash_switch.elf PRIVATE -nostdlib -T${switch_script} -Wl,--gc-sections)
    set_property(TARGET flash_switch.elf PROPERTY LINK_DEPENDS ${switch_script})
    add_dependencies(flash_switch.elf switch_ld)
    add_custom_command(OUTPUT flash_switch.bin
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:flash_switch.elf> flash_switch.bin
        DEPENDS flash_switch.elf VERBATIM)
    add_custom_target(flash_switch_bin DEPENDS flash_switch.bin)
    add_dependencies(headset_images flash_switch_bin)
    # M1: output gate closed. M2+: this unit's DRE words, gate open, sidetone,
    # USB volume and the transparency key. _dry keeps the gate closed.
    headset_image(headset 20000)
    headset_image(headset_out 20000 KOZA_HEADSET_OUTPUT)
    # Started by the flash switch: no session limit, feeds the watchdog,
    # reports itself healthy, resets to stock on a fault.
    headset_image(headset_standalone 4000000000 KOZA_HEADSET_OUTPUT KOZA_STANDALONE KOZA_SETTINGS)
    # Diagnostic: the in-line key without muting the recording, to capture false triggers.
    headset_image(headset_keyrec 300000 KOZA_HEADSET_OUTPUT KOZA_INLINE_NO_MUTE)
    # RAM test of the stored settings: the same flash sector as the flash build.
    headset_image(headset_settings 300000 KOZA_HEADSET_OUTPUT KOZA_SETTINGS)
    # RAM test on T1: arms the watchdog and the attempt bit itself, 20 s, gate closed.
    headset_image(headset_standalone_dry 20000 KOZA_HEADSET_OUTPUT KOZA_STANDALONE
        KOZA_STANDALONE_ARM KOZA_GATE_MS=1000000u)
    add_custom_command(OUTPUT koza_flash.bin
        COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/flash_image.py
            $<TARGET_FILE:headset_standalone.elf> headset_standalone.bin koza_flash.bin
        DEPENDS headset_standalone_bin ${CMAKE_CURRENT_BINARY_DIR}/headset_standalone.bin
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/flash_image.py VERBATIM)
    add_custom_target(koza_flash_bin DEPENDS koza_flash.bin)
    add_dependencies(headset_images koza_flash_bin)
    headset_image(headset_out_dry 20000 KOZA_HEADSET_OUTPUT KOZA_GATE_MS=1000000u)
    # High speed, silent: 20 s with the output gate closed.
    headset_image(headset_hs_dry 20000 KOZA_HEADSET_OUTPUT KOZA_USB_HS KOZA_GATE_MS=1000000u)
    # Long silent session: five minutes, needs the bench's long guard.
    headset_image(headset_long_dry 300000 KOZA_HEADSET_OUTPUT KOZA_GATE_MS=1000000000u)
    headset_image(headset_soak_dry 1800000 KOZA_HEADSET_OUTPUT KOZA_GATE_MS=1000000000u)
    # Listening with the host's own player: ten minutes, output open.
    headset_image(headset_music 600000 KOZA_HEADSET_OUTPUT)
    # Diagnostic: SRAM test outside the image, then a silent session.
    # Diagnostic: codec register access over HID report 4, five silent minutes.
    headset_image(headset_peek_dry 300000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_PEEK
        KOZA_GATE_MS=1000000000u)
    # The same with the output open, for listening to codec filter tests.
    headset_image(headset_peek 300000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_PEEK)
    headset_image(headset_memtest_dry 20000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_MEMTEST
        KOZA_GATE_MS=1000000u)
    # Diagnostics: the sidetone delay measurement and the listening A/B.
    headset_image(headset_latency 46000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_LATENCY)
    headset_image(headset_latency_dry 46000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_LATENCY
        KOZA_GATE_MS=1000000u)
    headset_image(headset_ab 26000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_AB)
    headset_image(headset_ab_dry 26000 KOZA_HEADSET_OUTPUT KOZA_HEADSET_AB KOZA_GATE_MS=1000000u)
endif()
