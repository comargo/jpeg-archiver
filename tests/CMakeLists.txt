find_package(GTest REQUIRED)
include(GoogleTest)

# Shared helpers: synthetic images, JPEG encoding and inspection through
# libjpeg, file I/O and running the CLI.
add_library(test_utils STATIC
    jpeg_test_utils.h
    jpeg_test_utils.cpp)
target_include_directories(test_utils PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_utils PUBLIC JPEG::JPEG)
target_compile_definitions(test_utils PRIVATE
    JPEG_ARCHIVER_CLI="$<TARGET_FILE:jpeg-archiver-cli>")

# Black-box tests: they run jpeg-archiver-cli as a separate process and only
# use libjpeg themselves to build input images and inspect the output.
add_executable(cli_tests cli_test.cpp)
target_link_libraries(cli_tests PRIVATE GTest::gtest_main test_utils)
add_dependencies(cli_tests jpeg-archiver-cli)
target_compile_definitions(cli_tests PRIVATE
    JPEG_ARCHIVER_CLI="$<TARGET_FILE:jpeg-archiver-cli>"
    JPEG_ARCHIVER_EXPECTED_VERSION="${jpeg-archiver_VERSION}")
gtest_discover_tests(cli_tests DISCOVERY_MODE PRE_TEST)

# Tests of the core API and its metadata helpers.
add_executable(core_tests core_test.cpp)
target_link_libraries(core_tests PRIVATE GTest::gtest_main test_utils jpeg-archiver-core)
gtest_discover_tests(core_tests DISCOVERY_MODE PRE_TEST)

# Tests of the batch layer: scanner and processFile().
add_executable(batch_tests batch_test.cpp)
target_link_libraries(batch_tests PRIVATE GTest::gtest_main test_utils jpeg-archiver-batch)
gtest_discover_tests(batch_tests DISCOVERY_MODE PRE_TEST)

# Tests of the GUI: the dialog driven through its widgets and the log model,
# on Qt's offscreen platform.
if(BUILD_GUI)
    add_executable(gui_tests gui_test.cpp)
    target_link_libraries(gui_tests PRIVATE GTest::gtest test_utils jpeg-archiver-gui-lib)
    gtest_discover_tests(gui_tests DISCOVERY_MODE PRE_TEST
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
