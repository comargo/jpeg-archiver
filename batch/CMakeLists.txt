add_library(jpeg-archiver-batch STATIC
    batch_options.h
    scanner.h
    scanner.cpp
    file_processor.h
    file_processor.cpp)
target_include_directories(jpeg-archiver-batch PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(jpeg-archiver-batch PUBLIC jpeg-archiver-core)
