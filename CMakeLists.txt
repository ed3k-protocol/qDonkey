cmake_minimum_required(VERSION 3.21)

project(qDonkey VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# plain c++23: gnu++ predefines `unix` on Linux/Android, a field name in packmule's ed3k.h
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Quick QuickControls2 Multimedia LinguistTools)
qt_standard_project_setup(REQUIRES 6.8)

# eMuleQt checkout this lives in: its IPC library (Qt Core/Network + OpenSSL only)
set(QDONKEY_EMULEQT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "eMuleQt source tree")
if(NOT EXISTS "${QDONKEY_EMULEQT_DIR}/src/ipc/IpcProtocol.h")
    message(FATAL_ERROR "QDONKEY_EMULEQT_DIR does not point at an eMuleQt tree: ${QDONKEY_EMULEQT_DIR}")
endif()
# Homebrew OpenSSL on macOS, as the main build
if(APPLE AND NOT IOS AND NOT OPENSSL_ROOT_DIR)
    foreach(_ssl_dir /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3)
        if(EXISTS "${_ssl_dir}/include/openssl/ssl.h")
            set(OPENSSL_ROOT_DIR "${_ssl_dir}" CACHE PATH "OpenSSL root")
            break()
        endif()
    endforeach()
endif()
if(ANDROID)
    # Qt Network's TLS (direct links to the core) loads libssl/libcrypto 3 at run time: KDAB's
    # prebuilt ones from the SDK, which also give OpenSSL::Crypto to emuleipc
    set(_ssl_cmake "${ANDROID_SDK_ROOT}/android_openssl/android_openssl.cmake")
    if(NOT EXISTS "${_ssl_cmake}")
        message(FATAL_ERROR "no android_openssl in the SDK: git clone https://github.com/KDAB/android_openssl ${ANDROID_SDK_ROOT}/android_openssl")
    endif()
    include("${_ssl_cmake}")
elseif(IOS)
    # emuleipc links OpenSSL::Crypto but calls nothing of it; iOS has Qt's own TLS backend
    if(NOT TARGET OpenSSL::Crypto)
        add_library(OpenSSL::Crypto INTERFACE IMPORTED)
    endif()
else()
    find_package(OpenSSL REQUIRED)
endif()
add_subdirectory("${QDONKEY_EMULEQT_DIR}/src/ipc" "${CMAKE_CURRENT_BINARY_DIR}/emuleipc")

