cmake_minimum_required(VERSION 3.21)

project(ContestLogger
    VERSION 0.2.3
    DESCRIPTION "Cross-platform amateur radio contest logger"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Widgets Sql Network SerialPort LinguistTools)
find_package(yaml-cpp CONFIG REQUIRED)

option(LOGGER_ENABLE_HAMLIB "Build Hamlib radio and CW support when available" ON)
if(LOGGER_ENABLE_HAMLIB)
    find_path(HAMLIB_INCLUDE_DIR hamlib/rig.h)
    find_library(HAMLIB_LIBRARY NAMES hamlib)
endif()
option(LOGGER_REQUIRE_HAMLIB
    "Fail configuration unless Hamlib is available" OFF)
if(LOGGER_REQUIRE_HAMLIB AND
        NOT (LOGGER_ENABLE_HAMLIB AND HAMLIB_INCLUDE_DIR AND HAMLIB_LIBRARY))
    message(FATAL_ERROR
        "LOGGER_REQUIRE_HAMLIB is ON, but Hamlib is disabled or unavailable. "
        "Enable LOGGER_ENABLE_HAMLIB and install the Hamlib development package "
        "(or use vcpkg), or set HAMLIB_INCLUDE_DIR and HAMLIB_LIBRARY.")
endif()

option(LOGGER_ENABLE_RTTY_AUDIO "Enable PortAudio for native RTTY" ON)
option(LOGGER_ENABLE_RTTY_CODEC2 "Enable the codec2 RTTY decoder when available" ON)
option(LOGGER_REQUIRE_RTTY_AUDIO "Fail configuration unless PortAudio is available" OFF)
option(LOGGER_REQUIRE_RTTY_CODEC2 "Fail configuration unless codec2 and libsamplerate are available" OFF)
find_package(Threads REQUIRED)
if(LOGGER_ENABLE_RTTY_AUDIO)
    find_path(PORTAUDIO_INCLUDE_DIR portaudio.h)
    find_library(PORTAUDIO_LIBRARY NAMES portaudio portaudio_static)
endif()
if(LOGGER_ENABLE_RTTY_CODEC2)
    find_path(CODEC2_INCLUDE_DIR codec2/fsk.h)
    find_library(CODEC2_LIBRARY NAMES codec2)
    find_path(SAMPLERATE_INCLUDE_DIR samplerate.h)
    find_library(SAMPLERATE_LIBRARY NAMES samplerate)
endif()
if(LOGGER_REQUIRE_RTTY_AUDIO AND
        NOT (LOGGER_ENABLE_RTTY_AUDIO AND PORTAUDIO_INCLUDE_DIR AND PORTAUDIO_LIBRARY))
    message(FATAL_ERROR
        "LOGGER_REQUIRE_RTTY_AUDIO is ON, but PortAudio is disabled or unavailable.")
endif()
if(LOGGER_REQUIRE_RTTY_CODEC2 AND
        NOT (LOGGER_ENABLE_RTTY_CODEC2 AND CODEC2_INCLUDE_DIR AND CODEC2_LIBRARY
             AND SAMPLERATE_INCLUDE_DIR AND SAMPLERATE_LIBRARY))
    message(FATAL_ERROR
        "LOGGER_REQUIRE_RTTY_CODEC2 is ON, but codec2 or libsamplerate is disabled or unavailable.")
endif()

