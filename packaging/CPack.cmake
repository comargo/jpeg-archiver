# CPack settings for the packages: DEB and RPM (Linux), ZIP and NSIS (Windows).
# Included last from the top-level CMakeLists.txt, after every install() rule.
# See "Packages" in docs/dev/build.md.

set(CPACK_PACKAGE_NAME "jpeg-archiver")
set(CPACK_PACKAGE_VENDOR "Cyril Margorin")
set(CPACK_PACKAGE_CONTACT "Cyril Margorin <comargo@gmail.com>")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
if(BUILD_GUI)
    set(CPACK_PACKAGE_DESCRIPTION
"jpeg-archiver recompresses JPEG files to the lowest quality that still meets
a perceptual-similarity target (a re-implementation of the jpeg-recompress
algorithm of jpeg-archive). It ships a Qt 6 GUI (jpeg-archiver) and a
command-line tool (jpeg-archiver-cli).")
else()
    set(CPACK_PACKAGE_DESCRIPTION
"jpeg-archiver recompresses JPEG files to the lowest quality that still meets
a perceptual-similarity target (a re-implementation of the jpeg-recompress
algorithm of jpeg-archive). It ships the command-line tool
jpeg-archiver-cli.")
endif()
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")

# A source package contains only the checked-in tree: no build directories
# (anchored to the source directory, so a checkout under a path with "build"
# in it is fine), VCS data or personal files. CPack writes these values to
# CPackSourceConfig.cmake without escaping, so every backslash is doubled here,
# in the escaped source directory as in the patterns.
string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\\\\\1" source_dir_re "${PROJECT_SOURCE_DIR}")
set(CPACK_SOURCE_IGNORE_FILES
    "^${source_dir_re}/\\\\.git/"
    "^${source_dir_re}/\\\\.github/"
    "^${source_dir_re}/\\\\.claude/"
    "^${source_dir_re}/CLAUDE\\\\.local\\\\.md$"
    "^${source_dir_re}/CMakeUserPresets\\\\.json$"
    "^${source_dir_re}/[^/]*build[^/]*/"
    "\\\\.user$")

# The install prefix /usr of the DEB and the RPM is set per generator in
# packaging/cpack-generator.cmake (a global value would also put the source
# tarball under usr/).
set(CPACK_PROJECT_CONFIG_FILE "${PROJECT_SOURCE_DIR}/packaging/cpack-generator.cmake")
set(CPACK_STRIP_FILES ON)
# Explicit, so that a build under umask 002 (or a setgid directory) gives the
# same 0755 directories.
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

# DEB: dependencies on the distribution's Qt 6 come from dpkg-shlibdeps.
# libjpeg-turbo is linked statically, so it is not a dependency.
# qt6-qpa-plugins (the platform plugins, loaded at run time) is invisible to
# dpkg-shlibdeps: listed by hand (only with the GUI); CPack adds it to the
# generated list.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
if(BUILD_GUI)
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins")
endif()
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
# Adds share/doc/jpeg-archiver/copyright and changelog.gz to the DEB only (see
# the script).
list(APPEND CPACK_PRE_BUILD_SCRIPTS "${PROJECT_SOURCE_DIR}/packaging/deb/add-docs.cmake")

# RPM: Requires come from rpmbuild's automatic dependency generator.
# libjpeg-turbo is linked statically: its licenses (IJG, BSD-3-Clause, Zlib)
# are part of the expression, as are IQA (BSD-3-Clause) and the toolbar icons
# (Fugue Icons, CC-BY-3.0).
set(CPACK_RPM_PACKAGE_LICENSE "MIT AND BSD-3-Clause AND IJG AND Zlib AND CC-BY-3.0")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
# The %changelog entry is generated at cpack time (packaging/cpack-generator.cmake).
set(CPACK_RPM_PACKAGE_DESCRIPTION "${CPACK_PACKAGE_DESCRIPTION}")
set(CPACK_RPM_PACKAGE_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_RPM_PACKAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_DEBUGINFO_PACKAGE OFF)
# Directories that belong to other packages (filesystem, hicolor-icon-theme,
# desktop-file-utils...): the RPM must not claim them or dnf reports conflicts.
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/share/applications
    /usr/share/licenses
    /usr/share/icons
    /usr/share/icons/hicolor
    /usr/share/icons/hicolor/scalable
    /usr/share/icons/hicolor/scalable/apps)
foreach(size 16 24 32 48 64 128 256)
    list(APPEND CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
        /usr/share/icons/hicolor/${size}x${size}
        /usr/share/icons/hicolor/${size}x${size}/apps)
endforeach()

# Windows: ZIP and NSIS. Their settings are in packaging/cpack-generator.cmake;
# what that script needs from this configure step is passed in CPACK_JPEG_ARCHIVER_*
# variables (CPack writes every CPACK_* variable to CPackConfig.cmake).
# The ZIP has one top-level folder named like the package.
if(WIN32)
    set(CPACK_PACKAGE_FILE_NAME "jpeg-archiver-${PROJECT_VERSION}-win64")
    set(CPACK_JPEG_ARCHIVER_BUILD_GUI "${BUILD_GUI}")
    set(CPACK_JPEG_ARCHIVER_ICON "${PROJECT_SOURCE_DIR}/packaging/icons/jpeg-archiver.ico")
endif()

include(CPack)
