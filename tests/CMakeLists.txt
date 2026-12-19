add_executable(fmodbank_tests test_core.cpp)

target_link_libraries(fmodbank_tests PRIVATE
    Qt6::Core
    Qt6::Test
    fmodbank_core
    fmodbank_fake
)

target_include_directories(fmodbank_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fake_fmod
)

add_test(NAME fmodbank_tests COMMAND fmodbank_tests)
