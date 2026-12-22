# The on-device unit tests for PioI2S.

set(ON_DEVICE_TESTING_DIR ${PROJECT_SOURCE_DIR}/lib/on-device-testing)

if(NOT EXISTS ${ON_DEVICE_TESTING_DIR}/CMakeLists.txt)
    message(FATAL_ERROR "lib/on-device-testing is missing. Initialize the submodules with: git submodule update --init --recursive")
endif()

add_subdirectory(${ON_DEVICE_TESTING_DIR} on-device-testing)

set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/../unity/unity.c
    PROPERTIES COMPILE_OPTIONS "-w"
)

function(add_device_test_program name tests_source)
    add_executable(${name}
        main.cpp
        setup-and-teardown.c
        ${tests_source}
        ../shared/test-support.c
        ../unity/unity.c
        ../../src/pio-i2s.c
        ../../src/pio-i2s-tdm.c
    )

    set_target_properties(${name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    )

    target_include_directories(${name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../shared
        ${CMAKE_CURRENT_SOURCE_DIR}/../unity
        ${CMAKE_CURRENT_SOURCE_DIR}/../../include
    )

    # UNITY_SUPPORT_64 enables Unity's 64-bit assertions. The reset options
    # let the test harness restart the board in BOOTSEL mode over USB.
    target_compile_definitions(${name} PRIVATE
        PIOI2S_TEST_DEVICE=1
        UNITY_SUPPORT_64=1
        PICO_STDIO_USB_ENABLE_RESET_VIA_VENDOR_INTERFACE=1
        PICO_STDIO_USB_ENABLE_RESET_VIA_BAUD_RATE=1
    )

    target_link_libraries(${name}
        pico_bootsel_via_double_reset
        pico_stdlib
        hardware_pio
        hardware_dma
        hardware_irq
        hardware_pwm
        on_device_testing_pico
    )

    # On a Pico 2 W, the LED is on the wireless chip, and the test harness
    # uses the wireless driver to show results on it. The driver's SPI clock
    # is clk_sys / (2 * CYW43_PIO_CLOCK_DIV_INT), and it changes whenever a
    # test changes clk_sys. A divider of 4 gives 37.5 MHz when a test runs
    # clk_sys at 300 MHz.
    if(PICO_CYW43_SUPPORTED)
        target_link_libraries(${name} pico_cyw43_arch_none)
        target_compile_definitions(${name} PRIVATE CYW43_PIO_CLOCK_DIV_INT=4)
    endif()

    pico_add_extra_outputs(${name})

    pico_enable_stdio_usb(${name} 1)
    pico_enable_stdio_uart(${name} 0)
endfunction()

add_device_test_program(pio-i2s-tests tests.c)

add_device_test_program(pio-i2s-jumper-tests jumper-tests.c)

pico_generate_pio_header(pio-i2s-jumper-tests
    ${CMAKE_CURRENT_LIST_DIR}/capture.pio
)
