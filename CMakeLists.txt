cmake_minimum_required(VERSION 3.24)

project(Mist LANGUAGES CXX)

set(MIST_VERSION "0.6.6" CACHE STRING "MIST client and server version")
set(MIST_APPLE_BUNDLE_ID "io.mist.client" CACHE STRING "Apple bundle identifier for the full MIST client")
set(MIST_APPLE_LITE_BUNDLE_ID "io.mist.client.lite" CACHE STRING "Apple bundle identifier for the Lite MIST client")
set(MIST_APPLE_BUILD_NUMBER "11" CACHE STRING "Apple CFBundleVersion build number")

include(CTest)

option(MIST_BUILD_QT_UI "Build the cross-platform Qt Quick desktop client when Qt 6 is available" ON)
option(MIST_LITE_DEFAULT "Start the Qt client in receive-only Lite mode" OFF)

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

find_package(OpenSSL 1.1.1 REQUIRED)

add_library(mist_common
  src/common/base64.cpp
  src/common/crypto.cpp
  src/common/totp.cpp
)

target_include_directories(mist_common PUBLIC include)
target_link_libraries(mist_common PUBLIC OpenSSL::SSL OpenSSL::Crypto nlohmann_json::nlohmann_json)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(mist_server
    src/server/main.cpp
  )

  target_link_libraries(mist_server PRIVATE mist_common httplib::httplib)
  target_compile_definitions(mist_server PRIVATE MIST_SERVER_VERSION="${MIST_VERSION}")
endif()

add_library(mist_client_core
  src/client/client.cpp
  src/client/file_transfer.cpp
)

target_link_libraries(mist_client_core PUBLIC mist_common httplib::httplib)
target_compile_definitions(mist_client_core PUBLIC
  MIST_CLIENT_VERSION="${MIST_VERSION}"
  CPPHTTPLIB_OPENSSL_SUPPORT
)

if(WIN32)
  target_link_libraries(mist_client_core PUBLIC crypt32 iphlpapi ws2_32)
endif()

if(ANDROID)
  target_link_libraries(mist_client_core PUBLIC log)
endif()

if(MIST_LITE_DEFAULT)
  target_compile_definitions(mist_client_core PUBLIC MIST_LITE_DEFAULT_BUILD=1)
endif()

add_library(mist_integration_sdk
  src/client/integration.cpp
)

target_link_libraries(mist_integration_sdk PUBLIC mist_client_core)
target_include_directories(mist_integration_sdk PUBLIC include)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(mist_client
    src/client/main.cpp
  )

  target_link_libraries(mist_client PRIVATE mist_client_core)
endif()

if(WIN32 OR MIST_BUILD_QT_UI)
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
endif()

if(WIN32)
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
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT APPLE)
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

