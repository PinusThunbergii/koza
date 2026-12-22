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
    function(dma_image name source layout)
        set(script ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/${layout}.ld)
        add_executable(${name}.elf platform/bes3005/${source}.c)
        target_compile_options(${name}.elf PRIVATE -Os -ffreestanding -fno-stack-protector -fstack-usage)
        target_link_options(${name}.elf PRIVATE -nostdlib -T${script} -Wl,--fatal-warnings)
        set_property(TARGET ${name}.elf PROPERTY LINK_DEPENDS ${script})
        add_custom_command(OUTPUT ${name}.bin
            COMMAND ${CMAKE_OBJCOPY} -O binary -j .text $<TARGET_FILE:${name}.elf> ${name}.bin
            DEPENDS ${name}.elf VERBATIM)
        add_custom_target(${name}_bytes ALL DEPENDS ${name}.bin)
    endfunction()
    dma_image(dma_silence dma_silence dma_silence)
    dma_image(output_probe output_probe output_probe)
    target_sources(output_probe.elf PRIVATE core/pcm.c core/output.c core/dac.c sim/bridge_audio.c)
    target_link_options(output_probe.elf PRIVATE -Wl,--wrap=pcm_receive,--wrap=pcm_render)
    dma_image(dma_pcm dma_pcm dma_pcm)
    dma_image(dma_burst dma_pcm dma_pcm)
    target_compile_definitions(dma_burst.elf PRIVATE KOZA_DMA_BURST=1)
    target_sources(dma_pcm.elf PRIVATE core/pcm.c)
    target_compile_options(dma_pcm.elf PRIVATE -ffunction-sections)
    target_link_options(dma_pcm.elf PRIVATE -Wl,--gc-sections)
    dma_image(dma_late dma_silence dma_silence)
    target_compile_definitions(dma_late.elf PRIVATE KOZA_DMA_LATE=1)
    dma_image(dma_sof dma_silence dma_silence)
    target_compile_definitions(dma_sof.elf PRIVATE KOZA_DMA_SOF=1)
    dma_image(dma_tune dma_silence dma_tune)
    target_compile_definitions(dma_tune.elf PRIVATE KOZA_DMA_TUNE=1)
    dma_image(dma_track441 dma_silence dma_tune)
    target_compile_definitions(dma_track441.elf PRIVATE KOZA_DMA_TUNE=1 KOZA_DMA_TRACK=1 KOZA_TX_44100=1)
    dma_image(dma_track dma_silence dma_tune)
    target_compile_definitions(dma_track.elf PRIVATE KOZA_DMA_TUNE=1 KOZA_DMA_TRACK=1)
    add_library(calibration_arm OBJECT boards/kz-t1/calibration.c)
    target_compile_options(calibration_arm PRIVATE -Os -ffreestanding -fstack-usage)
    add_library(pcm_arm OBJECT core/eq_demo.c core/equalizer.c core/pcm.c core/cadence.c core/output.c core/dac.c core/muted.c core/tone.c)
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
    set(irq_script ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/irq.ld)
    set(irq_sim_script ${CMAKE_CURRENT_SOURCE_DIR}/sim/irq.ld)
    function(add_returning_irq name)
        add_executable(${name}.elf platform/cortex-m4/irq_call.S platform/bes3005/irq_window.c
            platform/cortex-m4/timer.c ${ARGN})
        target_include_directories(${name}.elf PRIVATE platform/bes3005 platform/cortex-m4)
        target_compile_definitions(${name}.elf PRIVATE KOZA_SYSTICK_HZ=80000000u)
        target_compile_options(${name}.elf PRIVATE -Os -ffreestanding -fstack-usage -ffunction-sections)
        target_link_options(${name}.elf PRIVATE -nostdlib -T${irq_script}
            -Wl,--gc-sections,--fatal-warnings,-Map=${name}.map)
        set_property(TARGET ${name}.elf PROPERTY LINK_DEPENDS ${irq_script})
        add_custom_command(OUTPUT ${name}.bin
            COMMAND ${CMAKE_OBJCOPY} -O binary -j .text -j .workspace $<TARGET_FILE:${name}.elf> ${name}.bin
            DEPENDS ${name}.elf VERBATIM)
        add_custom_target(${name}_bytes ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin)
        add_executable(${name}_sim.elf sim/irq.S)
        target_compile_definitions(${name}_sim.elf PRIVATE CALL_IMAGE="${name}.bin")
        target_link_options(${name}_sim.elf PRIVATE -nostdlib -T${irq_sim_script})
        set_property(TARGET ${name}_sim.elf PROPERTY LINK_DEPENDS ${irq_sim_script})
        set_property(SOURCE sim/irq.S APPEND PROPERTY OBJECT_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${name}.bin)
    endfunction()
    add_returning_irq(irq)
    add_returning_irq(eq boards/kz-t1/eq_irq.c boards/kz-t1/io.c ${common})
    target_include_directories(eq.elf PRIVATE boards/kz-t1)
    target_compile_definitions(eq.elf PRIVATE KOZA_EQ_IRQ)
    add_returning_irq(eq_self boards/kz-t1/eq_irq.c boards/kz-t1/io.c ${common})
    target_include_directories(eq_self.elf PRIVATE boards/kz-t1)
    target_compile_definitions(eq_self.elf PRIVATE KOZA_EQ_IRQ KOZA_EQ_SELFTEST)
    target_compile_options(eq_self.elf PRIVATE -flto)
    target_link_options(eq_self.elf PRIVATE -flto -Wl,-u,irq_window)
    foreach(target wake wake_self)
        add_returning_irq(${target} boards/kz-t1/eq_irq.c)
        target_include_directories(${target}.elf PRIVATE boards/kz-t1)
        target_compile_definitions(${target}.elf PRIVATE KOZA_EQ_IRQ KOZA_EQ_WAKE KOZA_TICK_MS=100u)
        target_compile_options(${target}.elf PRIVATE -flto)
        target_link_options(${target}.elf PRIVATE -flto -Wl,-u,irq_window)
    endforeach()
    target_compile_definitions(wake_self.elf PRIVATE KOZA_WAKE_STIMULUS)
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
    add_test(NAME eq_self COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/eq_sim.py ${RENODE} $<TARGET_FILE:eq_self_sim.elf>)
    add_test(NAME eq_irq COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/eq_sim.py ${RENODE} $<TARGET_FILE:eq_sim.elf>)
    set_tests_properties(eq_irq eq_self PROPERTIES TIMEOUT 75)
    foreach(mode edge timeout)
        add_test(NAME wake_${mode} COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/wake_sim.py ${RENODE} $<TARGET_FILE:wake_sim.elf> ${mode})
    endforeach()
    add_test(NAME wake_self COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/wake_sim.py ${RENODE} $<TARGET_FILE:wake_self_sim.elf> edge)
    set_tests_properties(wake_timeout wake_edge wake_self PROPERTIES TIMEOUT 75)
    add_test(NAME wait_race COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools/wait_sim.py ${RENODE} $<TARGET_FILE:wait_sim.elf>)
    set_tests_properties(renode irq_window wait_race PROPERTIES TIMEOUT 45)
