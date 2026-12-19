cmake_minimum_required(VERSION 3.21)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum iOS deployment target" FORCE)
endif()

project(FmodBankTools VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(FMODBANK_IOS_APP ON)
else()
    set(FMODBANK_IOS_APP OFF)
endif()

if(FMODBANK_IOS_APP)
    # ============================================================
    # iOS App（Qt Quick + FMOD iOS 静态库）
    #   cmake 需由 $QT_ROOT/ios/bin/qt-cmake 驱动（-G Xcode）
    # ============================================================
    include(cmake/FmodIOS.cmake)

    find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Quick QuickControls2)
    qt_standard_project_setup(REQUIRES 6.5)

    add_subdirectory(core)
    add_subdirectory(platform/ios)

    set(FMODBANK_APP_SOURCES
        app/main.cpp
        app/bank_controller.h
        app/bank_controller.cpp
    )
    if(NOT CMAKE_HOST_APPLE)
        # Linux 交叉编译 iOS 时补上 Xcode 运行库中的可用性检查辅助符号
        list(APPEND FMODBANK_APP_SOURCES platform/ios/ios_compat.cpp)
    endif()

    qt_add_executable(FmodBankTools ${FMODBANK_APP_SOURCES})

    # 让 ui/ 下的 QML 文件以模块根路径入 qrc（qmldir 中类型名 = 文件名），
    # 这样 main.cpp 可以直接 loadFromModule("FmodBankTools", "Main")。
    set(FMODBANK_QML_FILES
        ui/Main.qml
        ui/ExtractPage.qml
        ui/RebuildPage.qml
        ui/PasswordPage.qml
        ui/AboutPage.qml
        ui/NoticeCard.qml
        ui/LogPanel.qml
        ui/Theme.qml
        ui/Card.qml
        ui/AppButton.qml
        ui/AppTextField.qml
        ui/ToggleSwitch.qml
        ui/SettingRow.qml
        ui/SegmentedControl.qml
        ui/AppSlider.qml
        ui/DropdownSelect.qml
        ui/FileRow.qml
        ui/TabIcon.qml
        ui/TabItem.qml
    )
    foreach(_qml IN LISTS FMODBANK_QML_FILES)
        get_filename_component(_qml_name "${_qml}" NAME)
        set_source_files_properties("${_qml}" PROPERTIES QT_RESOURCE_ALIAS "${_qml_name}")
    endforeach()
    set_source_files_properties(ui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

    qt_add_qml_module(FmodBankTools
        URI FmodBankTools
        VERSION 1.0
        QML_FILES ${FMODBANK_QML_FILES}
    )

    target_include_directories(FmodBankTools PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/app
        ${CMAKE_CURRENT_SOURCE_DIR}/core
        ${CMAKE_CURRENT_SOURCE_DIR}/platform/ios
    )

    target_link_libraries(FmodBankTools PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        fmodbank_core
        fmodbank_ios_bridge
    )

    set(BUNDLE_ID "com.wouldymods.fmodbanktools" CACHE STRING "iOS bundle identifier (reverse-DNS)")
    set(DEVELOPMENT_TEAM "" CACHE STRING "Apple Developer Team ID (10 chars)")
    set(CODE_SIGN_IDENTITY "Apple Development" CACHE STRING "Code signing identity")

    set_target_properties(FmodBankTools PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "FmodBankTools"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${BUNDLE_ID}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Wouldy Mods / iOS port"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in"
        XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${DEVELOPMENT_TEAM}"
        XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${BUNDLE_ID}"
        XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
        XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    )

    # 应用图标（松散 PNG 写入 .app 根目录，配合 Info.plist 的 CFBundleIconFiles）
    set(FMODBANK_ICON_FILES
        ${CMAKE_CURRENT_SOURCE_DIR}/ios/icons/AppIcon60x60@2x.png
        ${CMAKE_CURRENT_SOURCE_DIR}/ios/icons/AppIcon60x60@3x.png
        ${CMAKE_CURRENT_SOURCE_DIR}/ios/icons/AppIcon76x76~ipad.png
        ${CMAKE_CURRENT_SOURCE_DIR}/ios/icons/AppIcon76x76@2x~ipad.png
        ${CMAKE_CURRENT_SOURCE_DIR}/ios/icons/AppIcon83.5x83.5@2x~ipad.png
    )
    add_custom_command(TARGET FmodBankTools POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:FmodBankTools>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${FMODBANK_ICON_FILES} "$<TARGET_BUNDLE_DIR:FmodBankTools>/"
        COMMENT "Copying app icons into FmodBankTools.app"
    )

else()
    # ============================================================
    # Host（Linux / macOS）：仅构建 core + 单元测试，用于验证移植逻辑。
    # 使用 tests/fake_fmod 提供的 FMOD / FSBank 替身，不依赖任何 FMOD SDK。
    # ============================================================
    find_package(Qt6 6.4 REQUIRED COMPONENTS Core Test)
    enable_testing()

    add_subdirectory(tests/fake_fmod)
    add_subdirectory(core)
    add_subdirectory(tests)
endif()
