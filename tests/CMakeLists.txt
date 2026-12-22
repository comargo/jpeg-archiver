find_package(GTest REQUIRED)
include(GoogleTest)

# Black-box tests: they run jpeg-archiver-cli as a separate process and only
# use libjpeg themselves to build input images and inspect the output.
add_executable(cli_tests
    jpeg_test_utils.h
    jpeg_test_utils.cpp
    cli_test.cpp)
target_link_libraries(cli_tests PRIVATE GTest::gtest_main JPEG::JPEG)
target_compile_definitions(cli_tests PRIVATE
    JPEG_ARCHIVER_CLI="$<TARGET_FILE:jpeg-archiver-cli>")
add_dependencies(cli_tests jpeg-archiver-cli)

gtest_discover_tests(cli_tests DISCOVERY_MODE PRE_TEST)
