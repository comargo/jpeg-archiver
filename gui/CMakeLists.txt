project(jpeg-archiver-gui)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 COMPONENTS Widgets Concurrent REQUIRED)
qt_standard_project_setup()

# Everything but main(): the executable and gui_tests link it.
qt_add_library(jpeg-archiver-gui-lib STATIC
    maindialog.h
    maindialog.cpp
    maindialog.ui
    config.h
    config.cpp
    pathconv.h
    jpeg-archiver.qrc
    processlogmodel.h
    processlogmodel.cpp
)
target_include_directories(jpeg-archiver-gui-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(jpeg-archiver-gui-lib PUBLIC Qt6::Widgets Qt6::Concurrent jpeg-archiver-batch)

qt_add_executable(jpeg-archiver WIN32 main.cpp)
target_link_libraries(jpeg-archiver PRIVATE jpeg-archiver-gui-lib)

install(TARGETS jpeg-archiver)