if(MIST_BUILD_QT_UI)
  find_package(Qt6 6.5 QUIET COMPONENTS Quick QuickControls2 QuickDialogs2 Concurrent Network)
  if(Qt6_FOUND)
    qt_standard_project_setup(REQUIRES 6.5)
    qt_policy(SET QTP0004 NEW)

    qt_add_executable(mist_client_qt
      src/client/qt/main.cpp
      src/client/qt/mist_view_model.cpp
      src/client/qt/mist_view_model.h
    )
    if(WIN32)
      target_sources(mist_client_qt PRIVATE src/client/mist_client_gui.rc)
    endif()

    qt_add_qml_module(mist_client_qt
      URI Mist.Desktop
      VERSION 1.0
      QML_FILES
        src/client/qt/qml/Main.qml
        src/client/qt/qml/components/ParticleField.qml
        src/client/qt/qml/components/SidebarButton.qml
        src/client/qt/qml/components/ChatBubble.qml
        src/client/qt/qml/components/ToggleRow.qml
      RESOURCES
        src/client/qt/icons/activity.svg
        src/client/qt/icons/copy.svg
        src/client/qt/icons/home.svg
        src/client/qt/icons/key.svg
        src/client/qt/icons/languages.svg
        src/client/qt/icons/moon.svg
        src/client/qt/icons/paperclip.svg
        src/client/qt/icons/send.svg
        src/client/qt/icons/settings.svg
        src/client/qt/icons/shield.svg
        src/client/qt/icons/sun.svg
        src/client/qt/icons/trash.svg
        src/client/qt/icons/zap.svg
    )

    qt_add_resources(mist_client_qt mist_branding
      PREFIX "/"
      FILES src/client/mist.png LICENSE
    )

    target_link_libraries(mist_client_qt PRIVATE
      mist_client_core
      mist_qrcode
      Qt6::Quick
      Qt6::QuickControls2
      Qt6::QuickDialogs2
      Qt6::Concurrent
      Qt6::Network
    )
    target_compile_definitions(mist_client_qt PRIVATE MIST_QT_UI=1)
	if(MIST_LITE_DEFAULT)
	  target_compile_definitions(mist_client_qt PRIVATE MIST_LITE_DEFAULT_BUILD=1)
	endif()
    if(APPLE)
      if(MIST_LITE_DEFAULT)
        set(_mist_apple_bundle_id "${MIST_APPLE_LITE_BUNDLE_ID}")
        set(_mist_apple_name "MIST Lite")
      else()
        set(_mist_apple_bundle_id "${MIST_APPLE_BUNDLE_ID}")
        set(_mist_apple_name "MIST")
      endif()
      set_target_properties(mist_client_qt PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "${_mist_apple_name}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${_mist_apple_bundle_id}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${MIST_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${MIST_APPLE_BUILD_NUMBER}"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/apple/Info.plist.in"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${_mist_apple_bundle_id}"
        XCODE_ATTRIBUTE_MARKETING_VERSION "${MIST_VERSION}"
        XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${MIST_APPLE_BUILD_NUMBER}"
      )
      if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_compile_definitions(mist_client_qt PRIVATE MIST_APPLE_MOBILE=1)
        set_target_properties(mist_client_qt PROPERTIES
          XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
          XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
          XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
          XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
        )
      else()
        set_target_properties(mist_client_qt PROPERTIES
          XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/apple/macos/Mist.entitlements"
        )
      endif()
    endif()
    if(WIN32)
      set_target_properties(mist_client_qt PROPERTIES WIN32_EXECUTABLE TRUE)
      target_compile_definitions(mist_client_qt PRIVATE UNICODE _UNICODE)
      target_compile_options(mist_client_qt PRIVATE /utf-8)
    endif()
	if(ANDROID)
	  if(MIST_LITE_DEFAULT)
		set(_mist_android_package "io.mist.client.lite")
		set(_mist_android_name "MIST Lite")
	  else()
		set(_mist_android_package "io.mist.client")
		set(_mist_android_name "MIST")
	  endif()
	  set_target_properties(mist_client_qt PROPERTIES
		QT_ANDROID_PACKAGE_NAME "${_mist_android_package}"
		QT_ANDROID_APP_NAME "${_mist_android_name}"
		QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android/package"
		QT_ANDROID_VERSION_NAME "${MIST_VERSION}"
		QT_ANDROID_VERSION_CODE 11
		QT_ANDROID_MIN_SDK_VERSION 26
		QT_ANDROID_TARGET_SDK_VERSION 35
		QT_ANDROID_PERMISSIONS "android.permission.INTERNET"
	  )
	endif()

  else()
    message(STATUS "Qt 6.5+ Quick/QuickControls2/Concurrent not found; mist_client_qt will be skipped")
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

  add_executable(mist_file_transfer_test tests/file_transfer_test.cpp)
  target_link_libraries(mist_file_transfer_test PRIVATE mist_client_core)
  add_test(NAME mist_file_transfer_test COMMAND mist_file_transfer_test)

  add_executable(mist_integration_sdk_test tests/integration_sdk_test.cpp)
  target_link_libraries(mist_integration_sdk_test PRIVATE mist_integration_sdk)
  add_test(NAME mist_integration_sdk_test
    COMMAND ${CMAKE_COMMAND} -E env
      "USERPROFILE=${CMAKE_CURRENT_BINARY_DIR}/test-home"
      "HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home"
      $<TARGET_FILE:mist_integration_sdk_test>)
endif()
