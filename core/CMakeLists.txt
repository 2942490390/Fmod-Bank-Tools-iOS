add_library(fmodbank_core STATIC
    app_paths.h
    app_paths.cpp
    global_errors.h
    global_errors.cpp
    fileio.h
    fileio.cpp
    fmod_text.h
    bank_extract.h
    bank_extract.cpp
    fsb5_validate.h
    fsb5_validate.cpp
    extract_worker.h
    extract_worker.cpp
    rebuild_worker.h
    rebuild_worker.cpp
)

if(FMODBANK_IOS_APP AND FMODBANK_USE_FSBANK_SHIM)
    # iOS 官方 SDK 不含 libfsbank_iphoneos.a：用内置 FSBank 兼容层实现重建能力
    target_sources(fmodbank_core PRIVATE fsbank_shim.cpp)
    target_compile_definitions(fmodbank_core PUBLIC FMODBANK_FSBANK_SHIM)
endif()

target_include_directories(fmodbank_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
)

target_compile_definitions(fmodbank_core PUBLIC APP_VERSION="0.0.1")

target_link_libraries(fmodbank_core PUBLIC Qt6::Core)

if(FMODBANK_IOS_APP)
    target_link_libraries(fmodbank_core PUBLIC fmodbank::fmod fmodbank::fsbank)
else()
    # Host 测试：链接 tests/fake_fmod 提供的 FMOD/FSBank 替身
    target_link_libraries(fmodbank_core PUBLIC fmodbank_fake)
endif()
