# Install rules beyond the targets: desktop file, icons and licenses.
# The executables are installed by cli/ and gui/. Included from the top-level
# CMakeLists.txt after GNUInstallDirs.

if(WIN32)
    set(JPEG_ARCHIVER_LICENSE_DIR "licenses")
else()
    set(JPEG_ARCHIVER_LICENSE_DIR "${CMAKE_INSTALL_DATAROOTDIR}/licenses/jpeg-archiver")
endif()

install(FILES LICENSE DESTINATION ${JPEG_ARCHIVER_LICENSE_DIR})
install(FILES third_party/iqa/LICENSE DESTINATION ${JPEG_ARCHIVER_LICENSE_DIR}/iqa)

# libjpeg-turbo's license files: only when libjpeg comes from a Conan package
# (CMakeDeps defines <name>_PACKAGE_FOLDER_<CONFIG>); a system libjpeg ships
# its own license through its distribution package.
# A Conan libjpeg without a license folder for the installed configuration is
# reported, not skipped silently.
set(jpeg_license_configs "")
set(jpeg_conan_folder_set FALSE)
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(folder "${libjpeg-turbo_PACKAGE_FOLDER_${config}}")
    if(folder)
        set(jpeg_conan_folder_set TRUE)
    endif()
    if(folder AND IS_DIRECTORY "${folder}/licenses")
        list(APPEND jpeg_license_configs ${config})
        install(DIRECTORY "${folder}/licenses/"
            DESTINATION ${JPEG_ARCHIVER_LICENSE_DIR}/libjpeg-turbo
            CONFIGURATIONS ${config}
            PATTERN "*.cmake" EXCLUDE)
    endif()
endforeach()
if(jpeg_conan_folder_set AND NOT jpeg_license_configs)
    message(WARNING "libjpeg-turbo comes from Conan, but no configuration has a license "
        "folder: its license will not be installed")
endif()
if(jpeg_license_configs)
    get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" build_type_upper)
    if(NOT multi_config AND NOT build_type_upper IN_LIST jpeg_license_configs)
        message(WARNING "libjpeg-turbo comes from Conan, but it has no license folder for "
            "CMAKE_BUILD_TYPE '${CMAKE_BUILD_TYPE}': its license will not be installed")
    endif()
    # CPack runs this script with its own policy settings: IN_LIST needs CMP0057.
    install(CODE "
        cmake_policy(SET CMP0057 NEW)
        string(TOUPPER \"\${CMAKE_INSTALL_CONFIG_NAME}\" config_upper)
        set(licensed_configs \"${jpeg_license_configs}\")
        if(NOT config_upper IN_LIST licensed_configs)
            message(WARNING \"libjpeg-turbo license not installed: no license folder for configuration '\${CMAKE_INSTALL_CONFIG_NAME}'\")
        endif()
    ")
endif()

if(BUILD_GUI)
    install(FILES gui/icons/NOTICE.md DESTINATION ${JPEG_ARCHIVER_LICENSE_DIR}/fugue-icons)

    if(NOT WIN32)
        install(FILES packaging/linux/ru.pp.tower.jpeg-archiver.desktop
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
        install(FILES packaging/icons/jpeg-archiver.svg
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps)
        foreach(size 16 24 32 48 64 128 256)
            install(FILES packaging/icons/${size}x${size}/jpeg-archiver.png
                DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/${size}x${size}/apps)
        endforeach()
    endif()
endif()