else()
    add_executable(core_test tests/core_test.c ${common} boards/kz-t1/pads.c)
    target_include_directories(core_test PRIVATE boards/kz-t1)
    add_executable(pcm_test tests/pcm_test.c core/pcm.c)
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
    add_executable(eq_demo_test tests/eq_demo_test.c core/eq_demo.c)
    add_executable(continuity_test tests/continuity_test.c core/continuity.c)
    add_executable(equalizer_test tests/equalizer_test.c core/equalizer.c core/button.c core/gesture.c)
    add_executable(output_test tests/output_test.c core/output.c core/dac.c)
    add_executable(muted_test tests/muted_test.c core/muted.c core/pcm.c core/output.c)
    add_executable(tone_test tests/tone_test.c core/tone.c core/output.c core/dac.c)
    target_link_libraries(tone_test PRIVATE m)
    add_executable(cadence_test tests/cadence_test.c core/pcm.c core/cadence.c)
    add_executable(tx_rate_test tests/tx_rate_test.c)
    add_executable(tx_rate441_test tests/tx_rate_test.c)
    target_compile_definitions(tx_rate441_test PRIVATE KOZA_TX_44100=1)
    add_executable(calibration_check tools/calibration_check.c boards/kz-t1/calibration.c)
    add_executable(calibration_test tests/calibration_test.c boards/kz-t1/calibration.c)
    target_include_directories(calibration_check PRIVATE boards/kz-t1)
    target_include_directories(calibration_test PRIVATE boards/kz-t1)
    foreach(test_target
        continuity_test
        eq_demo_test equalizer_test core_test pcm_test volume_test mic_pcm_test mic_filter_test flash_image_test settings_test mic_key_test sidetone_guard_test noise_gate_test rfft_test spectral_ns_test output_test muted_test tone_test cadence_test
        tx_rate_test tx_rate441_test calibration_test)
        target_compile_options(${test_target} PRIVATE -fsanitize=address,undefined
            -fno-sanitize-recover=all -fno-omit-frame-pointer -UNDEBUG)
        target_link_options(${test_target} PRIVATE -fsanitize=address,undefined)
    endforeach()
    add_test(NAME core COMMAND core_test)
    add_test(NAME pcm COMMAND pcm_test)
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
    add_test(NAME eq_demo COMMAND eq_demo_test)
    add_test(NAME continuity COMMAND continuity_test)
    add_test(NAME equalizer COMMAND equalizer_test)
    add_test(NAME output COMMAND output_test)
    add_test(NAME muted COMMAND muted_test)
    add_test(NAME tone COMMAND tone_test)
    add_test(NAME cadence COMMAND cadence_test)
    add_test(NAME tx_rate COMMAND tx_rate_test)
    add_test(NAME tx_rate441 COMMAND tx_rate441_test)
    add_test(NAME calibration COMMAND calibration_test)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME koza_profile COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/koza_profile_test.py)
    add_test(NAME continuity_trace COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/continuity_trace_test.py)
    add_test(NAME output_trace COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tools/output_trace_test.py)
