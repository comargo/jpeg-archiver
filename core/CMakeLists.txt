add_library(jpeg-archiver-core STATIC
    options.h
    recompressor.h
    recompressor.cpp
    codec.h
    codec.cpp
    metadata.h
    metadata.cpp
    metric.h
    metric.cpp)
# The headers sit next to the sources; recompressor.h and options.h are the
# public API, the rest is internal but reachable for the unit tests.
target_include_directories(jpeg-archiver-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(jpeg-archiver-core
    PUBLIC JPEG::JPEG
    PRIVATE iqa)
# libjpeg's callbacks throw C++ exceptions (codec.cpp) that unwind through
# its C functions. MSVC's default /EHsc assumes extern "C" functions never
# throw and may then skip destructors; /EHc- drops that assumption.
target_compile_options(jpeg-archiver-core PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/EHc->)
