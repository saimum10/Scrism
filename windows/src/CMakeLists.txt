# Core: everything that does not need widgets. Must not link Qt Widgets.
add_library(scrism_core STATIC
    adb/AdbClient.cpp
    adb/AdbClient.h
    adb/AdbParser.cpp
    adb/AdbParser.h
    adb/ConnectionService.cpp
    adb/ConnectionService.h
    adb/DeviceInfo.cpp
    adb/DeviceInfo.h
    adb/DeviceManager.cpp
    adb/DeviceManager.h
    adb/DeviceTracker.cpp
    adb/DeviceTracker.h
    adb/WifiParser.cpp
    adb/WifiParser.h
    core/AppInfo.h
    core/AppPaths.cpp
    core/AppPaths.h
    core/ChildRegistry.cpp
    core/ChildRegistry.h
    core/CrashGuard.cpp
    core/CrashGuard.h
    core/DiagnosticReport.cpp
    core/DiagnosticReport.h
    core/Diagnostics.cpp
    core/Diagnostics.h
    core/LogFileWriter.cpp
    core/LogFileWriter.h
    core/ProcessGroup.cpp
    core/ProcessGroup.h
    core/ProcFs.cpp
    core/ProcFs.h
    core/ResourceMeter.cpp
    core/ResourceMeter.h
    core/RuntimeCheck.cpp
    core/RuntimeCheck.h
    core/Logger.cpp
    core/Logger.h
    core/Settings.cpp
    core/Settings.h
    core/SettingsStore.cpp
    core/SettingsStore.h
    scrcpy/CameraInfo.cpp
    scrcpy/CameraInfo.h
    scrcpy/CameraLister.cpp
    scrcpy/CameraLister.h
    scrcpy/CameraPrerequisites.cpp
    scrcpy/CameraPrerequisites.h
    scrcpy/CameraSession.cpp
    scrcpy/CameraSession.h
    scrcpy/ProcessRunner.cpp
    scrcpy/ProcessRunner.h
    scrcpy/ScreenSession.cpp
    scrcpy/ScreenSession.h
    scrcpy/ScreenshotService.cpp
    scrcpy/ScreenshotService.h
    scrcpy/ScrcpyArgsBuilder.cpp
    scrcpy/ScrcpyArgsBuilder.h
    scrcpy/ScrcpyCapabilities.cpp
    scrcpy/ScrcpyCapabilities.h
    scrcpy/ScrcpyEnvironment.cpp
    scrcpy/ScrcpyEnvironment.h
    scrcpy/ScrcpyErrors.cpp
    scrcpy/ScrcpyErrors.h
)
target_include_directories(scrism_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(scrism_core PUBLIC SCRISM_VERSION="${SCRISM_VERSION}")
target_link_libraries(scrism_core PUBLIC Qt6::Core Qt6::Network PRIVATE scrism_options)
if(WIN32)
    # GetProcessMemoryInfo (memory of scrcpy and Scrism on the Dashboard)
    target_link_libraries(scrism_core PUBLIC psapi)
endif()

# UI: widgets and pages.
add_library(scrism_ui STATIC
    ../resources/resources.qrc
    ui/Icons.cpp
    ui/Icons.h
    ui/Resources.cpp
    ui/Resources.h
    ui/MainWindow.cpp
    ui/MainWindow.h
    ui/Sidebar.cpp
    ui/Sidebar.h
    ui/Theme.cpp
    ui/Theme.h
    ui/pages/CameraPage.cpp
    ui/pages/CameraPage.h
    ui/pages/ConnectionPage.cpp
    ui/pages/ConnectionPage.h
    ui/pages/DashboardPage.cpp
    ui/pages/DashboardPage.h
    ui/pages/LogPage.cpp
    ui/pages/LogPage.h
    ui/pages/ScreenPage.cpp
    ui/pages/ScreenPage.h
    ui/pages/SectionPage.cpp
    ui/pages/SectionPage.h
    ui/pages/SettingsPage.cpp
    ui/pages/SettingsPage.h
    ui/widgets/Card.cpp
    ui/widgets/Card.h
    ui/widgets/DeviceList.cpp
    ui/widgets/DeviceList.h
    ui/widgets/ElidedLabel.cpp
    ui/widgets/ElidedLabel.h
    ui/widgets/FormHelpers.cpp
    ui/widgets/FormHelpers.h
    ui/widgets/NoticeBox.cpp
    ui/widgets/NoticeBox.h
    ui/widgets/ProblemBanner.cpp
    ui/widgets/ProblemBanner.h
    ui/widgets/QrCodeView.cpp
    ui/widgets/QrCodeView.h
    ui/widgets/QrPairDialog.cpp
    ui/widgets/QrPairDialog.h
    ui/widgets/SessionStrip.cpp
    ui/widgets/SessionStrip.h
    ui/widgets/StatusBadge.cpp
    ui/widgets/StatusBadge.h
    ui/widgets/StatusDot.cpp
    ui/widgets/StatusDot.h
    third_party/qrcodegen/qrcodegen.cpp
    third_party/qrcodegen/qrcodegen.hpp
)
target_include_directories(scrism_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(scrism_ui PUBLIC scrism_core Qt6::Widgets Qt6::Svg PRIVATE scrism_options)

add_executable(scrism WIN32 app/main.cpp)
set_target_properties(scrism PROPERTIES OUTPUT_NAME Scrism)
target_link_libraries(scrism PRIVATE scrism_ui scrism_options)

if(WIN32)
    # The icon and the version of Scrism.exe (Explorer, taskbar, "Details" tab).
    set(SCRISM_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../resources/scrism.ico")
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/../resources/scrism.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/scrism.rc @ONLY)
    target_sources(scrism PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/scrism.rc)
    # SetCurrentProcessExplicitAppUserModelID
    target_link_libraries(scrism PRIVATE shell32)
endif()