# packmule (ed3k core): the ed3k tunnel (docs/ed3k-tunnel.md) and later chat-only mode. On by
# default when cargo is there; phones need the rustup targets (docs/mobile-builds.md)
set(QDONKEY_PACKMULE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../packmule" CACHE PATH "packmule source tree")
find_program(QDONKEY_CARGO cargo)
if(QDONKEY_CARGO AND EXISTS "${QDONKEY_PACKMULE_DIR}/crates/packmule-ffi/CMakeLists.txt")
    set(_qdonkey_packmule_default ON)
else()
    set(_qdonkey_packmule_default OFF)
endif()
option(QDONKEY_WITH_PACKMULE "Link packmule-ffi: ed3k tunnel, chat-only mode" ${_qdonkey_packmule_default})
if(QDONKEY_WITH_PACKMULE)
    set(CARGO "${QDONKEY_CARGO}" CACHE FILEPATH "cargo for packmule-ffi")
    add_subdirectory("${QDONKEY_PACKMULE_DIR}/crates/packmule-ffi" "${CMAKE_CURRENT_BINARY_DIR}/packmule-ffi")
endif()

# backend (no QML files): the app and the live test build it
set(QDONKEY_BACKEND_SOURCES
    src/core/Log.cpp src/core/Log.h
    src/core/QmlInstance.h
    src/core/PairLink.cpp src/core/PairLink.h
    src/core/CoreClient.cpp src/core/CoreClient.h
    src/core/CoreProfiles.cpp src/core/CoreProfiles.h
    src/core/Format.cpp src/core/Format.h
    src/models/RowModel.cpp src/models/RowModel.h
    src/controllers/PollingController.cpp src/controllers/PollingController.h
    src/controllers/StatusController.cpp src/controllers/StatusController.h
    src/controllers/TransfersController.cpp src/controllers/TransfersController.h
    src/controllers/SearchController.cpp src/controllers/SearchController.h
    src/controllers/RoomsController.cpp src/controllers/RoomsController.h
    src/controllers/SharedController.cpp src/controllers/SharedController.h
    src/stream/StreamProxy.cpp src/stream/StreamProxy.h
    src/stream/FileOpener.cpp src/stream/FileOpener.h
    src/tunnel/TunnelLink.cpp src/tunnel/TunnelLink.h
)
if(QDONKEY_WITH_PACKMULE)
    list(APPEND QDONKEY_BACKEND_SOURCES src/tunnel/LeafNode.cpp src/tunnel/LeafNode.h)
endif()

qt_add_executable(qdonkey src/main.cpp ${QDONKEY_BACKEND_SOURCES})

qt_add_qml_module(qdonkey
    URI qDonkey
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/ConnectPage.qml
        qml/TransfersPage.qml
        qml/SearchPage.qml
        qml/RoomsPage.qml
        qml/RoomPage.qml
        qml/SharedPage.qml
        qml/CorePage.qml
        qml/PlayerPage.qml
        qml/TextViewerPage.qml
        qml/ImageViewerPage.qml
        qml/ChatOnlyPage.qml
        qml/components/TransferRow.qml
        qml/components/SpeedBadge.qml
        qml/components/EmptyState.qml
)

# subdirs too: the generated QML type registrations include headers by bare name
target_include_directories(qdonkey PRIVATE src src/core src/models src/controllers src/stream src/tunnel)
target_compile_definitions(qdonkey PRIVATE QDONKEY_VERSION="${PROJECT_VERSION}")
target_link_libraries(qdonkey PRIVATE
    eMule::Ipc
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Multimedia
    Qt6::Network
)

if(QDONKEY_WITH_PACKMULE)
    target_compile_definitions(qdonkey PRIVATE QDONKEY_HAVE_PACKMULE)
    target_link_libraries(qdonkey PRIVATE packmule::ffi)
endif()

# Translations: lang/qdonkey_<lang>.ts, same languages as eMuleQt
file(GLOB QDONKEY_TS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/lang/qdonkey_*.ts")
if(QDONKEY_TS_FILES)
    qt_add_translations(qdonkey TS_FILES ${QDONKEY_TS_FILES} RESOURCE_PREFIX "/i18n")
endif()

set_target_properties(qdonkey PROPERTIES
    OUTPUT_NAME "qDonkey"
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.emule-qt.qdonkey"
    MACOSX_BUNDLE_BUNDLE_NAME "qDonkey"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    WIN32_EXECUTABLE ON
)
if(IOS)
    set_target_properties(qdonkey PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/ios/Info.plist.in")
    # the player: Qt Multimedia's FFmpeg plugin needs the FFmpeg frameworks of the kit embedded
    qt_add_ios_ffmpeg_libraries(qdonkey)
endif()
if(ANDROID)
    set_target_properties(qdonkey PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/android"
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_COMPILE_SDK_VERSION 36
        QT_ANDROID_MIN_SDK_VERSION 28)
    add_android_openssl_libraries(qdonkey)
endif()

# Tests: tst_PairLink always; tst_Live against a running core (QDONKEY_TEST_CORE=host:port:token)
option(QDONKEY_TESTS "Build qDonkey tests" ON)
if(QDONKEY_TESTS AND NOT ANDROID AND NOT IOS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    foreach(_t tst_PairLink tst_Live)
        qt_add_executable(${_t} tests/${_t}.cpp ${QDONKEY_BACKEND_SOURCES})
        target_include_directories(${_t} PRIVATE src src/core src/models src/controllers src/stream src/tunnel)
        target_link_libraries(${_t} PRIVATE eMule::Ipc Qt6::Gui Qt6::Qml Qt6::Network Qt6::Test)
        if(QDONKEY_WITH_PACKMULE)
            target_compile_definitions(${_t} PRIVATE QDONKEY_HAVE_PACKMULE)
            target_link_libraries(${_t} PRIVATE packmule::ffi)
        endif()
        add_test(NAME ${_t} COMMAND ${_t})
    endforeach()
    set_tests_properties(tst_Live PROPERTIES LABELS live)
endif()
