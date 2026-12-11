cmake_minimum_required(VERSION 3.16)
project(iptv_receiver_build_v1 LANGUAGES CXX)

# HANDOFF.md section 7: C++17, CMake, CTest.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

# Common: receiver log (ARCH-28, design/api/log-format.md).
add_library(rx_common STATIC src/common/log.cpp src/common/control_loop.cpp)
target_include_directories(rx_common PUBLIC src)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0)
target_link_libraries(rx_common PUBLIC Threads::Threads PkgConfig::GLIB)

# Platform / PAL: software DEMUX, live input section filters (ARCH-13, ARCH-29).
add_library(rx_demux STATIC src/demux/crc32.cpp src/demux/live_demux.cpp src/demux/playback_demux.cpp)
target_link_libraries(rx_demux PUBLIC rx_common)

# Middleware / AL: PSI parser (ARCH-07).
add_library(rx_psi STATIC src/psi/psi_parser.cpp)
target_link_libraries(rx_psi PUBLIC rx_common)

# Platform / PAL: CA SDK (ARCH-15, ARCH-24). Needs OpenSSL and an Argon2id
# backend: OpenSSL 3.2+ or libargon2 (HANDOFF.md section 7, item 2).
find_package(OpenSSL REQUIRED)
set(RX_KDF_BACKEND "")
if(OPENSSL_VERSION VERSION_GREATER_EQUAL "3.2")
  set(RX_KDF_BACKEND RX_KDF_OPENSSL)
else()
  find_path(ARGON2_INCLUDE_DIR argon2.h)
  find_library(ARGON2_LIBRARY argon2)
  if(ARGON2_INCLUDE_DIR AND ARGON2_LIBRARY)
    set(RX_KDF_BACKEND RX_KDF_LIBARGON2)
  endif()
endif()

if(RX_KDF_BACKEND)
  message(STATUS "CA SDK: Argon2id backend ${RX_KDF_BACKEND}")
  add_library(rx_ca STATIC src/ca/argon2id_kdf.cpp src/ca/ca_sdk.cpp)
  target_link_libraries(rx_ca PUBLIC rx_common OpenSSL::Crypto)
  target_compile_definitions(rx_ca PRIVATE ${RX_KDF_BACKEND})
  if(RX_KDF_BACKEND STREQUAL "RX_KDF_LIBARGON2")
    target_include_directories(rx_ca PRIVATE ${ARGON2_INCLUDE_DIR})
    target_link_libraries(rx_ca PRIVATE ${ARGON2_LIBRARY})
  endif()
else()
  message(WARNING "CA SDK not built: OpenSSL ${OPENSSL_VERSION} has no Argon2id and libargon2 "
                  "(header argon2.h) was not found. Install libargon2-dev.")
endif()

# Middleware / AL: Media Player, timeshift buffer and index (ARCH-11).
add_library(rx_buffer STATIC src/player/timeshift_buffer.cpp)
target_include_directories(rx_buffer PUBLIC src)
target_link_libraries(rx_buffer PUBLIC Threads::Threads)

# Platform / PAL: media pipeline adapter (ARCH-14) on GStreamer.
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0 gstreamer-app-1.0)
add_library(rx_pipeline STATIC src/pipeline/media_pipeline.cpp)
target_include_directories(rx_pipeline PUBLIC src)
target_link_libraries(rx_pipeline PUBLIC rx_common PRIVATE PkgConfig::GST)

# Middleware / AL: Media Player (ARCH-10).
add_library(rx_player STATIC src/player/media_player.cpp)
target_link_libraries(rx_player PUBLIC rx_buffer rx_pipeline rx_demux rx_common)

# Platform / PAL: DTV SDK IP input (ARCH-12).
add_library(rx_input STATIC src/input/ip_input.cpp)
target_link_libraries(rx_input PUBLIC rx_common)

# Middleware / AL: RTSP client (ARCH-06, protocol part).
add_library(rx_rtsp STATIC src/rtsp/rtsp_client.cpp)
target_link_libraries(rx_rtsp PUBLIC rx_common)

