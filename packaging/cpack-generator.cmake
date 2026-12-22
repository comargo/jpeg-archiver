# CPACK_PROJECT_CONFIG_FILE: included by CPack once per generator, with
# CPACK_GENERATOR set. Per-generator settings go here, in a section of their
# own; a global value would also reach the source package (a prefix, for one).
# What a section needs from the configure step comes in CPACK_JPEG_ARCHIVER_*
# variables set in packaging/CPack.cmake.
#
# DEB, RPM: install under /usr (the install rules use GNUInstallDirs); the
# source package must not get a prefix.

if(CPACK_GENERATOR STREQUAL "DEB" OR CPACK_GENERATOR STREQUAL "RPM")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
endif()

# One RPM %changelog entry, generated when cpack runs, like the DEB's
# changelog (CPack's placeholder is dated 2010, and rpmbuild clamps the file
# times to the newest changelog date). string(TIMESTAMP) honours
# SOURCE_DATE_EPOCH from cpack's environment.
if(CPACK_GENERATOR STREQUAL "RPM")
    string(TIMESTAMP rpm_changelog_date "%a %b %d %Y" UTC)
    file(WRITE "${CPACK_PACKAGE_DIRECTORY}/rpm-changelog" "\
* ${rpm_changelog_date} ${CPACK_PACKAGE_CONTACT} - ${CPACK_PACKAGE_VERSION}-1
- Release ${CPACK_PACKAGE_VERSION}. The changes of every release are listed at
  ${CPACK_PACKAGE_HOMEPAGE_URL}/releases
")
    set(CPACK_RPM_CHANGELOG_FILE "${CPACK_PACKAGE_DIRECTORY}/rpm-changelog")
endif()

# ZIP (Windows): the portable package, one top-level folder named like the
# package (jpeg-archiver-<version>-win64/).
if(CPACK_GENERATOR STREQUAL "ZIP")
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
endif()

# NSIS (Windows): the installer. The executables are in the install root
# (CMAKE_INSTALL_BINDIR is "." on Windows). NSIS wants native paths (backslashes).
if(CPACK_GENERATOR STREQUAL "NSIS")
    file(TO_NATIVE_PATH "${CPACK_JPEG_ARCHIVER_ICON}" nsis_icon)
    set(CPACK_NSIS_MUI_ICON "${nsis_icon}")
    set(CPACK_NSIS_MUI_UNIICON "${nsis_icon}")

    # C:\Program Files\jpeg-archiver, no version in the folder or the registry
    # key: a newer version replaces the installed one
    # (CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL runs its uninstaller first).
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "jpeg-archiver")
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "jpeg-archiver")
    set(CPACK_NSIS_DISPLAY_NAME "jpeg-archiver ${CPACK_PACKAGE_VERSION}")
    set(CPACK_NSIS_PACKAGE_NAME "jpeg-archiver")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_URL_INFO_ABOUT "${CPACK_PACKAGE_HOMEPAGE_URL}")
    set(CPACK_NSIS_HELP_LINK "${CPACK_PACKAGE_HOMEPAGE_URL}")
    set(CPACK_NSIS_CONTACT "${CPACK_PACKAGE_CONTACT}")

    # An optional PATH entry for jpeg-archiver-cli: the installer's options
    # page offers it, "do not add" is the default (and what /S does).
    set(CPACK_NSIS_MODIFY_PATH ON)
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")

    # The Start menu shortcut, with the icon of the executable.
    if(CPACK_JPEG_ARCHIVER_BUILD_GUI)
        set(CPACK_PACKAGE_EXECUTABLES "jpeg-archiver" "jpeg-archiver")
        # The options page (MODIFY_PATH) has a desktop icon checkbox.
        set(CPACK_CREATE_DESKTOP_LINKS "jpeg-archiver")
        set(CPACK_NSIS_INSTALLED_ICON_NAME "jpeg-archiver.exe")
    else()
        set(CPACK_NSIS_INSTALLED_ICON_NAME "jpeg-archiver-cli.exe")
    endif()
endif()