add_library(logger_rtty STATIC
    src/rtty/rtty_afsk_waveform.cpp
    src/rtty/rtty_audio_input.cpp
    src/rtty/rtty_audio_output.cpp
    src/rtty/rtty_audio_receiver.cpp
    src/rtty/rtty_audio_transmitter.cpp
    src/rtty/rtty_baudot.cpp
    src/rtty/rtty_decoder.cpp
    src/rtty/rtty_fsk_frame.cpp
    src/rtty/rtty_fsk_line_transmitter.cpp
    src/rtty/rtty_fsk_serial_line.cpp
    src/rtty/rtty_fsk_diddle_queue.cpp
    src/rtty/rtty_fsk_uart_transmitter.cpp
    third_party/gtty/core/baudot.cpp
    third_party/gtty/core/modem/correlator_demod.cpp
    third_party/gtty/core/modem/matched_filter_demod.cpp
    third_party/gtty/core/modem/ml_demod.cpp
    third_party/gtty/core/modem/rtty_modulator.cpp
)
target_include_directories(logger_rtty
    PUBLIC include
    PRIVATE third_party/gtty
)
target_link_libraries(logger_rtty PRIVATE Threads::Threads)
if(LOGGER_ENABLE_RTTY_CODEC2 AND CODEC2_INCLUDE_DIR AND CODEC2_LIBRARY
        AND SAMPLERATE_INCLUDE_DIR AND SAMPLERATE_LIBRARY)
    target_sources(logger_rtty PRIVATE
        third_party/gtty/core/dsp/resampler.cpp
        third_party/gtty/core/modem/codec2_demod.cpp
    )
    target_include_directories(logger_rtty PRIVATE ${CODEC2_INCLUDE_DIR} ${SAMPLERATE_INCLUDE_DIR}
        third_party/gtty/core/modem/codec2_compat)
    target_link_libraries(logger_rtty PRIVATE ${CODEC2_LIBRARY} ${SAMPLERATE_LIBRARY})
    target_compile_definitions(logger_rtty PRIVATE LOGGER_WITH_RTTY_CODEC2 GTTY_HAVE_CODEC2)
else()
    message(STATUS "RTTY codec2 decoder unavailable: codec2 or libsamplerate disabled or not found")
endif()
if(MSVC)
    target_compile_definitions(logger_rtty PRIVATE _USE_MATH_DEFINES)
endif()
if(LOGGER_ENABLE_RTTY_AUDIO AND PORTAUDIO_INCLUDE_DIR AND PORTAUDIO_LIBRARY)
    target_compile_definitions(logger_rtty PRIVATE LOGGER_WITH_PORTAUDIO)
    target_include_directories(logger_rtty PRIVATE ${PORTAUDIO_INCLUDE_DIR})
    target_link_libraries(logger_rtty PRIVATE ${PORTAUDIO_LIBRARY})
else()
    message(STATUS "Native RTTY audio unavailable: PortAudio disabled or not found")
endif()

add_library(logger_core
    include/logger/cluster/dx_cluster_service.h
    include/logger/contest/contest_definition_loader.h
    include/logger/contest/contest_engine.h
    include/logger/contest/qtc_service.h
    include/logger/cw/cw_keyer_service.h
    include/logger/data/log_exporter.h
    include/logger/data/application_data.h
    include/logger/data/log_importer.h
    include/logger/data/central_repository.h
    include/logger/data/support_data_parser.h
    include/logger/network/sync_server.h
    include/logger/network/sync_client.h
    include/logger/network/station_presence.h
    include/logger/network/sync_consistency.h
    include/logger/network/secret_store.h
    include/logger/network/n1mm_udp_broadcaster.h
    include/logger/network/gtty_client.h
    include/logger/network/online_scoreboard.h
    include/logger/network/online_score_publisher.h
    include/logger/radio/otrsp_service.h
    include/logger/radio/radio_service.h
    include/logger/radio/band_plan.h
    include/logger/ui/operator_dialog.h
    include/logger/ui/new_log_dialog.h
    src/contest/contest_definition_loader.cpp
    src/contest/contest_engine.cpp
    src/contest/qtc_service.cpp
    src/cw/cw_keyer_service.cpp
    src/data/log_exporter.cpp
    src/data/application_data.cpp
    src/data/log_importer.cpp
    src/data/central_repository.cpp
    src/data/support_data_parser.cpp
    src/network/sync_server.cpp
    src/network/sync_client.cpp
    src/network/secret_store.cpp
    src/network/n1mm_udp_broadcaster.cpp
    src/network/gtty_client.cpp
    src/network/online_scoreboard.cpp
    src/network/online_score_publisher.cpp
    src/cluster/dx_cluster_service.cpp
    src/radio/otrsp_service.cpp
    src/data/sqlite_repository.cpp
    src/radio/radio_service.cpp
    src/radio/band_plan.cpp
    src/serial/serial_port_reservation.cpp
    src/serial/rtty_fsk_serial_port.cpp
    src/serial/rtty_fsk_uart_port.cpp
    src/rtty/rtty_tx_session.cpp
    src/rtty/rtty_tx_gate.cpp
    src/rtty/rtty_tx_safety_guard.cpp
    src/ui/operator_dialog.cpp
    src/ui/new_log_dialog.cpp
)
target_include_directories(logger_core PUBLIC include)
target_link_libraries(logger_core
    PUBLIC
        Qt6::Core
        Qt6::Sql
        Qt6::Widgets
        Qt6::Network
        Qt6::SerialPort
        yaml-cpp::yaml-cpp
    PRIVATE
        logger_rtty
)
if(WIN32)
    target_link_libraries(logger_core PRIVATE Advapi32)