# Middleware / AL: configuration loader (ARCH-09).
pkg_check_modules(JSONGLIB REQUIRED IMPORTED_TARGET json-glib-1.0)
add_library(rx_config STATIC src/config/config.cpp)
target_include_directories(rx_config PUBLIC src)
target_link_libraries(rx_config PUBLIC PkgConfig::JSONGLIB PkgConfig::GLIB)

# Middleware / AL: service and EPG manager (ARCH-04), REST over libsoup 3.
pkg_check_modules(SOUP REQUIRED IMPORTED_TARGET libsoup-3.0)
add_library(rx_sem STATIC src/sem/service_epg.cpp)
target_link_libraries(rx_sem PUBLIC rx_common PkgConfig::JSONGLIB PRIVATE PkgConfig::SOUP)

# JSON value of the WebSocket API messages.
add_library(rx_json STATIC src/common/json.cpp)
target_link_libraries(rx_json PUBLIC rx_common PkgConfig::JSONGLIB)

# AL: CA control (ARCH-08) and the Zapper / state machine (ARCH-05, ARCH-06).
if(TARGET rx_ca)
  add_library(rx_zapper STATIC src/ca/ca_control.cpp src/zapper/zapper.cpp)
  target_link_libraries(rx_zapper PUBLIC rx_ca rx_sem rx_player rx_input rx_rtsp rx_psi rx_config rx_json rx_demux)
  # AL: Web API server (ARCH-03), libsoup 3 HTTP + WebSocket.
  add_library(rx_webapi STATIC src/webapi/web_api_server.cpp)
  target_link_libraries(rx_webapi PUBLIC rx_zapper PRIVATE PkgConfig::SOUP)

  # Application: wiring (receiver_app) and main program; the Native Shell
  # (ARCH-02) when GTK 3 and WebKit2GTK 4.1 are found.
  add_library(rx_app STATIC src/app/receiver_app.cpp)
  target_link_libraries(rx_app PUBLIC rx_webapi)
  pkg_check_modules(SHELL IMPORTED_TARGET gtk+-3.0 webkit2gtk-4.1)
  foreach(variant rx_receiver rx_receiver_test)
    add_executable(${variant} src/app/main.cpp)
    target_link_libraries(${variant} PRIVATE rx_app PkgConfig::GST)
    target_compile_definitions(${variant} PRIVATE RX_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/webui")
    if(SHELL_FOUND)
      target_sources(${variant} PRIVATE src/shell/native_shell.cpp)
      target_compile_definitions(${variant} PRIVATE RX_HAVE_SHELL=1)
      target_link_libraries(${variant} PRIVATE PkgConfig::SHELL)
    endif()
  endforeach()
  # Test build (player-api.md section 8: MP BUFFER, buffer dump; test.* config fields).
  target_compile_definitions(rx_receiver_test PRIVATE RX_TEST_BUILD=1)
endif()

enable_testing()

# Test media (needs ffmpeg): small clear TS used by the component tests.
set(RX_TEST_TS ${CMAKE_BINARY_DIR}/media/small.ts)
set(RX_PLAYER_TS ${CMAKE_BINARY_DIR}/media/player.ts)
add_test(NAME media_setup COMMAND bash -c
         "mkdir -p ${CMAKE_BINARY_DIR}/media && (test -s ${RX_TEST_TS} || ${CMAKE_SOURCE_DIR}/tools/make_test_media.sh ${RX_TEST_TS} 3 320x240) && (test -s ${RX_PLAYER_TS} || ${CMAKE_SOURCE_DIR}/tools/make_test_media.sh ${RX_PLAYER_TS} 12 320x240)")
set_tests_properties(media_setup PROPERTIES FIXTURES_SETUP media)

foreach(t test_crc32 test_live_demux test_psi_parser test_demux_psi test_playback_demux)
  add_executable(${t} tests/${t}.cpp)
  target_include_directories(${t} PRIVATE tests)
  target_link_libraries(${t} PRIVATE rx_demux rx_psi)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

if(TARGET rx_ca)
  add_executable(test_ca_sdk tests/test_ca_sdk.cpp)
  target_include_directories(test_ca_sdk PRIVATE tests)
  target_link_libraries(test_ca_sdk PRIVATE rx_ca)
  add_test(NAME test_ca_sdk COMMAND test_ca_sdk)
endif()

add_executable(test_timeshift_buffer tests/test_timeshift_buffer.cpp)
target_include_directories(test_timeshift_buffer PRIVATE tests)
target_link_libraries(test_timeshift_buffer PRIVATE rx_buffer)
add_test(NAME test_timeshift_buffer COMMAND test_timeshift_buffer)

add_executable(test_media_pipeline tests/test_media_pipeline.cpp)
target_include_directories(test_media_pipeline PRIVATE tests)
target_link_libraries(test_media_pipeline PRIVATE rx_pipeline rx_demux)
add_test(NAME test_media_pipeline COMMAND test_media_pipeline ${RX_TEST_TS})
set_tests_properties(test_media_pipeline PROPERTIES FIXTURES_REQUIRED media TIMEOUT 60
                     ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")  # GStreamer keeps global registry allocations

add_executable(test_media_player tests/test_media_player.cpp)
target_include_directories(test_media_player PRIVATE tests)
target_link_libraries(test_media_player PRIVATE rx_player)
add_test(NAME test_media_player COMMAND test_media_player ${RX_PLAYER_TS})
set_tests_properties(test_media_player PROPERTIES FIXTURES_REQUIRED media TIMEOUT 90
                     ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")

add_executable(test_ip_input tests/test_ip_input.cpp)
target_include_directories(test_ip_input PRIVATE tests)
target_link_libraries(test_ip_input PRIVATE rx_input)
add_test(NAME test_ip_input COMMAND test_ip_input)

add_executable(test_rtsp_client tests/test_rtsp_client.cpp)
target_include_directories(test_rtsp_client PRIVATE tests)
target_link_libraries(test_rtsp_client PRIVATE rx_rtsp)
add_test(NAME test_rtsp_client COMMAND test_rtsp_client)

add_executable(test_config tests/test_config.cpp)
target_include_directories(test_config PRIVATE tests)
target_link_libraries(test_config PRIVATE rx_config)
add_test(NAME test_config COMMAND test_config)

add_executable(test_service_epg tests/test_service_epg.cpp)
target_include_directories(test_service_epg PRIVATE tests)
target_link_libraries(test_service_epg PRIVATE rx_sem)
add_test(NAME test_service_epg COMMAND test_service_epg)

if(TARGET rx_zapper)
  add_executable(test_ca_control tests/test_ca_control.cpp)
  target_include_directories(test_ca_control PRIVATE tests)
  target_link_libraries(test_ca_control PRIVATE rx_zapper)
  add_test(NAME test_ca_control COMMAND test_ca_control)
endif()

add_executable(test_json tests/test_json.cpp)
target_include_directories(test_json PRIVATE tests)
target_link_libraries(test_json PRIVATE rx_json)
add_test(NAME test_json COMMAND test_json)

# Integration tests (Python, pytest): headless receiver against the simulated
# headend. Need the test media (fixture media_setup) and Python 3 with pytest,
# cryptography and argon2-cffi.
find_package(Python3 COMPONENTS Interpreter)
if(TARGET rx_receiver_test AND Python3_FOUND)
  add_test(NAME media_services
           COMMAND sh -c "for s in 'svc101 eng,srp' 'svc102 srp' 'svc103 none'; do set -- $s; [ -f media/$1.ts ] || ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_test_media.sh media/$1.ts 30 640x360 $2 || exit 1; done"
           WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
  set_tests_properties(media_services PROPERTIES FIXTURES_SETUP services_media TIMEOUT 600)
  add_test(NAME integration
           COMMAND ${Python3_EXECUTABLE} -m pytest -q ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests/integration)
  set_tests_properties(integration PROPERTIES FIXTURES_REQUIRED services_media TIMEOUT 1800 LABELS integration
                       ENVIRONMENT "RX_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}")
endif()
