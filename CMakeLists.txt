cmake_minimum_required(VERSION 3.24)

project(Mist LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
  httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.18.7
)

FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG v3.12.0
)

FetchContent_MakeAvailable(httplib nlohmann_json)

find_package(OpenSSL REQUIRED)

add_library(mist_common
  src/common/base64.cpp
  src/common/crypto.cpp
  src/common/totp.cpp
)

target_include_directories(mist_common PUBLIC include)
target_link_libraries(mist_common PUBLIC OpenSSL::SSL OpenSSL::Crypto nlohmann_json::nlohmann_json)

add_executable(mist_server
  src/server/main.cpp
)

target_link_libraries(mist_server PRIVATE mist_common httplib::httplib)

add_library(mist_client_core
  src/client/client.cpp
)

target_link_libraries(mist_client_core PUBLIC mist_common httplib::httplib)

if(WIN32)
  target_link_libraries(mist_client_core PUBLIC crypt32)
endif()

add_executable(mist_client
  src/client/main.cpp
)

target_link_libraries(mist_client PRIVATE mist_client_core)

if(WIN32)
  if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
  endif()
  FetchContent_Declare(
    qrcodegen
    GIT_REPOSITORY https://github.com/nayuki/QR-Code-generator.git
    GIT_TAG v1.8.0
  )
  FetchContent_GetProperties(qrcodegen)
  if(NOT qrcodegen_POPULATED)
    FetchContent_Populate(qrcodegen)
  endif()
  add_library(mist_qrcode STATIC
    ${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp
  )
  target_include_directories(mist_qrcode PUBLIC ${qrcodegen_SOURCE_DIR}/cpp)

  add_executable(mist_client_gui WIN32
    src/client/gui_win32.cpp
    src/client/mist_client_gui.rc
  )
  target_compile_definitions(mist_client_gui PRIVATE UNICODE _UNICODE)
  target_compile_options(mist_client_gui PRIVATE /utf-8)
  target_link_libraries(mist_client_gui PRIVATE
    mist_client_core
    mist_qrcode
    comctl32
    shell32
    shlwapi
    gdi32
    ole32
    uuid
  )
else()
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(GTK3 gtk+-3.0)
  endif()
  if(GTK3_FOUND)
    add_executable(mist_client_gui src/client/gui_gtk.cpp)
    target_include_directories(mist_client_gui PRIVATE ${GTK3_INCLUDE_DIRS})
    target_compile_options(mist_client_gui PRIVATE ${GTK3_CFLAGS_OTHER})
    target_link_libraries(mist_client_gui PRIVATE mist_client_core ${GTK3_LIBRARIES})
  else()
    message(WARNING "GTK3 not found; mist_client_gui (Linux) will be skipped")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(mist_crypto_test tests/crypto_test.cpp)
  target_link_libraries(mist_crypto_test PRIVATE mist_common)
  add_test(NAME mist_crypto_test COMMAND mist_crypto_test)

  add_executable(mist_totp_test tests/totp_test.cpp)
  target_link_libraries(mist_totp_test PRIVATE mist_common)
  add_test(NAME mist_totp_test COMMAND mist_totp_test)

  add_executable(mist_api_test tests/api_test.cpp)
  target_link_libraries(mist_api_test PRIVATE mist_common httplib::httplib)
endif()
