cmake_minimum_required(VERSION 3.21)

project(qDonkey VERSION 0.1.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# was: gnu++23, where Clang for Android defines `unix` as 1: a parameter name in ed3k.h
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Network Quick QuickControls2 Multimedia Svg LinguistTools)
qt_standard_project_setup(REQUIRES 6.8)
if(MSVC)
    # ed3k.hpp templates (LeafNode.cpp): C1128 too many sections otherwise
    add_compile_options(/bigobj)
endif()

# eMuleQt checkout this lives in: its IPC library (Qt Core/Network only)
set(QDONKEY_EMULEQT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "eMuleQt source tree")
if(NOT EXISTS "${QDONKEY_EMULEQT_DIR}/src/ipc/IpcProtocol.h")
    message(FATAL_ERROR "QDONKEY_EMULEQT_DIR does not point at an eMuleQt tree: ${QDONKEY_EMULEQT_DIR}")
endif()
if(ANDROID)
    # Qt Network's TLS (direct links to the core) loads libssl/libcrypto 3 at run time: KDAB's
    # prebuilt ones from the SDK go into the APK. Nothing links them; iOS and desktop use the
    # system TLS backends.
    set(_ssl_cmake "${ANDROID_SDK_ROOT}/android_openssl/android_openssl.cmake")
    if(NOT EXISTS "${_ssl_cmake}")
        message(FATAL_ERROR "no android_openssl in the SDK: git clone https://github.com/KDAB/android_openssl ${ANDROID_SDK_ROOT}/android_openssl")
    endif()
    include("${_ssl_cmake}")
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

# QR codes from the camera (pair links, ed3k links): ZXing-C++ readers only, fetched at configure
option(QDONKEY_WITH_SCANNER "Camera QR scanner (ZXing-C++)" ON)
if(QDONKEY_WITH_SCANNER)
    include(FetchContent)
    set(ZXING_READERS ON)
    set(ZXING_WRITERS OFF CACHE STRING "" FORCE)
    set(ZXING_C_API OFF)
    set(ZXING_EXAMPLES OFF)
    set(ZXING_BLACKBOX_TESTS OFF)
    set(ZXING_UNIT_TESTS OFF)
    set(ZXING_PYTHON_MODULE OFF)
    set(BUILD_SHARED_LIBS OFF)
    FetchContent_Declare(zxing
        GIT_REPOSITORY https://github.com/zxing-cpp/zxing-cpp.git
        GIT_TAG v3.1.1
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL)
    # no moc for it: its optional ZXingQt.h would be picked up and needs Qt Gui headers
    set(CMAKE_AUTOMOC OFF)
    FetchContent_MakeAvailable(zxing)
    set(CMAKE_AUTOMOC ON)
endif()

