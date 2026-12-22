# TinyUSB from the submodule third_party/tinyusb (tag 0.21.0), with Koza's
# patches (third_party/tinyusb-patches) applied to a copy in the build tree,
# so the submodule itself stays clean. koza_tinyusb(dir) sets dir to the
# patched copy; it is made again only when a patch or the submodule changes.
set(KOZA_TINYUSB_ROOT ${CMAKE_CURRENT_LIST_DIR}/../third_party/tinyusb)
set(KOZA_TINYUSB_PATCHES ${CMAKE_CURRENT_LIST_DIR}/../third_party/tinyusb-patches)

function(koza_tinyusb out)
    if(NOT EXISTS ${KOZA_TINYUSB_ROOT}/src/tusb.c)
        message(FATAL_ERROR "TinyUSB is missing: run git submodule update --init")
    endif()
    file(GLOB patches ${KOZA_TINYUSB_PATCHES}/*.patch)
    list(SORT patches)
    execute_process(COMMAND git -C ${KOZA_TINYUSB_ROOT} rev-parse HEAD
        OUTPUT_VARIABLE stamp OUTPUT_STRIP_TRAILING_WHITESPACE)
    foreach(patch ${patches})
        file(SHA256 ${patch} digest)
        string(APPEND stamp " ${digest}")
    endforeach()
    set(dir ${CMAKE_BINARY_DIR}/tinyusb)
    set(old "")
    if(EXISTS ${dir}/.koza-stamp)
        file(READ ${dir}/.koza-stamp old)
    endif()
    if(NOT old STREQUAL stamp)
        file(REMOVE_RECURSE ${dir})
        file(COPY ${KOZA_TINYUSB_ROOT}/src ${KOZA_TINYUSB_ROOT}/LICENSE DESTINATION ${dir})
        foreach(patch ${patches})
            execute_process(COMMAND patch -p1 --quiet --forward -i ${patch}
                WORKING_DIRECTORY ${dir} RESULT_VARIABLE failed)
            if(failed)
                message(FATAL_ERROR "TinyUSB patch does not apply: ${patch}")
            endif()
        endforeach()
        file(WRITE ${dir}/.koza-stamp "${stamp}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
    set(${out} ${dir} PARENT_SCOPE)
endfunction()
