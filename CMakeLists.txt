# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Option to build tests instead of Pico target
option(BUILD_TESTING "Build native host tests instead of Pico target" OFF)
option(BUILD_FOR_HOST "Build for native host instead of Pico target" OFF)
option(LOGO_BUILD_WASM_COMPILER "Build the worker-compatible logoc module with Emscripten" OFF)

# If building tests or building for host, skip all Pico SDK setup
if(NOT BUILD_TESTING AND NOT BUILD_FOR_HOST)
    # Initialise pico_sdk from installed location
    # (note this can come from environment, CMake cache etc)

    # == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
    if(WIN32)
        set(USERHOME $ENV{USERPROFILE})
    else()
        set(USERHOME $ENV{HOME})
    endif()
    set(sdkVersion 2.3.0)
    set(toolchainVersion 14_2_Rel1)
    set(picotoolVersion 2.3.0)
    set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
    if (EXISTS ${picoVscode})
        include(${picoVscode})
    endif()
    # ====================================================================================
    set(PICO_BOARD pico2 CACHE STRING "Board type")

    # Pull in Raspberry Pi Pico SDK (must be before project)
    include(pico_sdk_import.cmake)

    project(pico-logo C CXX ASM)
elseif(BUILD_FOR_HOST)
    # Native build for host
    project(logo C)
else()
    # Native build for tests
    project(pico-logo-tests C)
endif()

if(NOT BUILD_TESTING AND NOT BUILD_FOR_HOST)
    # Initialise the Raspberry Pi Pico SDK
    pico_sdk_init()
endif()

# ============================================================================
# Raspberry Pi Pico Build
# ============================================================================
if(NOT BUILD_TESTING AND NOT BUILD_FOR_HOST)

# Generate help_data.c from the reference document
set(HELP_REFERENCE_MD ${CMAKE_CURRENT_SOURCE_DIR}/reference/Pico_Logo_Reference.md)
set(HELP_DATA_C ${CMAKE_CURRENT_BINARY_DIR}/help_data.c)
add_custom_command(
    OUTPUT ${HELP_DATA_C}
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh ${HELP_REFERENCE_MD} ${HELP_DATA_C}
    DEPENDS ${HELP_REFERENCE_MD}
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh
            ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.awk
    COMMENT "Generating help data from reference document"
)

# Core Logo interpreter library
add_library(logo_core
    core/demons.c
    core/error.c
    core/eval.c
    core/eval_expr.c
    core/eval_steps.c
    core/eval_ops.c
    core/format.c
    core/frame.c
    core/frame_arena.c
    core/frame_sync.c
    core/lexer.c
    core/memory.c
    core/primitives_arithmetic.c
    core/primitives_conditionals.c
    core/primitives_control_flow.c
    core/primitives_control_reset.c
    core/primitives_debug_control.c
    core/primitives_debug.c
    core/primitives_editor.c
    core/primitives_events.c
    core/primitives_exceptions.c
    core/primitives_files.c
    core/primitives_files_directory.c
    core/primitives_files_load_save.c
    core/primitives_hardware.c
    core/primitives_sound.c
    core/primitives_speech.c
    core/notation.c
    core/speech_synth.c
    core/phonemes.c
    core/primitives_logical.c
    core/primitives_bitwise.c
    core/primitives_outside_world.c
    core/primitives_procedures.c
    core/primitives_properties.c
    core/primitives_json.c
    core/primitives_text.c
    core/primitives_time.c
    core/primitives_turtle.c
    core/primitives_variables.c
    core/primitives_words_lists.c
    core/primitives_workspace.c
    core/primitives_list_processing.c
    core/primitives_wifi.c
    core/primitives_network.c
    core/primitives_http.c
    core/httpd.c
    core/primitives_httpd.c
    core/primitives.c
    core/parse_list.c
    core/procedures.c
    core/properties.c
    core/random.c
    core/repl.c
    core/syntax_highlight.c
    core/token_source.c
    core/value.c
    core/variables.c
    devices/console.c
    devices/hardware.c
    devices/io.c
    devices/storage.c
    devices/storage_router.c
    devices/lfs_storage.c
    devices/lfs_backup.c
    devices/stream.c
    core/help.c
    ${HELP_DATA_C}
)

