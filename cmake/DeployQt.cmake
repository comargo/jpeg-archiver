# Runtime of a Windows package: the Qt libraries and plugins (windeployqt, run
# by an install script), the MSVC runtime and Qt's LGPLv3 notice. Included
# from gui/CMakeLists.txt, where Qt6 has been found and jpeg-archiver is
# defined, only with JPEG_ARCHIVER_DEPLOY_QT (Windows and BUILD_GUI). The rules
# come after install(TARGETS jpeg-archiver): the script needs the installed
# executable. See "Installing" in docs/dev/build.md.

# windeployqt (through qt_generate_deploy_app_script, which also writes a
# qt.conf beside the executable):
#   - the Qt DLLs go next to the executable (CMAKE_INSTALL_BINDIR is "."),
#     the plugins into plugins/, as qt.conf says;
#   - no Qt translations: the application has no QTranslator;
#   - no compiler runtime: it comes from InstallRequiredSystemLibraries below;
#   - no software OpenGL renderer (opengl32sw.dll, 20 MB): the widgets do not
#     need OpenGL.
qt_generate_deploy_app_script(
    TARGET jpeg-archiver
    OUTPUT_SCRIPT jpeg_archiver_deploy_script
    NO_TRANSLATIONS
    NO_COMPILER_RUNTIME
    DEPLOY_TOOL_OPTIONS --no-opengl-sw)
install(SCRIPT "${jpeg_archiver_deploy_script}")

# The MSVC runtime DLLs (vcruntime140*.dll, msvcp140*.dll) next to the
# executables. Must be included before CPack (packaging/CPack.cmake).
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
include(InstallRequiredSystemLibraries)

# Qt's license (LGPLv3), the notices of its third-party components
# (THIRD-PARTY.md, generated from the Qt source: see packaging/AGENTS.md) and a
# notice with the Qt version.
configure_file("${jpeg-archiver_SOURCE_DIR}/packaging/licenses/qt/NOTICE.md.in"
    "${CMAKE_CURRENT_BINARY_DIR}/qt-NOTICE.md" @ONLY)
install(FILES
    "${jpeg-archiver_SOURCE_DIR}/packaging/licenses/qt/LGPL-3.0.txt"
    "${jpeg-archiver_SOURCE_DIR}/packaging/licenses/qt/THIRD-PARTY.md"
    DESTINATION licenses/qt)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qt-NOTICE.md"
    DESTINATION licenses/qt RENAME NOTICE.md)
