cmake_minimum_required(VERSION 3.21)
project(Breezer VERSION 0.2.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network Sql)
qt_standard_project_setup(REQUIRES 6.8)

# WebView2 SDK (NuGet package, native headers + static loader).
set(WEBVIEW2_ROOT "C:/Users/37549/.nuget/packages/microsoft.web.webview2/1.0.3719.77/build/native"
    CACHE PATH "WebView2 SDK native directory (include/, x64/WebView2LoaderStatic.lib)")
if(NOT EXISTS "${WEBVIEW2_ROOT}/include/WebView2.h")
    message(FATAL_ERROR "WebView2 SDK not found at WEBVIEW2_ROOT=${WEBVIEW2_ROOT}")
endif()

set(APP_SOURCES
    src/core/CompatProbe.h
    src/core/CompatProbe.cpp
    src/core/ProbeParse.h
    src/core/ProbeParse.cpp
    src/core/Omnibox.h
    src/core/Omnibox.cpp
    src/core/NavigationRules.h
    src/core/NavigationRules.cpp
    src/core/BrowserStore.h
    src/core/BrowserStore.cpp
    src/core/Crypto.h
    src/core/Crypto.cpp
    src/core/EdgeImport.h
    src/core/EdgeImport.cpp
    src/core/FileAccept.h
    src/core/FileAccept.cpp
    src/core/FileDragData.h
    src/core/FileDragData.cpp
    src/core/DefaultBrowser.h
    src/core/DefaultBrowser.cpp
    src/core/route/RouteProbeHelpers.h
    src/core/route/RouteProbeHelpers.cpp
    src/core/route/RouteRules.h
    src/core/route/RouteRules.cpp
    src/core/route/RouteHandler.h
    src/core/route/RouteHandler.cpp
    src/core/route/LocalStaticServer.h
    src/core/route/LocalStaticServer.cpp
    src/core/TenderPickerClient.h
    src/core/TenderPickerClient.cpp
    src/core/SuggestProvider.h
    src/core/SuggestProvider.cpp
    src/core/FaviconFetcher.h
    src/core/FaviconFetcher.cpp
    src/core/route/ProxyConfig.h
    src/core/route/ProxyConfig.cpp
    src/core/download/DownloadProbe.h
    src/core/download/DownloadProbe.cpp
    src/core/download/DownloadLanding.h
    src/core/download/DownloadLanding.cpp
    src/core/download/DownloadEngine.h
    src/core/download/DownloadEngine.cpp
    src/core/download/DownloadManager.h
    src/core/download/DownloadManager.cpp
    src/engine/BrowserEngine.h
    src/engine/WebView2Engine.h
    src/engine/WebView2Engine.cpp
    src/shell/FileDragSource.h
    src/shell/FileDragSource.cpp
    src/shell/ShellController.h
    src/shell/ShellController.cpp
)

qt_add_executable(Breezer WIN32 src/main.cpp assets/breezer.rc ${APP_SOURCES})
set_source_files_properties(assets/breezer.rc PROPERTIES
    COMPILE_FLAGS "/I \"${CMAKE_CURRENT_SOURCE_DIR}/assets\"")
set_target_properties(Breezer PROPERTIES OUTPUT_NAME "Breezer")

qt_add_resources(Breezer "breezer_icons"
    PREFIX "/icons"
    BASE "assets"
    FILES assets/breezer.ico
)

set_source_files_properties(qml/Expressive.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(Breezer
    URI Breezer
    VERSION 1.0
    QML_FILES
        qml/Expressive.qml
        qml/PopFade.qml
        qml/ToggleSwitch.qml
        qml/FaviconBadge.qml
        qml/InternalNav.qml
        qml/WindowShell.qml
        qml/WindowSnapDrag.qml
        qml/SnapAssistWindow.qml
        qml/SaveFileDialog.qml
        qml/BrowserWindow.qml
        qml/NewTabPage.qml
        qml/SettingsPage.qml
        qml/DownloadsPage.qml
        qml/DownloadDragArea.qml
        qml/RoutingPage.qml
        qml/HistoryPage.qml
        qml/BookmarksPage.qml
        qml/DiagnosticsPage.qml
        qml/ErrorPage.qml
        qml/ViewSourcePage.qml
    SOURCES ${APP_SOURCES}
)

target_include_directories(Breezer PRIVATE src "${WEBVIEW2_ROOT}/include")
target_compile_definitions(Breezer PRIVATE
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
)
target_link_libraries(Breezer PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network Qt6::Sql
    "${WEBVIEW2_ROOT}/x64/WebView2LoaderStatic.lib"
    dwmapi shell32 ole32 oleaut32 uuid shlwapi user32 gdi32 advapi32
    version propsys windowsapp bcrypt crypt32
)

# ---- tests ----
option(BUILD_TESTING "Build tests" ON)
if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    qt_add_executable(BreezerTests
        tests/test_core.cpp
        src/core/CompatProbe.h src/core/CompatProbe.cpp
        src/core/ProbeParse.h src/core/ProbeParse.cpp
        src/core/Omnibox.h src/core/Omnibox.cpp
        src/core/NavigationRules.h src/core/NavigationRules.cpp
        src/core/BrowserStore.h src/core/BrowserStore.cpp
        src/core/Crypto.h src/core/Crypto.cpp
        src/core/EdgeImport.h src/core/EdgeImport.cpp
        src/core/FileAccept.h src/core/FileAccept.cpp
        src/core/FileDragData.h src/core/FileDragData.cpp
        src/shell/FileDragSource.h src/shell/FileDragSource.cpp
        src/core/DefaultBrowser.h src/core/DefaultBrowser.cpp
        src/core/route/RouteProbeHelpers.h src/core/route/RouteProbeHelpers.cpp
        src/core/route/RouteRules.h src/core/route/RouteRules.cpp
        src/core/route/RouteHandler.h src/core/route/RouteHandler.cpp
        src/core/route/LocalStaticServer.h src/core/route/LocalStaticServer.cpp
        src/core/TenderPickerClient.h src/core/TenderPickerClient.cpp
        src/core/SuggestProvider.h src/core/SuggestProvider.cpp
        src/core/FaviconFetcher.h src/core/FaviconFetcher.cpp
        src/core/route/ProxyConfig.h src/core/route/ProxyConfig.cpp
        src/core/download/DownloadProbe.h src/core/download/DownloadProbe.cpp
        src/core/download/DownloadLanding.h src/core/download/DownloadLanding.cpp
        src/core/download/DownloadEngine.h src/core/download/DownloadEngine.cpp
        src/core/download/DownloadManager.h src/core/download/DownloadManager.cpp
    )
    target_include_directories(BreezerTests PRIVATE src)
    target_compile_definitions(BreezerTests PRIVATE _WIN32_WINNT=0x0A00 NOMINMAX)
    target_link_libraries(BreezerTests PRIVATE Qt6::Core Qt6::Gui Qt6::Sql Qt6::Network Qt6::Test
                          shell32 advapi32 bcrypt crypt32 ole32 shlwapi)
    add_test(NAME BreezerTests COMMAND BreezerTests)
endif()
