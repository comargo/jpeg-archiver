# CPACK_PROJECT_CONFIG_FILE: included by CPack once per generator, with
# CPACK_GENERATOR set. The DEB and the RPM install under /usr (the install
# rules use GNUInstallDirs); the source package must not get a prefix.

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