target_include_directories(logo_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

# P10 M5 experiment: place the hot expression-evaluator functions in SRAM
# rather than executing them from flash through the XIP cache. Worth 1.24x
# on a Trails frame, measured. Off by default so the host and test builds
# never see it; the pico2w and pico+2w presets turn it on, pico2 does not
# (§11.3). See core/hot.h and docs/interpreter-throughput-design.md §11.1.
option(LOGO_HOT_IN_RAM "Place the hot evaluator functions in RAM (device only)" OFF)
if(LOGO_HOT_IN_RAM AND PICO_SDK)
    target_compile_definitions(logo_core PUBLIC LOGO_HOT_IN_RAM=1)
    # core/ does not otherwise see the SDK; hot.h needs pico.h for
    # __not_in_flash_func, and headers only -- no link dependency is added.
    target_link_libraries(logo_core pico_base_headers)
endif()

# Allow LOGO_MEMORY_SIZE to be set via CMake cache variable
if(DEFINED LOGO_MEMORY_SIZE)
    target_compile_definitions(logo_core PUBLIC LOGO_MEMORY_SIZE=${LOGO_MEMORY_SIZE})
endif()

# Allow LOGO_EDITOR_BUFFER_SIZE to be set via CMake cache variable
if(DEFINED LOGO_EDITOR_BUFFER_SIZE)
    target_compile_definitions(logo_core PUBLIC LOGO_EDITOR_BUFFER_SIZE=${LOGO_EDITOR_BUFFER_SIZE})
endif()

# Editor buffer size used when the buffers land in the aux/PSRAM region.
# Only reached on a board whose PSRAM verifies at boot; the size above is the
# SRAM fallback every board can meet.
if(DEFINED LOGO_EDITOR_PSRAM_BUFFER_SIZE)
    target_compile_definitions(logo_core PUBLIC LOGO_EDITOR_PSRAM_BUFFER_SIZE=${LOGO_EDITOR_PSRAM_BUFFER_SIZE})
endif()

# Allow LOGO_OP_STACK_DEPTH to be set via CMake cache variable
# Controls max depth of the evaluator operation stack (default 256)
if(DEFINED LOGO_OP_STACK_DEPTH)
    target_compile_definitions(logo_core PUBLIC MAX_OP_STACK_DEPTH=${LOGO_OP_STACK_DEPTH})
endif()

# WiFi support (only for Pico W boards). Gates all networking: WiFi, DNS/NTP/
# ping, and plain HTTP. Cheap enough to run from SRAM alone.
option(LOGO_HAS_WIFI "Enable WiFi support for Pico W boards" OFF)
if(LOGO_HAS_WIFI)
    message(STATUS "WiFi support enabled")
    target_compile_definitions(logo_core PUBLIC LOGO_HAS_WIFI=1)

    # `hw.setcpu` needs the cyw43 bus divider to be a runtime value.
    # The driver talks to the wireless chip over a PIO SPI clocked at
    # clk_sys/2, so an overclock takes it out of spec and the chip answers
    # with garbage headers ("hdr mismatch") -- observed at 250 MHz. The
    # divider is scaled with the clock in picocalc_set_cpu_khz; without this
    # flag the SDK compiles it as a constant and there is nothing to scale.
    add_compile_definitions(CYW43_PIO_CLOCK_DIV_DYNAMIC=1)
endif()

# TLS/HTTPS support. Separate from WiFi because mbedTLS's handshake heap (tens of
# KB, transiently) is routed to PSRAM (see tls_heap.c); boards with a radio but
# no PSRAM (e.g. Pico 2 W) can do WiFi + plain HTTP but not HTTPS. Implies WiFi.
option(LOGO_HAS_TLS "Enable TLS/HTTPS support (requires WiFi and PSRAM)" OFF)
set(LOGO_TLS_CA_BUNDLE "" CACHE FILEPATH "Builder-supplied PEM file of public CA certificates")
if(LOGO_HAS_TLS AND NOT LOGO_TLS_CA_BUNDLE)
    message(STATUS "HTTPS disabled: set LOGO_TLS_CA_BUNDLE to supply trusted CA certificates")
    set(LOGO_HAS_TLS OFF)
endif()
if(LOGO_TLS_CA_BUNDLE AND NOT LOGO_HAS_TLS)
    message(FATAL_ERROR "LOGO_TLS_CA_BUNDLE needs a TLS-capable preset with LOGO_HAS_TLS enabled")
endif()
if(LOGO_HAS_TLS)
    if(NOT LOGO_HAS_WIFI)
        message(FATAL_ERROR "LOGO_HAS_TLS requires LOGO_HAS_WIFI")
    endif()
    message(STATUS "TLS/HTTPS support enabled")
    target_compile_definitions(logo_core PUBLIC LOGO_HAS_TLS=1)
endif()

add_executable(pico-logo
    devices/picocalc/clib.c
    devices/picocalc/sound.c
    devices/picocalc/speech.c
    devices/picocalc/costumes.c
    devices/picocalc/dirty_tiles.c
    devices/picocalc/editor.c
    devices/picocalc/editor_lines.c
    devices/picocalc/editor_pattern.c
    devices/picocalc/editor_search.c
    devices/picocalc/editor_undo.c
    devices/picocalc/editor_vi.c
    devices/picocalc/fat32.c
    devices/picocalc/history.c
    devices/picocalc/input.c
    devices/picocalc/keyboard.c
    devices/picocalc/lcd.c
    devices/picocalc/main.c
    devices/picocalc/picocalc_console.c
    devices/picocalc/picocalc_flash.c
    devices/picocalc/picocalc_hardware.c
    devices/picocalc/picocalc_lfs.c
    devices/picocalc/picocalc_storage.c
    devices/picocalc/picocalc.c
    devices/picocalc/screen.c
    devices/picocalc/screensaver.c
    devices/picocalc/sdcard.c
    devices/picocalc/southbridge.c
    third_party/littlefs/lfs.c
    third_party/littlefs/lfs_util.c
)

# LittleFS build config: silence its printf-based logging (we surface status via
# return codes / the selftest). Applies only to the littlefs translation units.
set_source_files_properties(
    third_party/littlefs/lfs.c
    third_party/littlefs/lfs_util.c
    PROPERTIES COMPILE_DEFINITIONS "LFS_NO_DEBUG;LFS_NO_WARN;LFS_NO_ERROR"
)

pico_set_program_name(pico-logo "pico-logo")
pico_set_program_version(pico-logo "0.1")

# Modify the below lines to enable/disable output over UART/USB
# `hw.setcpu` needs clk_peri to follow clk_sys, and by default it does not:
# `set_sys_clock_pll` parks clk_peri on the USB PLL at 48 MHz whenever the system
# PLL moves (SDK clocks.c). Measured on a board 2026-08-23 -- an overclock took
# the LCD's SPI from 75 MHz to 24 and the present from 19.6 ms to 58, flat across
# 200/250/300 because 48 MHz does not care what clk_sys is doing.
#
# Nothing else here rides clk_peri: both stdio backends are off below, so the
# LCD's SPI is its only consumer.
target_compile_definitions(pico-logo PRIVATE PICO_CLOCK_ADJUST_PERI_CLOCK_WITH_SYS_CLOCK=1)

pico_enable_stdio_uart(pico-logo 0)
pico_enable_stdio_usb(pico-logo 0)

# Turn on all warnings
# target_compile_options(pico-logo PRIVATE -Wall -Werror)


target_link_libraries(pico-logo
        logo_core
        pico_stdlib
        pico_printf
        pico_float
        pico_rand
        pico_status_led
        hardware_adc
        hardware_clocks
        hardware_dma
        hardware_flash
        hardware_gpio
        hardware_i2c
        hardware_pio
        hardware_pwm
        hardware_spi
)

# A failed allocation must return NULL, not bring the board down. The SDK's
# __wrap_malloc/__wrap_calloc/__wrap_realloc panic("Out of memory") by default,
# which makes every NULL check behind an allocation dead code -- including the
# ones main() handles by printing a message (B45). pico_malloc's malloc.c is an
# INTERFACE source, compiled into this target, so a PRIVATE definition reaches
# it. The other half of the panic (an allocation crossing __StackLimit) is
# unreachable anyway: _sbrk refuses to hand out memory past that limit.
target_compile_definitions(pico-logo PRIVATE PICO_MALLOC_PANIC=0)

# PSRAM boards: the SDK's hardware_psram brings up the QMI CS1 window during
# runtime init (CS pin from the board header) and re-arms it after every flash
# operation. PICO_AUTO_DETECT_PSRAM_SIZE sizes the region from the chip id,
# which also verifies a PSRAM chip actually responds before it is used.
if(PICO_BOARD STREQUAL "pimoroni_pico_plus2_w_rp2350")
    target_link_libraries(pico-logo hardware_psram)
    target_compile_definitions(pico-logo PRIVATE PICO_AUTO_DETECT_PSRAM_SIZE=1)
endif()

# Phase-0 flash/PSRAM-QMI spike: build with -DPICOCALC_FLASH_SPIKE=ON to run the
# acceptance self-test at boot (prints PASS/FAIL to the LCD). Off by default.
option(PICOCALC_FLASH_SPIKE "Run the Phase-0 flash/PSRAM-QMI spike at boot" OFF)
if(PICOCALC_FLASH_SPIKE)
    target_compile_definitions(pico-logo PRIVATE PICOCALC_FLASH_SPIKE)
endif()

# Phase-1 LittleFS bring-up self-test: build with -DPICOCALC_LFS_SELFTEST=ON to
# mount/format the internal FS and bump a persistent boot counter at boot. Off
# by default.
option(PICOCALC_LFS_SELFTEST "Run the Phase-1 LittleFS bring-up self-test at boot" OFF)
if(PICOCALC_LFS_SELFTEST)
    target_compile_definitions(pico-logo PRIVATE PICOCALC_LFS_SELFTEST)
endif()

# Link WiFi libraries if WiFi support is enabled
if(LOGO_HAS_WIFI)
    # Add the directory containing lwipopts.h and mbedtls_config.h to include path
    target_include_directories(pico-logo PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/picocalc
    )
    # Plain networking (WiFi, DNS/NTP/ping, HTTP) needs the lwIP stack only.
    # pico_lwip_mdns adds the multicast-DNS responder so the device answers
    # `<hostname>.local` on the LAN.
    target_link_libraries(pico-logo
        pico_cyw43_arch_lwip_threadsafe_background
        pico_lwip_mdns
    )
endif()

# Link TLS libraries only when HTTPS is enabled (PSRAM boards).
if(LOGO_HAS_TLS)
    # Generate in the build tree. Rebuild if either the selected PEM or
    # the generator changes. No host trust store is read implicitly.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(ca_source "${CMAKE_CURRENT_BINARY_DIR}/ca_certs.c")
    set(ca_generator "${CMAKE_CURRENT_SOURCE_DIR}/devices/picocalc/tools/gen_ca_certs.py")
    add_custom_command(
        OUTPUT "${ca_source}"
        COMMAND "${Python3_EXECUTABLE}" "${ca_generator}" "${LOGO_TLS_CA_BUNDLE}" "${ca_source}"
        DEPENDS "${ca_generator}" "${LOGO_TLS_CA_BUNDLE}"
        VERBATIM
    )

    # pico_mbedtls sets MBEDTLS_CONFIG_FILE=pico_mbedtls_config.h, which in turn
    # #includes our devices/picocalc/mbedtls_config.h from the include path above.
    target_sources(pico-logo PRIVATE
        "${ca_source}"
        devices/picocalc/tls_heap.c
    )
    target_link_libraries(pico-logo
        pico_lwip_mbedtls
        pico_mbedtls
    )
endif()

target_include_directories(pico-logo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# Allow LOGO_COPY_BUFFER_SIZE to be set via CMake cache variable
if(DEFINED LOGO_COPY_BUFFER_SIZE)
    target_compile_definitions(pico-logo PRIVATE LOGO_COPY_BUFFER_SIZE=${LOGO_COPY_BUFFER_SIZE})
endif()

# Size (in bytes) of the internal LittleFS region, reserved off the top of flash.
# Set per board in CMakePresets.json (16 MB boards can spare more than 4 MB ones).
if(DEFINED PICOCALC_FLASH_LFS_SIZE)
    target_compile_definitions(pico-logo PRIVATE PICOCALC_FLASH_LFS_SIZE=${PICOCALC_FLASH_LFS_SIZE})
endif()

# Set C stack size (default Pico SDK is 0x800 = 2KB)
# Default to 4KB. With the explicit operation stack, C stack usage is minimal.
if(DEFINED PICO_STACK_SIZE)
    target_compile_definitions(pico-logo PRIVATE PICO_STACK_SIZE=${PICO_STACK_SIZE})
else()
    target_compile_definitions(pico-logo PRIVATE PICO_STACK_SIZE=0x1000)
endif()

target_link_options(pico-logo PRIVATE -Wl,--print-memory-usage)

pico_add_extra_outputs(pico-logo)

endif() # NOT BUILD_TESTING AND NOT BUILD_FOR_HOST

# ============================================================================
# Native Host Build
# ============================================================================

if(BUILD_FOR_HOST)

    # Host device library for tests (without Pico SDK dependencies)
    add_library(logo_devices
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/console.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/hardware.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/io.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/storage.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/storage_router.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/lfs_storage.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/lfs_backup.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/stream.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs_util.c
    )
    set_source_files_properties(
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs_util.c
        PROPERTIES COMPILE_DEFINITIONS "LFS_NO_DEBUG;LFS_NO_WARN;LFS_NO_ERROR"
    )

    target_include_directories(logo_devices PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    )


    # Core Logo interpreter library for host (with host device implementations)
    set(HELP_REFERENCE_MD ${CMAKE_CURRENT_SOURCE_DIR}/reference/Pico_Logo_Reference.md)
    set(HELP_DATA_C ${CMAKE_CURRENT_BINARY_DIR}/help_data.c)
    # Native Windows Ninja needs an explicit POSIX shell for the AWK wrapper.
    if(CMAKE_HOST_WIN32)
        find_program(LOGO_HELP_SHELL NAMES sh REQUIRED)
    endif()
    add_custom_command(
        OUTPUT ${HELP_DATA_C}
        COMMAND ${LOGO_HELP_SHELL} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh ${HELP_REFERENCE_MD} ${HELP_DATA_C}
        DEPENDS ${HELP_REFERENCE_MD}
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.awk
        COMMENT "Generating help data from reference document"
    )

    add_library(logo_core
        core/demons.c
        core/error.c
        core/eval.c
        core/eval_expr.c
        core/eval_steps.c
        core/eval_ops.c
        core/format.c
        core/frame.c
        core/frame_arena.c
        core/frame_sync.c
        core/lexer.c
        core/memory.c
        core/primitives_arithmetic.c
        core/primitives_conditionals.c
        core/primitives_control_flow.c
        core/primitives_control_reset.c
        core/primitives_debug_control.c
        core/primitives_debug.c
        core/primitives_editor.c
        core/primitives_events.c
        core/primitives_exceptions.c
        core/primitives_files.c
        core/primitives_files_directory.c
        core/primitives_files_load_save.c
        core/primitives_hardware.c
        core/primitives_sound.c
        core/primitives_speech.c
        core/notation.c
        core/speech_synth.c
        core/phonemes.c
        core/primitives_logical.c
        core/primitives_bitwise.c
        core/primitives_outside_world.c
        core/primitives_procedures.c
        core/primitives_properties.c
        core/primitives_json.c
        core/primitives_text.c
        core/primitives_time.c
        core/primitives_turtle.c
        core/primitives_variables.c
        core/primitives_words_lists.c
        core/primitives_workspace.c
        core/primitives_list_processing.c
        core/primitives_wifi.c
        core/primitives_network.c
        core/primitives_http.c
        core/httpd.c
        core/primitives_httpd.c
        core/primitives.c
        core/parse_list.c
        core/procedures.c
        core/properties.c
        core/random.c
        core/repl.c
        core/syntax_highlight.c
        core/token_source.c
        core/value.c
        core/variables.c
        core/help.c
        ${HELP_DATA_C}
    )

    target_include_directories(logo_core PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # core and devices are mutually dependent static libraries: core calls
    # the device I/O layer, and devices/io.c calls core's syntax highlighter.
    # Declaring the cycle makes CMake repeat the archives on the link line,
    # which single-pass linkers (GNU ld) need.
    target_link_libraries(logo_core logo_devices)
    target_link_libraries(logo_devices logo_core)

    add_executable(logo
        devices/host/host_console.c
        devices/host/host_hardware.c
        devices/host/host_main.c
        devices/host/host_storage.c
    )

    target_link_libraries(logo PRIVATE logo_session)

    target_include_directories(logo PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # Allow LOGO_OP_STACK_DEPTH to be set via CMake cache variable
    if(DEFINED LOGO_OP_STACK_DEPTH)
        target_compile_definitions(logo_core PUBLIC MAX_OP_STACK_DEPTH=${LOGO_OP_STACK_DEPTH})
    endif()

    # The memory-tier sizes, wired here too so a board's arena and editor
    # budget can be modelled on the host. Without these the cache variable is
    # accepted and silently ignored, and every arena size measures the same.
    if(DEFINED LOGO_MEMORY_SIZE)
        target_compile_definitions(logo_core PUBLIC LOGO_MEMORY_SIZE=${LOGO_MEMORY_SIZE})
    endif()
    if(DEFINED LOGO_EDITOR_BUFFER_SIZE)
        target_compile_definitions(logo_core PUBLIC LOGO_EDITOR_BUFFER_SIZE=${LOGO_EDITOR_BUFFER_SIZE})
    endif()
endif()

# ============================================================================
# Native Host Tests
# ============================================================================
if(BUILD_TESTING)
    # Coverage option
    option(ENABLE_COVERAGE "Enable code coverage" OFF)

    if(ENABLE_COVERAGE)
        message(STATUS "Code coverage enabled")
        add_compile_options(--coverage -O0 -g)
        add_link_options(--coverage)

        # Find required tools
        find_program(LCOV lcov REQUIRED)
        find_program(GENHTML genhtml REQUIRED)

        # Add coverage target
        add_custom_target(coverage
            # Clean previous coverage data
            COMMAND ${LCOV} --directory . --zerocounters
            # Run tests
            COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
            # Capture coverage data
            COMMAND ${LCOV} --directory . --capture --output-file coverage.info
            # Remove system headers and test files from coverage
            COMMAND ${LCOV} --remove coverage.info '/usr/*' '*/tests/*' --output-file coverage.info
            # Generate HTML report
            COMMAND ${GENHTML} coverage.info --output-directory coverage-report
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
            COMMENT "Running tests and generating coverage report..."
        )
    endif()

    enable_testing()

    # Host device library for tests (without Pico SDK dependencies)
    add_library(logo_devices
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/console.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/hardware.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/io.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/storage.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/storage_router.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/lfs_storage.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/lfs_backup.c
        ${CMAKE_CURRENT_SOURCE_DIR}/devices/stream.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs_util.c
    )
    set_source_files_properties(
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/littlefs/lfs_util.c
        PROPERTIES COMPILE_DEFINITIONS "LFS_NO_DEBUG;LFS_NO_WARN;LFS_NO_ERROR"
    )

    target_include_directories(logo_devices PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # Core library without device-specific code
    set(HELP_REFERENCE_MD ${CMAKE_CURRENT_SOURCE_DIR}/reference/Pico_Logo_Reference.md)
    set(HELP_DATA_C ${CMAKE_CURRENT_BINARY_DIR}/help_data.c)
    add_custom_command(
        OUTPUT ${HELP_DATA_C}
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh ${HELP_REFERENCE_MD} ${HELP_DATA_C}
        DEPENDS ${HELP_REFERENCE_MD}
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.sh
                ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_help.awk
        COMMENT "Generating help data from reference document"
    )

    add_library(logo_core
        ${CMAKE_CURRENT_SOURCE_DIR}/core/demons.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/error.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/eval.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/eval_expr.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/eval_steps.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/eval_ops.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/format.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/frame.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/frame_arena.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/frame_sync.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/lexer.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/memory.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_arithmetic.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_conditionals.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_control_flow.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_control_reset.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_debug_control.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_debug.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_editor.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_events.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_exceptions.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_files.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_files_directory.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_files_load_save.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_hardware.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_sound.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_speech.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/notation.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/speech_synth.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/phonemes.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_logical.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_bitwise.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_outside_world.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_procedures.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_properties.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_json.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_text.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_time.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_turtle.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_variables.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_words_lists.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_workspace.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_list_processing.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_wifi.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_network.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_http.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/httpd.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives_httpd.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/primitives.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/parse_list.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/procedures.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/properties.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/random.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/repl.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/syntax_highlight.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/token_source.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/value.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/variables.c
        ${CMAKE_CURRENT_SOURCE_DIR}/core/help.c
        ${HELP_DATA_C}
    )

    target_include_directories(logo_core PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # core and devices are mutually dependent static libraries: core calls
    # the device I/O layer, and devices/io.c calls core's syntax highlighter.
    # Declaring the cycle makes CMake repeat the archives on the link line,
    # which single-pass linkers (GNU ld) need; Apple's linker is multi-pass
    # and never noticed.
    target_link_libraries(logo_core logo_devices m)
    target_link_libraries(logo_devices logo_core)

    # Allow LOGO_OP_STACK_DEPTH to be set via CMake cache variable
    if(DEFINED LOGO_OP_STACK_DEPTH)
        target_compile_definitions(logo_core PUBLIC MAX_OP_STACK_DEPTH=${LOGO_OP_STACK_DEPTH})
    endif()

    # The memory-tier sizes, wired here too so a board's arena and editor
    # budget can be modelled on the host. Without these the cache variable is
    # accepted and silently ignored, and every arena size measures the same.
    if(DEFINED LOGO_MEMORY_SIZE)
        target_compile_definitions(logo_core PUBLIC LOGO_MEMORY_SIZE=${LOGO_MEMORY_SIZE})
    endif()
    if(DEFINED LOGO_EDITOR_BUFFER_SIZE)
        target_compile_definitions(logo_core PUBLIC LOGO_EDITOR_BUFFER_SIZE=${LOGO_EDITOR_BUFFER_SIZE})
    endif()

    # Include the tests subdirectory
    add_subdirectory(tests)
endif()

# Reusable serial sessions are hosted code only. Firmware keeps its existing
# entry point and memory layout. Consumers explicitly link this target.
if(BUILD_FOR_HOST OR BUILD_TESTING)
    # mklfsimg: build a LittleFS backup image from a host directory tree. Only
    # needs the shared backup code + littlefs, all bundled in logo_devices.
    add_executable(mklfsimg
        tools/mklfsimg.c
        tools/mklfsimg_lib.c
    )
    target_link_libraries(mklfsimg logo_devices)
    target_include_directories(mklfsimg PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/tools
    )

    add_library(logo_session
        devices/host/host_session.c
        devices/host/host_batch.c
    )
    target_include_directories(logo_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(logo_session PUBLIC logo_core logo_devices m)
endif()

# The Emscripten compiler uses its in-memory filesystem when enabled.
if(BUILD_FOR_HOST AND (UNIX OR MINGW) AND (NOT EMSCRIPTEN OR LOGO_BUILD_WASM_COMPILER))
    set(embedded_runtime "${CMAKE_CURRENT_BINARY_DIR}/embedded_runtime.h")
    add_custom_command(
        OUTPUT "${embedded_runtime}"
        COMMAND ${CMAKE_COMMAND} "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
                "-DOUTPUT=${embedded_runtime}" -P "${CMAKE_CURRENT_SOURCE_DIR}/compiler/embed_runtime.cmake"
        DEPENDS LICENSE core/format_number_impl.h core/n_number_impl.h
                compiler/runtime.h compiler/embed_runtime.cmake
                third_party/pcg/pcg32_impl.h third_party/pcg/LICENSE-MIT.txt
        VERBATIM
    )
    set(embedded_compact_runtime "${CMAKE_CURRENT_BINARY_DIR}/embedded_compact_runtime.h")
    add_custom_command(
        OUTPUT "${embedded_compact_runtime}"
        COMMAND ${CMAKE_COMMAND} "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" -DCOMPACT=ON
                "-DOUTPUT=${embedded_compact_runtime}" -P "${CMAKE_CURRENT_SOURCE_DIR}/compiler/embed_runtime.cmake"
        DEPENDS LICENSE compiler/compact_runtime.h compiler/embed_runtime.cmake
        VERBATIM
    )
    set(embedded_js_runtime "${CMAKE_CURRENT_BINARY_DIR}/embedded_js_runtime.h")
    add_custom_command(
        OUTPUT "${embedded_js_runtime}"
        COMMAND ${CMAKE_COMMAND} "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" -DJS=ON
                "-DOUTPUT=${embedded_js_runtime}" -P "${CMAKE_CURRENT_SOURCE_DIR}/compiler/embed_runtime.cmake"
        DEPENDS LICENSE compiler/js_runtime.mjs compiler/embed_runtime.cmake
        VERBATIM
    )
    add_executable(logoc compiler/main.c compiler/frontend.c compiler/emit.c compiler/compact.c
                   compiler/js_emit.c "${embedded_runtime}" "${embedded_compact_runtime}" "${embedded_js_runtime}")
    target_include_directories(logoc PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(logoc PRIVATE logo_core logo_devices m)
    if(MINGW)
        target_link_options(logoc PRIVATE -municode)
    endif()
    if(EMSCRIPTEN)
        set_target_properties(logoc PROPERTIES SUFFIX ".mjs")
        configure_file(compiler/compiler-worker.mjs compiler-worker.mjs COPYONLY)
        configure_file(compiler/compile-logo.mjs compile-logo.mjs COPYONLY)
        set(export_page "${CMAKE_CURRENT_BINARY_DIR}/browser-export")
        set(export_sources "${CMAKE_CURRENT_SOURCE_DIR}/examples/compiler/browser-export")
        add_custom_target(logo-browser-export
            COMMAND ${CMAKE_COMMAND} -E make_directory "${export_page}/runtime"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${export_sources}/index.html" "${export_sources}/app.mjs" "${export_sources}/styles.css"
                    "${export_page}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_BINARY_DIR}/compile-logo.mjs" "${CMAKE_CURRENT_BINARY_DIR}/compiler-worker.mjs"
                    "$<TARGET_FILE:logoc>" "$<TARGET_FILE_DIR:logoc>/logoc.wasm" "${export_page}/runtime"
            DEPENDS logoc
            COMMENT "Stage the Logo editor and its local compiler in browser-export"
            VERBATIM
        )
        target_link_options(logoc PRIVATE
            "-sMODULARIZE=1" "-sEXPORT_ES6=1" "-sEXPORT_NAME=createLogoc"
            "-sENVIRONMENT=web,worker,node" "-sDYNAMIC_EXECUTION=0"
            "-sALLOW_MEMORY_GROWTH=0" "-sINITIAL_MEMORY=33554432" "-sSTACK_SIZE=1048576"
            "-sEXPORTED_RUNTIME_METHODS=callMain,FS")
    endif()
endif()

# The optional CrispLib host integration uses sources from the caller's SDK checkout.
if(BUILD_FOR_HOST AND CRISPLIB_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_ROOT}/bindings/logo/interpreter.c" "${CRISPLIB_ROOT}/c/core/crc16.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO=1)
endif()

if(BUILD_FOR_HOST AND CRISPLIB_SEARCH_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_SEARCH_ROOT}/bindings/logo/search-interpreter.c" "${CRISPLIB_SEARCH_ROOT}/c/core/search.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_SEARCH_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_SEARCH=1)
endif()

if(BUILD_FOR_HOST AND CRISPLIB_SORT_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_SORT_ROOT}/bindings/logo/sort-interpreter.c" "${CRISPLIB_SORT_ROOT}/c/core/sort.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_SORT_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_SORT=1)
endif()

if(BUILD_FOR_HOST AND CRISPLIB_PRNG_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_PRNG_ROOT}/bindings/logo/prng-interpreter.c" "${CRISPLIB_PRNG_ROOT}/c/core/prng.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_PRNG_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_PRNG=1)
endif()

if(BUILD_FOR_HOST AND CRISPLIB_HEX_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_HEX_ROOT}/bindings/logo/hex-interpreter.c" "${CRISPLIB_HEX_ROOT}/c/core/hex.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_HEX_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_HEX=1)
endif()

if((BUILD_FOR_HOST OR BUILD_TESTING) AND CRISPLIB_JSON_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_JSON_ROOT}/bindings/logo/json-interpreter.c" "${CRISPLIB_JSON_ROOT}/c/core/json.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_JSON_ROOT}" "${CRISPLIB_JSON_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_JSON=1)
endif()

if((BUILD_FOR_HOST OR BUILD_TESTING) AND CRISPLIB_INI_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_INI_ROOT}/bindings/logo/ini-interpreter.c" "${CRISPLIB_INI_ROOT}/c/core/ini.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_INI_ROOT}" "${CRISPLIB_INI_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_INI=1)
endif()
if((BUILD_FOR_HOST OR BUILD_TESTING) AND CRISPLIB_BASE64_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_BASE64_ROOT}/bindings/logo/base64-interpreter.c" "${CRISPLIB_BASE64_ROOT}/c/core/base64.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_BASE64_ROOT}" "${CRISPLIB_BASE64_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_BASE64=1)
endif()

if((BUILD_FOR_HOST OR BUILD_TESTING) AND CRISPLIB_Q8_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_Q8_ROOT}/bindings/logo/q8-interpreter.c" "${CRISPLIB_Q8_ROOT}/c/core/q8.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_Q8_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_Q8=1)
endif()

if((BUILD_FOR_HOST OR BUILD_TESTING) AND CRISPLIB_CRC8_ROOT)
    target_sources(logo_core PRIVATE
        "${CRISPLIB_CRC8_ROOT}/bindings/logo/crc8-interpreter.c" "${CRISPLIB_CRC8_ROOT}/c/core/crc8.c")
    target_include_directories(logo_core PRIVATE "${CRISPLIB_CRC8_ROOT}/include")
    target_compile_definitions(logo_core PUBLIC CRISPLIB_LOGO_CRC8=1)
endif()