endif()
if(LOGGER_ENABLE_HAMLIB AND HAMLIB_INCLUDE_DIR AND HAMLIB_LIBRARY)
    target_compile_definitions(logger_core PUBLIC LOGGER_WITH_HAMLIB)
    target_include_directories(logger_core PRIVATE ${HAMLIB_INCLUDE_DIR})
    target_link_libraries(logger_core PRIVATE ${HAMLIB_LIBRARY})
endif()

add_library(logger_ui STATIC
    include/logger/ui/appearance_dialog.h
    include/logger/ui/appearance_panel.h
    include/logger/ui/appearance_settings.h
    include/logger/ui/appearance_style.h
    include/logger/ui/main_window.h
    include/logger/ui/native_rtty_panels.h
    include/logger/ui/native_rtty_dialog.h
    include/logger/ui/native_rtty_settings.h
    include/logger/ui/native_rtty_tx_dialog.h
    include/logger/ui/otrsp_config_dialog.h
    include/logger/ui/qtc_dialog.h
    src/ui/main_window.cpp
    src/ui/native_rtty_panels.cpp
    src/ui/native_rtty_dialog.cpp
    src/ui/native_rtty_settings.cpp
    src/ui/native_rtty_tx_dialog.cpp
    src/ui/otrsp_config_dialog.cpp
    src/ui/appearance_dialog.cpp
    src/ui/appearance_panel.cpp
    src/ui/appearance_settings.cpp
    src/ui/appearance_style.cpp
    src/ui/qtc_dialog.cpp
    resources/contests.qrc
)
target_link_libraries(logger_ui PUBLIC logger_core)
target_compile_definitions(logger_ui PRIVATE
    CONTEST_LOGGER_VERSION="${PROJECT_VERSION}")

add_executable(contest_logger
    src/main.cpp
)
target_link_libraries(contest_logger PRIVATE logger_ui)
target_compile_definitions(contest_logger PRIVATE
    CONTEST_LOGGER_VERSION="${PROJECT_VERSION}")
qt_add_translations(contest_logger
    TS_FILES translations/contest_logger_pl.ts
    RESOURCE_PREFIX "/i18n"
    SOURCES src/main.cpp src/ui/main_window.cpp src/ui/qtc_dialog.cpp src/ui/native_rtty_panels.cpp
            src/ui/native_rtty_dialog.cpp src/ui/native_rtty_settings.cpp src/ui/native_rtty_tx_dialog.cpp
            src/ui/appearance_dialog.cpp src/ui/appearance_panel.cpp src/ui/appearance_settings.cpp
            src/network/online_scoreboard.cpp src/network/online_score_publisher.cpp
            src/network/gtty_client.cpp
            src/ui/new_log_dialog.cpp src/ui/operator_dialog.cpp
            src/ui/otrsp_config_dialog.cpp
            include/logger/ui/appearance_dialog.h include/logger/ui/appearance_panel.h
            include/logger/ui/appearance_settings.h
            include/logger/ui/main_window.h include/logger/ui/qtc_dialog.h include/logger/ui/native_rtty_panels.h
            include/logger/ui/native_rtty_dialog.h include/logger/ui/native_rtty_settings.h
            include/logger/ui/native_rtty_tx_dialog.h
            include/logger/ui/new_log_dialog.h include/logger/ui/operator_dialog.h
            include/logger/ui/otrsp_config_dialog.h
            include/logger/network/gtty_client.h
)

add_executable(contest_logger_server
    src/server_main.cpp
)
target_link_libraries(contest_logger_server PRIVATE logger_core)

