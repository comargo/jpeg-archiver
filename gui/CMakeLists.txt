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

# The version of the top-level project(), not that of project(jpeg-archiver-gui).
# On Windows jpeg-archiver.rc embeds the application icon into the executable.
set(gui_sources main.cpp)
if(WIN32)
    list(APPEND gui_sources jpeg-archiver.rc)
endif()
qt_add_executable(jpeg-archiver WIN32 ${gui_sources})
target_link_libraries(jpeg-archiver PRIVATE jpeg-archiver-gui-lib jpeg-archiver-version)

install(TARGETS jpeg-archiver)

# Qt, the MSVC runtime and Qt's license for the Windows packages. Source paths
# use ${jpeg-archiver_SOURCE_DIR}: PROJECT_SOURCE_DIR is gui/ here.
if(JPEG_ARCHIVER_DEPLOY_QT)
    include(${jpeg-archiver_SOURCE_DIR}/cmake/DeployQt.cmake)
endif()