# backend (no QML files): the app and the live test build it
set(QDONKEY_BACKEND_SOURCES
    src/app/AppSettings.cpp src/app/AppSettings.h
    src/app/FinishWatch.cpp src/app/FinishWatch.h
    src/app/FinishCheck.cpp src/app/FinishCheck.h
    src/app/ChatNotices.cpp src/app/ChatNotices.h
    src/platform/Platform.h src/platform/Display.h
    src/platform/NativeImage.cpp
    src/core/AppFront.cpp src/core/AppFront.h
    src/core/Log.cpp src/core/Log.h
    src/core/QmlInstance.h
    src/core/PairLink.cpp src/core/PairLink.h
    src/core/CoreClient.cpp src/core/CoreClient.h
    src/core/CoreProfiles.cpp src/core/CoreProfiles.h
    src/core/Format.cpp src/core/Format.h
    src/core/Base32.h
    src/core/RoomReads.cpp src/core/RoomReads.h
    src/core/RoomHistory.cpp src/core/RoomHistory.h
    src/core/OwnKeys.cpp src/core/OwnKeys.h
    src/core/FileTypes.cpp src/core/FileTypes.h
    # the core's own rules, Qt Core only: file types, merged search rows
    "${QDONKEY_EMULEQT_DIR}/src/core/utils/FileTypeNames.cpp"
    "${QDONKEY_EMULEQT_DIR}/src/core/utils/CandidateName.cpp"
    "${QDONKEY_EMULEQT_DIR}/src/core/utils/SearchMerge.cpp"
    # a member key as link and code
    "${QDONKEY_EMULEQT_DIR}/src/core/utils/RoomIdentity.cpp"
    # smiley codes, as the desktop reads them
    "${QDONKEY_EMULEQT_DIR}/src/core/utils/SmileyCodes.cpp"
    # listed and built-in ed3k rooms
    "${QDONKEY_EMULEQT_DIR}/src/ed3k/Ed3kRoomList.cpp"
    src/models/RowModel.cpp src/models/RowModel.h
    src/controllers/PollingController.cpp src/controllers/PollingController.h
    src/controllers/StatusController.cpp src/controllers/StatusController.h
    src/controllers/DownloadAdder.cpp src/controllers/DownloadAdder.h
    src/controllers/TransfersController.cpp src/controllers/TransfersController.h
    src/controllers/SearchController.cpp src/controllers/SearchController.h
    src/controllers/FriendsController.cpp src/controllers/FriendsController.h
    src/controllers/RoomsController.cpp src/controllers/RoomsController.h
    src/controllers/RoomOutbox.cpp src/controllers/RoomOutbox.h
    src/controllers/CoreRoomFinder.cpp src/controllers/CoreRoomFinder.h
    src/controllers/RoomMediaController.cpp src/controllers/RoomMediaController.h
    src/controllers/SharedController.cpp src/controllers/SharedController.h
    src/controllers/UploadDetailsController.cpp src/controllers/UploadDetailsController.h
    src/controllers/ArchiveController.cpp src/controllers/ArchiveController.h
    src/controllers/WebUiController.cpp src/controllers/WebUiController.h
    src/stream/StreamProxy.cpp src/stream/StreamProxy.h
    src/stream/FileOpener.cpp src/stream/FileOpener.h
    src/stream/Picture.cpp src/stream/Picture.h
    src/tunnel/TunnelLink.cpp src/tunnel/TunnelLink.h
    src/chat/ChatController.cpp src/chat/ChatController.h
    src/chat/RoomFinder.cpp src/chat/RoomFinder.h
)
if(QDONKEY_WITH_PACKMULE)
    # ed3k.hpp's event conversion in one file only: memory and time of every other one
    add_compile_definitions(ED3K_HPP_EXTERN_EVENTS)
    list(APPEND QDONKEY_BACKEND_SOURCES src/tunnel/LeafNode.cpp src/tunnel/LeafNode.h
        src/chat/LeafRoomFinder.cpp src/chat/LeafRoomFinder.h
        "${QDONKEY_EMULEQT_DIR}/src/ed3k/Ed3kFfiImpl.cpp")