option(CONTEST_LOGGER_BUILD_DOC_TOOLS
    "Build the tool that regenerates documentation screenshots" OFF)
if(CONTEST_LOGGER_BUILD_DOC_TOOLS)
    add_executable(doc_screenshots tools/doc_screenshots.cpp)
    target_link_libraries(doc_screenshots PRIVATE logger_ui)
endif()

if(WIN32)
    set(_contest_logger_runtime_dirs)
    if(VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
        list(APPEND _contest_logger_runtime_dirs
            "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
    endif()
    if(HAMLIB_RUNTIME_DIR)
        list(APPEND _contest_logger_runtime_dirs "${HAMLIB_RUNTIME_DIR}")
    endif()
    install(TARGETS contest_logger
        RUNTIME DESTINATION bin
        RUNTIME_DEPENDENCY_SET contest_logger_runtime
    )
    if(_contest_logger_runtime_dirs)
        install(RUNTIME_DEPENDENCY_SET contest_logger_runtime
            RUNTIME DESTINATION bin
            DIRECTORIES ${_contest_logger_runtime_dirs}
            PRE_EXCLUDE_REGEXES "api-ms-" "ext-ms-"
            POST_EXCLUDE_REGEXES
                ".*[/\\\\]Windows[/\\\\]System32[/\\\\].*"
        )
    else()
        install(RUNTIME_DEPENDENCY_SET contest_logger_runtime
            RUNTIME DESTINATION bin
            PRE_EXCLUDE_REGEXES "api-ms-" "ext-ms-"
            POST_EXCLUDE_REGEXES
                ".*[/\\\\]Windows[/\\\\]System32[/\\\\].*"
        )
    endif()
    install(TARGETS contest_logger_server
        RUNTIME DESTINATION bin
        RUNTIME_DEPENDENCY_SET contest_logger_runtime
    )
else()
    install(TARGETS contest_logger
        RUNTIME DESTINATION bin
    )
    install(TARGETS contest_logger_server
        RUNTIME DESTINATION bin
    )
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES resources/contest-logger.desktop
        DESTINATION share/applications
    )
    install(FILES resources/contest-logger.svg
        DESTINATION share/icons/hicolor/scalable/apps
    )
endif()
install(DIRECTORY contests/examples/
    DESTINATION share/contest-logger/contests
)
install(FILES README.md README.en.md CHANGELOG.md TODO.md
    FUNKCJONALNOSCI.md FEATURES.md LICENSE
    DESTINATION share/doc/contest-logger
)
install(FILES third_party/gtty/README.md
    DESTINATION share/doc/contest-logger/third-party/gtty
)
install(DIRECTORY docs/
    DESTINATION share/doc/contest-logger/docs
)
install(DIRECTORY docs_en/
    DESTINATION share/doc/contest-logger/docs_en
)

set(CPACK_PACKAGE_NAME "ContestLogger")
set(CPACK_PACKAGE_VENDOR "Contest Logger contributors")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Cross-platform amateur radio contest logger")
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR "TGZ")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_PACKAGE_CONTACT "Contest Logger contributors" CACHE STRING
        "Package maintainer (prefer Name <email>)")
    set(CPACK_DEBIAN_PACKAGE_NAME "contest-logger")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_SECTION "hamradio")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # Qt loads the SQL driver and platform plugins dynamically.
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt6sql6-sqlite, qt6-qpa-plugins")
    set(CPACK_RPM_PACKAGE_NAME "contest-logger")
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-only")
    set(CPACK_RPM_PACKAGE_GROUP "Applications/Communications")
    set(CPACK_RPM_PACKAGE_AUTOREQ ON)
    set(CPACK_RPM_PACKAGE_REQUIRES "qt6-qtbase")
endif()
include(CPack)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(_contest_logger_build_testing_default OFF)
else()
    set(_contest_logger_build_testing_default ON)