endif()

# koza-headset RAM images for T1, from the pinned TinyUSB copy that
# tools/tinyusb.sh prepares. tools/check-usb.sh builds the headset_images
# target; the bench loads build/usb/headset*.bin.
set(KOZA_TINYUSB_DIR "" CACHE PATH "TinyUSB 0.21.0 as prepared by tools/tinyusb.sh")
if(CMAKE_CROSSCOMPILING AND KOZA_TINYUSB_DIR)
    set(tusb ${KOZA_TINYUSB_DIR}/src)
    set(dwc2 ${tusb}/portable/synopsys/dwc2)
    set(usb platform/bes3005/usb)
    set(tusb_sources ${tusb}/tusb.c ${tusb}/device/usbd.c ${tusb}/common/tusb_fifo.c
        ${tusb}/class/audio/audio_device.c ${tusb}/class/hid/hid_device.c ${dwc2}/dwc2_common.c ${KOZA_TINYUSB_DIR}/duplex_dcd.c)
    # Third-party code keeps its own warnings out of -Werror.
    set_source_files_properties(${tusb_sources} PROPERTIES COMPILE_OPTIONS "-w")
    # The spectral suppression runs on the FPU (FPv4-SP, docs/hardware.md);
    # softfp keeps the soft-float calling convention of the rest.
    set_source_files_properties(core/spectral_ns.c core/rfft.c PROPERTIES COMPILE_OPTIONS
        "-mfloat-abi=softfp;-mfpu=fpv4-sp-d16;-O2")
    set(headset_script ${CMAKE_CURRENT_SOURCE_DIR}/${usb}/headset.ld)
    add_custom_target(headset_images)
    function(headset_image name session)
        add_executable(${name}.elf ${usb}/headset.c ${usb}/port.c ${usb}/duplex.c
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
        add_custom_command(OUTPUT ${name}.bin
            COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${name}.elf> ${name}.bin
            DEPENDS ${name}.elf VERBATIM)
        add_custom_target(${name}_bin DEPENDS ${name}.bin)
        add_dependencies(headset_images ${name}_bin)
    endfunction()
    # The flash switch for slot B and the headset image wrapped for it
    # (docs/standalone-boot.md). Nothing here is written to flash by the build.
    set(switch_script ${CMAKE_CURRENT_SOURCE_DIR}/platform/bes3005/boot/switch.ld)
    add_executable(flash_switch.elf platform/bes3005/boot/switch.c core/flash_image.c)
    target_compile_options(flash_switch.elf PRIVATE -Os -ffreestanding -ffunction-sections
        -fdata-sections -fno-stack-protector)
    target_link_options(flash_switch.elf PRIVATE -nostdlib -T${switch_script} -Wl,--gc-sections)
    set_property(TARGET flash_switch.elf PROPERTY LINK_DEPENDS ${switch_script})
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