endif()
if(IOS)
    # power saver, notifications, Keychain, share sheet, app refresh: Objective-C++
    enable_language(OBJCXX)
    list(APPEND QDONKEY_BACKEND_SOURCES src/platform/Platform_ios.mm src/platform/Symbols_ios.mm)
    # was: no ARC, every Keychain read and most Objective-C objects there leaked
    set_source_files_properties(src/platform/Platform_ios.mm src/platform/Symbols_ios.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
else()
    list(APPEND QDONKEY_BACKEND_SOURCES src/platform/Platform.cpp)
endif()
list(APPEND QDONKEY_BACKEND_SOURCES src/scan/QrScanner.cpp src/scan/QrScanner.h)

# system frameworks the backend uses: pictures (ImageIO); not linked by the tests that need no backend
if(APPLE)
    set(QDONKEY_BACKEND_LIBS "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")
endif()

# the look of each phone OS: a style of ours over Qt's (src/platform/PhoneStyle.h). A phone build
# has its own only, a desktop build both
if(NOT ANDROID)
    list(APPEND QDONKEY_STYLES Cupertino)
    set(QDONKEY_IOS_QML qml/FloatingBar.qml)
endif()
if(NOT IOS)
    list(APPEND QDONKEY_STYLES MaterialYou)
    set(QDONKEY_ANDROID_QML qml/NavigationBar.qml)
endif()
foreach(_style IN LISTS QDONKEY_STYLES)
    add_subdirectory(styles/${_style})
endforeach()

# the codes this app shows are drawn as the desktop's
qt_add_executable(qdonkey src/main.cpp src/app/PictureProvider.h src/app/IconProvider.cpp src/app/IconProvider.h
    src/platform/PhoneStyle.h src/platform/Symbols.h src/scan/QrCodeItem.cpp src/scan/QrCodeItem.h
    "${QDONKEY_EMULEQT_DIR}/src/gui/utils/qrcodegen/qrcodegen.cpp" ${QDONKEY_BACKEND_SOURCES})

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(qdonkey
    URI qDonkey
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        ${QDONKEY_IOS_QML}
        ${QDONKEY_ANDROID_QML}
        qml/components/PageHeader.qml
        qml/components/MoreButton.qml
        qml/components/SearchField.qml
        qml/components/MessageField.qml
        qml/components/TouchSelection.qml
        qml/components/InputField.qml
        qml/components/ChatKeyboard.qml
        qml/components/FindBar.qml
        qml/components/FoundText.qml
        qml/components/RoundAction.qml
        qml/components/SwitchRow.qml
        qml/components/UnreadBadge.qml
        qml/ConnectPage.qml
        qml/TransfersPage.qml
        qml/SearchPage.qml
        qml/RoomsPage.qml
        qml/RoomPage.qml
        qml/FriendChatPage.qml
        qml/SharedPage.qml
        qml/ArchivePage.qml
        qml/CorePage.qml
        qml/PlayerPage.qml
        qml/TextViewerPage.qml
        qml/ImageViewerPage.qml
        qml/UnsupportedPage.qml
        qml/ChatOnlyPage.qml
        qml/ChatRoomPage.qml
        qml/ScanPopup.qml
        qml/components/RoomMediaView.qml
        qml/components/InviteDialog.qml
        qml/components/IdentityExportDialog.qml
        qml/components/IdentityImportDialog.qml
        qml/components/FriendsView.qml
        qml/components/PrivateChatDialog.qml
        qml/components/WithoutInfoDialog.qml
        qml/components/PostMenu.qml
        qml/components/FileMenu.qml
        qml/components/TransferRow.qml
        qml/components/CoreRow.qml
        qml/components/TypeFilter.qml
        qml/components/SpeedBadge.qml
        qml/components/EmptyState.qml
        qml/components/ListLoading.qml
        qml/components/Spinner.qml
        qml/components/NetworkIcons.qml
        qml/components/RoomLoading.qml
        qml/components/SendingLine.qml
        qml/components/ChatList.qml
        qml/components/OpenElsewhere.qml
        qml/components/RoomFinderDialog.qml
        qml/components/RoomSuggestions.qml
        qml/components/RoomJoinMenu.qml
        qml/components/NickDialog.qml
)
# network icons: eMuleQt resources/icons (ClientCompatible, ClientEd3k, Kad, Torrent, Usenet, Hoster, Web) as PNG
qt_add_resources(qdonkey "qdonkey_nets" PREFIX "/nets" BASE "resources/nets"
    FILES resources/nets/ed2k.png resources/nets/ed3k.png resources/nets/kad.png resources/nets/torrent.png
          resources/nets/usenet.png resources/nets/hoster.png resources/nets/web.png)
# Material Symbols (Rounded), Apache 2.0 (LICENSE.txt there): Android, desktop, and iOS where SF Symbols has none
file(GLOB QDONKEY_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/*.svg")
qt_add_resources(qdonkey "qdonkey_icons" PREFIX "/icons" BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons" FILES ${QDONKEY_ICONS})
# the way into Kad for chat-only mode's room search: the list the core ships with
qt_add_resources(qdonkey "qdonkey_nodes" PREFIX "/" BASE "${QDONKEY_EMULEQT_DIR}/data/config"
    FILES "${QDONKEY_EMULEQT_DIR}/data/config/nodes.ed3knod")

# subdirs too: the generated QML type registrations include headers by bare name
target_include_directories(qdonkey PRIVATE src src/app src/core src/platform src/models src/controllers src/stream src/tunnel src/scan src/chat "${QDONKEY_EMULEQT_DIR}/src/core" "${QDONKEY_EMULEQT_DIR}/src/ed3k" "${QDONKEY_EMULEQT_DIR}/src/gui/utils/qrcodegen")
target_compile_definitions(qdonkey PRIVATE QDONKEY_VERSION="${PROJECT_VERSION}")
target_link_libraries(qdonkey PRIVATE
    eMule::Ipc
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Multimedia
    Qt6::Network
    Qt6::Svg
    ${QDONKEY_BACKEND_LIBS}
)
foreach(_style IN LISTS QDONKEY_STYLES)
    target_link_libraries(qdonkey PRIVATE ${_style}Style ${_style}Styleplugin)
endforeach()

if(QDONKEY_WITH_PACKMULE)
    target_compile_definitions(qdonkey PRIVATE QDONKEY_HAVE_PACKMULE)
    target_link_libraries(qdonkey PRIVATE packmule::ffi)
endif()
if(QDONKEY_WITH_SCANNER)
    target_compile_definitions(qdonkey PRIVATE QDONKEY_HAVE_SCANNER)
    target_link_libraries(qdonkey PRIVATE ZXing::ZXing)
endif()
if(IOS)
    # Keychain (Security), share sheet (UIKit), background app refresh (BackgroundTasks)
    target_link_libraries(qdonkey PRIVATE "-framework UserNotifications" "-framework Foundation"
                          "-framework Security" "-framework UIKit" "-framework BackgroundTasks")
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
if(APPLE AND NOT IOS)
    # the camera (QR scanner) needs its usage text, or macOS refuses it
    set_target_properties(qdonkey PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/macos/Info.plist.in")
endif()
if(IOS)
    set_target_properties(qdonkey PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/ios/Info.plist.in"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon")
    # app icon: eMuleQt scripts/generate_donkey_icons.py --qdonkey (Android: platform/android/res)
    set(_assets "${CMAKE_CURRENT_SOURCE_DIR}/platform/ios/Assets.xcassets")
    target_sources(qdonkey PRIVATE "${_assets}")
    set_source_files_properties("${_assets}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    # the player: Qt Multimedia's FFmpeg plugin needs the FFmpeg frameworks of the kit embedded
    qt_add_ios_ffmpeg_libraries(qdonkey)
endif()
if(ANDROID)
    # must grow with every release: 0.1.1 -> 101, 1.2.3 -> 10203
    math(EXPR _versionCode "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
    set_target_properties(qdonkey PROPERTIES
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE ${_versionCode}
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/android"
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_COMPILE_SDK_VERSION 36
        QT_ANDROID_MIN_SDK_VERSION 28)
    # QAndroidService for the closed-app check process (FinishCheck)
    find_package(Qt6 REQUIRED COMPONENTS CorePrivate)
    target_link_libraries(qdonkey PRIVATE Qt6::CorePrivate)
    add_android_openssl_libraries(qdonkey)
endif()

# Tests: tst_PairLink, tst_AddDownload, tst_Archive, tst_Friends, tst_NodeStarting, tst_RoomReads, tst_WebUi, tst_StreamProxy always; tst_Live against a running core (QDONKEY_TEST_CORE=host:port:token)
option(QDONKEY_TESTS "Build qDonkey tests" ON)
if(QDONKEY_TESTS AND NOT ANDROID AND NOT IOS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    foreach(_t tst_PairLink tst_AddDownload tst_Archive tst_Friends tst_NodeStarting tst_RoomReads tst_WebUi tst_StreamProxy tst_Live)
        qt_add_executable(${_t} tests/${_t}.cpp ${QDONKEY_BACKEND_SOURCES})
        target_include_directories(${_t} PRIVATE src src/app src/core src/models src/controllers src/stream src/tunnel src/scan src/chat "${QDONKEY_EMULEQT_DIR}/src/core" "${QDONKEY_EMULEQT_DIR}/src/ed3k")
        target_link_libraries(${_t} PRIVATE eMule::Ipc Qt6::Gui Qt6::Qml Qt6::Network Qt6::Multimedia Qt6::Test ${QDONKEY_BACKEND_LIBS})
        if(QDONKEY_WITH_PACKMULE)
            target_compile_definitions(${_t} PRIVATE QDONKEY_HAVE_PACKMULE)
            target_link_libraries(${_t} PRIVATE packmule::ffi)
        endif()
        add_test(NAME ${_t} COMMAND ${_t})
        if(QDONKEY_WITH_SCANNER)
            target_compile_definitions(${_t} PRIVATE QDONKEY_HAVE_SCANNER)
            target_link_libraries(${_t} PRIVATE ZXing::ZXing)
        endif()
    endforeach()
    set_tests_properties(tst_Live PROPERTIES LABELS live)
    if(QDONKEY_WITH_PACKMULE)
        # chat-only mode against an in-process room gateway on loopback
        qt_add_executable(tst_ChatOnly tests/tst_ChatOnly.cpp ${QDONKEY_BACKEND_SOURCES})
        target_include_directories(tst_ChatOnly PRIVATE src src/app src/core src/models src/controllers src/stream src/tunnel src/scan src/chat "${QDONKEY_EMULEQT_DIR}/src/core" "${QDONKEY_EMULEQT_DIR}/src/ed3k")
        target_compile_definitions(tst_ChatOnly PRIVATE QDONKEY_HAVE_PACKMULE)
        target_link_libraries(tst_ChatOnly PRIVATE eMule::Ipc Qt6::Gui Qt6::Qml Qt6::Network Qt6::Multimedia Qt6::Test packmule::ffi ${QDONKEY_BACKEND_LIBS})
        if(QDONKEY_WITH_SCANNER)
            target_compile_definitions(tst_ChatOnly PRIVATE QDONKEY_HAVE_SCANNER)
            target_link_libraries(tst_ChatOnly PRIVATE ZXing::ZXing)
        endif()
        add_test(NAME tst_ChatOnly COMMAND tst_ChatOnly)
    endif()
    # type filter and merged search rows (the core's rules)
    qt_add_executable(tst_FileLists tests/tst_FileLists.cpp src/core/FileTypes.cpp src/core/FileTypes.h
        src/core/Format.cpp src/core/Format.h
        "${QDONKEY_EMULEQT_DIR}/src/core/utils/SmileyCodes.cpp"
        src/models/RowModel.cpp src/models/RowModel.h
        "${QDONKEY_EMULEQT_DIR}/src/core/utils/FileTypeNames.cpp"
        "${QDONKEY_EMULEQT_DIR}/src/core/utils/CandidateName.cpp"
        "${QDONKEY_EMULEQT_DIR}/src/core/utils/SearchMerge.cpp")
    target_include_directories(tst_FileLists PRIVATE src src/core src/models "${QDONKEY_EMULEQT_DIR}/src/core")
    target_link_libraries(tst_FileLists PRIVATE Qt6::Gui Qt6::Qml Qt6::Test)
    add_test(NAME tst_FileLists COMMAND tst_FileLists)
    # pictures by their bytes: the system's decoder, then Qt's
    qt_add_executable(tst_Pictures tests/tst_Pictures.cpp src/stream/Picture.cpp src/stream/Picture.h
        src/platform/NativeImage.cpp)
    target_include_directories(tst_Pictures PRIVATE src)
    target_link_libraries(tst_Pictures PRIVATE Qt6::Gui Qt6::Test ${QDONKEY_BACKEND_LIBS})
    add_test(NAME tst_Pictures COMMAND tst_Pictures)
    # finish news told once (app, push, closed-app check share it); secrets on the desktop
    qt_add_executable(tst_FinishWatch tests/tst_FinishWatch.cpp src/app/FinishWatch.cpp src/app/FinishWatch.h
        src/platform/Platform.cpp src/platform/Platform.h src/core/Log.cpp src/core/Log.h)
    target_include_directories(tst_FinishWatch PRIVATE src)
    target_link_libraries(tst_FinishWatch PRIVATE Qt6::Gui Qt6::Test)
    add_test(NAME tst_FinishWatch COMMAND tst_FinishWatch)
    if(QDONKEY_WITH_SCANNER)
        # codes drawn with the same qrcodegen as eMuleQt's Pair Phone dialog
        qt_add_executable(tst_Scanner tests/tst_Scanner.cpp src/scan/QrScanner.cpp src/scan/QrScanner.h
            src/core/Log.cpp src/core/Log.h
            "${QDONKEY_EMULEQT_DIR}/src/gui/utils/qrcodegen/qrcodegen.cpp")
        target_include_directories(tst_Scanner PRIVATE src "${QDONKEY_EMULEQT_DIR}/src/gui/utils/qrcodegen")
        target_link_libraries(tst_Scanner PRIVATE Qt6::Gui Qt6::Qml Qt6::Multimedia Qt6::Test ZXing::ZXing)
        target_compile_definitions(tst_Scanner PRIVATE QDONKEY_HAVE_SCANNER)
        add_test(NAME tst_Scanner COMMAND tst_Scanner)
    endif()
endif()