endif()
option(BUILD_TESTING
    "Build the testing tree."
    ${_contest_logger_build_testing_default}
)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Test)

    add_executable(rtty_tests
        tests/test_rtty_decoder.cpp
    )
    target_include_directories(rtty_tests PRIVATE third_party/gtty)
    target_link_libraries(rtty_tests PRIVATE logger_rtty Qt6::Test)
    if(MSVC)
        target_compile_definitions(rtty_tests PRIVATE _USE_MATH_DEFINES)
    endif()
    add_test(NAME rtty_tests COMMAND rtty_tests)

    add_executable(rtty_afsk_tests tests/test_rtty_afsk_waveform.cpp)
    target_link_libraries(rtty_afsk_tests PRIVATE logger_rtty Qt6::Test)
    add_test(NAME rtty_afsk_tests COMMAND rtty_afsk_tests)

    add_executable(rtty_fsk_tests tests/test_rtty_fsk_frame.cpp)
    target_link_libraries(rtty_fsk_tests PRIVATE logger_rtty Qt6::Test)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(rtty_fsk_tests PRIVATE util)
    endif()
    add_test(NAME rtty_fsk_tests COMMAND rtty_fsk_tests)

    add_executable(rtty_output_tests
        tests/test_rtty_audio_output.cpp
        src/rtty/rtty_audio_output.cpp
        src/rtty/rtty_audio_input.cpp
    )
    target_include_directories(rtty_output_tests PRIVATE include third_party/gtty)
    target_link_libraries(rtty_output_tests PRIVATE Qt6::Test)
    if(LOGGER_ENABLE_RTTY_AUDIO AND PORTAUDIO_INCLUDE_DIR AND PORTAUDIO_LIBRARY)
        target_include_directories(rtty_output_tests PRIVATE ${PORTAUDIO_INCLUDE_DIR})
        target_compile_definitions(rtty_output_tests PRIVATE LOGGER_TEST_PORTAUDIO LOGGER_WITH_PORTAUDIO)
    else()
        target_compile_definitions(rtty_output_tests PRIVATE LOGGER_TEST_NO_PORTAUDIO)
    endif()
    add_test(NAME rtty_output_tests COMMAND rtty_output_tests)

    add_executable(rtty_transmitter_tests tests/test_rtty_audio_transmitter.cpp)
    target_link_libraries(rtty_transmitter_tests PRIVATE logger_rtty Qt6::Test)
    add_test(NAME rtty_transmitter_tests COMMAND rtty_transmitter_tests)

    add_executable(rtty_session_tests tests/test_rtty_afsk_session.cpp)
    target_link_libraries(rtty_session_tests PRIVATE logger_core Qt6::Test)
    add_test(NAME rtty_session_tests COMMAND rtty_session_tests)

    add_executable(rtty_audio_tests
        tests/test_rtty_audio_receiver.cpp
    )
    target_include_directories(rtty_audio_tests PRIVATE third_party/gtty src/rtty)
    target_link_libraries(rtty_audio_tests PRIVATE logger_rtty Qt6::Test)
    if(LOGGER_ENABLE_RTTY_AUDIO AND PORTAUDIO_INCLUDE_DIR AND PORTAUDIO_LIBRARY)
        target_compile_definitions(rtty_audio_tests PRIVATE LOGGER_TEST_PORTAUDIO)
    else()
        target_compile_definitions(rtty_audio_tests PRIVATE LOGGER_TEST_NO_PORTAUDIO)
    endif()
    if(MSVC)
        target_compile_definitions(rtty_audio_tests PRIVATE _USE_MATH_DEFINES)
    endif()
    add_test(NAME rtty_audio_tests COMMAND rtty_audio_tests)

    add_executable(logger_tests
        tests/test_sqlite_repository.cpp
    )
    add_executable(central_repository_tests
        tests/test_central_repository.cpp
    )
    add_executable(sync_server_tests
        tests/test_sync_server.cpp
    )
    add_executable(secret_store_tests
        tests/test_secret_store.cpp
    )
    add_executable(contest_tests
        tests/test_contest_definitions.cpp
    )
    add_executable(online_score_tests
        tests/test_online_score_publisher.cpp
    )
    target_link_libraries(online_score_tests PRIVATE logger_core Qt6::Test)
    add_test(NAME online_score_tests COMMAND online_score_tests)
    add_executable(radio_tests
        tests/test_radio_service.cpp
    )
    add_executable(otrsp_tests
        tests/test_otrsp_service.cpp
    )
    target_link_libraries(otrsp_tests PRIVATE logger_core Qt6::Test)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(otrsp_tests PRIVATE util)
    endif()
    add_test(NAME otrsp_tests COMMAND otrsp_tests)
    add_executable(band_plan_tests
        tests/test_band_plan.cpp
    )
    add_executable(cluster_tests
        tests/test_dx_cluster.cpp
    )
    add_executable(cw_tests
        tests/test_cw_keyer.cpp
    )
    add_executable(export_tests
        tests/test_log_exporter.cpp
    )
    add_executable(qtc_n1mm_tests
        tests/test_qtc_n1mm.cpp
    )
    add_executable(import_tests
        tests/test_log_importer.cpp
    )
    add_executable(support_data_tests
        tests/test_support_data_parser.cpp
    )
    add_executable(ui_tests
        tests/test_main_window_ui.cpp
    )
    add_executable(rtty_ui_tests
        tests/test_native_rtty_ui.cpp
    )
    target_include_directories(rtty_ui_tests PRIVATE third_party/gtty)
    target_link_libraries(rtty_ui_tests PRIVATE logger_ui Qt6::Test)
    if(NOT (LOGGER_ENABLE_RTTY_AUDIO AND PORTAUDIO_INCLUDE_DIR AND PORTAUDIO_LIBRARY))
        target_compile_definitions(rtty_ui_tests PRIVATE LOGGER_TEST_NO_PORTAUDIO)
    endif()
    if(MSVC)
        target_compile_definitions(rtty_ui_tests PRIVATE _USE_MATH_DEFINES)
    endif()
    add_test(NAME rtty_ui_tests COMMAND rtty_ui_tests)
    set_tests_properties(rtty_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(application_data_tests
        tests/test_application_data.cpp
    )
    target_link_libraries(application_data_tests PRIVATE logger_ui Qt6::Test)
    add_test(NAME application_data_tests COMMAND application_data_tests)
    set_tests_properties(application_data_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    target_link_libraries(ui_tests PRIVATE logger_ui Qt6::Test)
    qt_add_resources(ui_tests ui_test_translations
        PREFIX "/i18n"
        BASE "${CMAKE_CURRENT_BINARY_DIR}"
        FILES "${CMAKE_CURRENT_BINARY_DIR}/contest_logger_pl.qm"
    )
    target_compile_definitions(ui_tests PRIVATE
        CONTEST_LOGGER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(NAME ui_tests COMMAND ui_tests)
    set_tests_properties(ui_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    target_compile_definitions(contest_tests PRIVATE
        CONTEST_LOGGER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_compile_definitions(export_tests PRIVATE
        CONTEST_LOGGER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(logger_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(central_repository_tests PRIVATE logger_core Qt6::Test)
    target_compile_definitions(sync_server_tests PRIVATE
        SYNC_SERVER_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(sync_server_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(secret_store_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(contest_tests
        PRIVATE
            logger_core
            Qt6::Test
    )
    target_link_libraries(radio_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(band_plan_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(cluster_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(cw_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(export_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(qtc_n1mm_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(import_tests PRIVATE logger_core Qt6::Test)
    target_link_libraries(support_data_tests PRIVATE logger_core Qt6::Test)
    add_test(NAME logger_tests COMMAND logger_tests)
    add_test(NAME central_repository_tests COMMAND central_repository_tests)
    add_test(NAME sync_server_tests COMMAND sync_server_tests)
    add_test(NAME secret_store_tests COMMAND secret_store_tests)
    add_test(NAME contest_tests COMMAND contest_tests)
    add_test(NAME radio_tests COMMAND radio_tests)
    add_test(NAME band_plan_tests COMMAND band_plan_tests)
    add_test(NAME cluster_tests COMMAND cluster_tests)
    add_test(NAME cw_tests COMMAND cw_tests)
    add_test(NAME export_tests COMMAND export_tests)
    add_test(NAME qtc_n1mm_tests COMMAND qtc_n1mm_tests)
    add_test(NAME import_tests COMMAND import_tests)
    add_test(NAME support_data_tests COMMAND support_data_tests)
    set_tests_properties(logger_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(contest_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(cluster_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(cw_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(export_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(support_data_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()
