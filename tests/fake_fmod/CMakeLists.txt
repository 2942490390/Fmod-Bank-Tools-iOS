add_library(fmodbank_fake STATIC
    fake_fmod.h
    fake_fmod.cpp
)

target_include_directories(fmodbank_fake PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(fmodbank_fake PUBLIC Qt6::Core)
