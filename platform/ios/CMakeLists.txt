find_library(UIKIT_FRAMEWORK UIKit REQUIRED)
find_library(UNIFORMTYPE_FRAMEWORK UniformTypeIdentifiers REQUIRED)
find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
find_library(AVFOUNDATION_FRAMEWORK AVFoundation REQUIRED)

add_library(fmodbank_ios_bridge STATIC
    ios_file_bridge.h
    ios_file_bridge.mm
)

target_include_directories(fmodbank_ios_bridge PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(fmodbank_ios_bridge PUBLIC
    Qt6::Core
    ${UIKIT_FRAMEWORK}
    ${UNIFORMTYPE_FRAMEWORK}
    ${FOUNDATION_FRAMEWORK}
    ${AVFOUNDATION_FRAMEWORK}
)

set_source_files_properties(ios_file_bridge.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc"
)
