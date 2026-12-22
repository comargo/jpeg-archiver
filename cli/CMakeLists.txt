add_executable(jpeg-archiver-cli main.cpp)
target_link_libraries(jpeg-archiver-cli PRIVATE jpeg-archiver-batch)
# The entry point is wmain on Windows; MinGW needs to be told (MSVC finds it).
if(MINGW)
    target_link_options(jpeg-archiver-cli PRIVATE -municode)
endif()
