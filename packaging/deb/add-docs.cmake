# CPack pre-build script (CPACK_PRE_BUILD_SCRIPTS): adds the files only a DEB
# needs to the staging tree, so that a plain `cmake --install` is unchanged:
# the DEP-5 copyright file and a changelog.gz (Debian policy wants one; for a
# native package it is changelog.gz). The changelog is generated, one entry
# that points to the GitHub releases: the project keeps no Debian changelog.
# CPack runs the script for every generator: it does nothing for the others.

if(CPACK_GENERATOR STREQUAL "DEB")
    if(NOT CPACK_PACKAGING_INSTALL_PREFIX)
        set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    endif()
    set(doc_dir "${CPACK_TEMPORARY_DIRECTORY}${CPACK_PACKAGING_INSTALL_PREFIX}/share/doc/jpeg-archiver")
    file(MAKE_DIRECTORY "${doc_dir}")
    # Explicit permissions: the result must not depend on the umask.
    set(dir_permissions OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    set(file_permissions OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    # Every directory of the tree, which also clears a setgid bit inherited
    # from the build directory.
    file(CHMOD_RECURSE "${CPACK_TEMPORARY_DIRECTORY}" DIRECTORY_PERMISSIONS ${dir_permissions})
    file(COPY "${CMAKE_CURRENT_LIST_DIR}/copyright" DESTINATION "${doc_dir}"
        FILE_PERMISSIONS ${file_permissions})

    # string(TIMESTAMP) honours SOURCE_DATE_EPOCH.
    string(TIMESTAMP date "%a, %d %b %Y %H:%M:%S +0000" UTC)
    file(WRITE "${doc_dir}/changelog" "\
${CPACK_PACKAGE_NAME} (${CPACK_PACKAGE_VERSION}) unstable; urgency=medium

  * Release ${CPACK_PACKAGE_VERSION}. The changes of every release are listed at
    ${CPACK_PACKAGE_HOMEPAGE_URL}/releases

 -- ${CPACK_PACKAGE_CONTACT}  ${date}
")
    execute_process(COMMAND gzip -9n -f "${doc_dir}/changelog" COMMAND_ERROR_IS_FATAL ANY)
    file(CHMOD "${doc_dir}/changelog.gz" PERMISSIONS ${file_permissions})
endif()
