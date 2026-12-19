# 定位 FMOD Engine iOS SDK 静态库，创建 imported targets:
#   fmodbank::fmod    (libfmod_iphoneos.a / libfmod_iphonesimulator.a)
#   fmodbank::fsbank  (libfsbank_iphoneos.a / libfsbank_iphonesimulator.a)
#
# 需要用户提供 FMOD iOS SDK（FMOD 下载页 → FMOD Engine → iOS），因为其许可禁止随仓库分发。
# 两种指定方式（二选一）：
#   1) -DFMOD_SDK_DIR=<SDK 根目录>   脚本会在常见目录结构中自动查找
#   2) -DFMOD_CORE_LIB=<.a 路径> -DFMOD_FSBANK_LIB=<.a 路径>
#
# 版本说明：本仓库 include/ 为 FMOD 2.01.09 官方头文件，应搭配 FMOD 2.01.x 的 iOS 库。
#
# FSBank 说明：FMOD 2.x 的 iOS 包只提供桌面工具（FSBank.app），不含
# libfsbank_iphoneos.a。若找不到 libfsbank_*，本工程自动启用内置兼容编码层
# core/fsbank_shim.cpp（输出未压缩 PCM16 FSB5，生成物更大但可被 FMOD 正常加载），
# 并在重建日志中明确提示用户。若提供了官方库则优先使用官方库。

set(FMOD_SDK_DIR "" CACHE PATH "FMOD Engine iOS SDK 根目录（含 api/core/lib 等）")
set(FMOD_CORE_LIB "" CACHE FILEPATH "libfmod_iphoneos.a / libfmod_iphonesimulator.a 的完整路径")
set(FMOD_FSBANK_LIB "" CACHE FILEPATH "libfsbank_iphoneos.a / libfsbank_iphonesimulator.a 的完整路径（可选）")

set(FMODBANK_USE_FSBANK_SHIM OFF)

if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator" OR CMAKE_OSX_SYSROOT STREQUAL "iphonesimulator")
    set(_fmod_platform "iphonesimulator")
else()
    set(_fmod_platform "iphoneos")
endif()

set(_core_candidates
    "${FMOD_SDK_DIR}/api/core/lib/libfmod_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/api/core/lib/${_fmod_platform}/libfmod_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/api/core/lib/ios/libfmod_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/core/lib/libfmod_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/lib/libfmod_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/libfmod_${_fmod_platform}.a"
)
set(_fsbank_candidates
    "${FMOD_SDK_DIR}/api/fsbank/lib/libfsbank_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/api/fsbank/lib/${_fmod_platform}/libfsbank_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/api/fsbank/lib/ios/libfsbank_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/fsbank/lib/libfsbank_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/lib/libfsbank_${_fmod_platform}.a"
    "${FMOD_SDK_DIR}/libfsbank_${_fmod_platform}.a"
)

if(NOT FMOD_CORE_LIB)
    foreach(_c IN LISTS _core_candidates)
        if(EXISTS "${_c}")
            set(FMOD_CORE_LIB "${_c}")
            break()
        endif()
    endforeach()
endif()

if(NOT FMOD_FSBANK_LIB)
    foreach(_c IN LISTS _fsbank_candidates)
        if(EXISTS "${_c}")
            set(FMOD_FSBANK_LIB "${_c}")
            break()
        endif()
    endforeach()
endif()

if(NOT FMOD_CORE_LIB OR NOT EXISTS "${FMOD_CORE_LIB}")
    message(FATAL_ERROR
        "找不到 FMOD iOS 核心库 (libfmod_${_fmod_platform}.a)。\n"
        "请从 https://www.fmod.com/download 下载 FMOD Engine iOS SDK（版本需与 include/ 头文件匹配，当前为 2.01.09），\n"
        "然后重新执行脚本并传入：-DFMOD_SDK_DIR=<SDK 根目录>，或 -DFMOD_CORE_LIB=<libfmod_${_fmod_platform}.a 的完整路径>。\n"
        "已尝试的路径：\n  ${_core_candidates}")
endif()

find_library(FMOD_AUDIOTOOLBOX_FRAMEWORK AudioToolbox REQUIRED)
find_library(FMOD_AVFOUNDATION_FRAMEWORK AVFoundation REQUIRED)

message(STATUS "FMOD core   : ${FMOD_CORE_LIB}")

add_library(fmodbank::fmod STATIC IMPORTED)
set_target_properties(fmodbank::fmod PROPERTIES
    IMPORTED_LOCATION "${FMOD_CORE_LIB}"
    INTERFACE_LINK_LIBRARIES "${FMOD_AUDIOTOOLBOX_FRAMEWORK};${FMOD_AVFOUNDATION_FRAMEWORK}"
)

if(FMOD_FSBANK_LIB AND EXISTS "${FMOD_FSBANK_LIB}")
    message(STATUS "FMOD fsbank : ${FMOD_FSBANK_LIB}")
    add_library(fmodbank::fsbank STATIC IMPORTED)
    set_target_properties(fmodbank::fsbank PROPERTIES
        IMPORTED_LOCATION "${FMOD_FSBANK_LIB}"
    )
else()
    message(STATUS "FMOD fsbank : (未找到官方库) → 启用内置 FSBank 兼容层（PCM16 输出）")
    set(FMODBANK_USE_FSBANK_SHIM ON)
    add_library(fmodbank::fsbank INTERFACE IMPORTED)
endif()
