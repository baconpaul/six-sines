# A basic installer setup.
#
# Modified for products building clap first

function(add_clapfirst_installer)
    set(oneValueArgs
            INSTALLER_TARGET
            ASSET_OUTPUT_DIRECTORY
            PRODUCT_NAME
            INSTALLER_PREFIX
            EXTRA_ZIP_NAME  # appended after the system name, e.g. "-aarch64"
    )
    set(multiValueArgs
            TARGETS  # A list of plugin formats, "CLAP" "VST3" "AUV2"
    )
    cmake_parse_arguments(CIN "" "${oneValueArgs}" "${multiValueArgs}" ${ARGN} )

    if ("${CIN_INSTALLER_PREFIX}" STREQUAL "")
        message(FATAL_ERROR "You must set INSTALLER_PREFIX in add_clapfirst_installer")
    endif()

    if ("${CIN_PRODUCT_NAME}" STREQUAL "")
        message(FATAL_ERROR "You must set PRODUCT_NAME in add_clapfirst_installer")
    endif()

    if ("${CIN_ASSET_OUTPUT_DIRECTORY}" STREQUAL "")
        message(FATAL_ERROR "You must set ASSET_OUTPUT_DIRECTORY in add_clapfirst_installer")
    endif()

    set(TGT ${CIN_INSTALLER_TARGET})
    add_custom_target(${TGT})
    foreach (INST ${CIN_TARGETS})
        if (TARGET ${INST})
            message(STATUS "Adding ${INST} to ${TGT} target deps")
            add_dependencies(${TGT} ${INST})
        endif()
    endforeach()


    string(TIMESTAMP INST_DATE "%Y-%m-%d")
    # a v-tag build is named for its release; anything else is a dated nightly of the next one
    if ("${GIT_IMPLIED_DISPLAY_VERSION}" MATCHES "^v([0-9].*)$")
        set(INST_VERSION "${CMAKE_MATCH_1}")
    else()
        set(INST_VERSION "${CMAKE_PROJECT_VERSION}-nightly-${INST_DATE}-${GIT_COMMIT_HASH}")
    endif()
    message(STATUS "Installer version is ${INST_VERSION}")
    set(INST_ZIP ${CIN_INSTALLER_PREFIX}-${CMAKE_SYSTEM_NAME}${CIN_EXTRA_ZIP_NAME}-${INST_VERSION}.zip)
    message(STATUS "Zip File Name is ${INST_ZIP}")

    message(STATUS "PRODUCT NAME is ${CIN_PRODUCT_NAME}")

    if (APPLE)
        message(STATUS "Configuring for mac installer")
        add_custom_command(
                TARGET ${TGT}
                POST_BUILD
                USES_TERMINAL
                VERBATIM
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                COMMAND ${CMAKE_COMMAND} -E make_directory installer
                COMMAND echo ${CMAKE_SOURCE_DIR}/libs/sst/sst-plugininfra/scripts/installer_mac/make_installer.sh ${CIN_PRODUCT_NAME} ${CIN_ASSET_OUTPUT_DIR} ${CMAKE_SOURCE_DIR}/resources/installer_mac ${CMAKE_BINARY_DIR}/installer "${INST_VERSION}"
                COMMAND ${CMAKE_SOURCE_DIR}/libs/sst/sst-plugininfra/scripts/installer_mac/make_installer.sh ${CIN_PRODUCT_NAME} ${CIN_ASSET_OUTPUT_DIRECTORY} ${CMAKE_SOURCE_DIR}/resources/installer_mac ${CMAKE_BINARY_DIR}/installer "${INST_VERSION}"
        )
    elseif (WIN32)
        message(STATUS "Configuring for win installer")
        # the version has dots, so only drop the .zip
        cmake_path(REMOVE_EXTENSION INST_ZIP LAST_ONLY OUTPUT_VARIABLE WIN_INSTALLER)
        set(WINCOL ${CIN_ASSET_OUTPUT_DIRECTORY}/installer_copy)
        file(MAKE_DIRECTORY ${WINCOL})

        add_custom_target(${TGT}_wincollect)
        foreach (INST ${CIN_TARGETS})
            if (TARGET ${INST})
                message(STATUS "Copying ${INST} installer copy")
                add_dependencies(${TGT}_wincollect ${INST})
                add_custom_command(TARGET ${TGT}_wincollect
                        POST_BUILD
                        USES_TERMINAL
                        COMMAND cmake -E echo "Staging " $<TARGET_FILE:${INST}> " to " ${WINCOL}
                        COMMAND cmake -E copy "$<TARGET_FILE:${INST}>" "${WINCOL}"
                )
            endif()
        endforeach()

        add_dependencies(${TGT} ${TGT}_wincollect)

        # ${TGT} restages, which would overwrite the files ci has signed,
        # so _winpackage runs the same packaging without the build dependencies
        add_custom_target(${TGT}_winpackage)

        foreach (PKG ${TGT} ${TGT}_winpackage)
            add_custom_command(
                TARGET ${PKG}
                POST_BUILD
                USES_TERMINAL
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                COMMAND ${CMAKE_COMMAND} -E echo Building zip for windoes
                COMMAND ${CMAKE_COMMAND} -E make_directory installer
                COMMAND 7z a -r installer/${INST_ZIP} ${WINCOL}
            )

            if (TARGET innosetup::compiler)
                message(STATUS "Ejecting innosetup installer rules")
                add_dependencies(${PKG} innosetup::compiler)

                add_custom_command(
                        TARGET ${PKG}
                        POST_BUILD
                        USES_TERMINAL
                        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                        COMMAND ${CMAKE_COMMAND} -E echo Building exe installer for windows with $<TARGET_PROPERTY:innosetup::compiler,IMPORTED_LOCATION> compiler
                        COMMAND ${CMAKE_COMMAND} -E make_directory installer
                        COMMAND innosetup::compiler
                            /O"${CMAKE_BINARY_DIR}/installer"
                            /F"${WIN_INSTALLER}"
                            /DName="${PRODUCT_NAME}"
                            /DNameCondensed="${PRODUCT_NAME}"
                            /DVersion="${INST_VERSION}"
                            /DID="2cfbe819-3947-4c10-93cc-03a2896fdfec"
                            /DPublisher="BaconPaul"
                            /DCLAP /DVST3 /DVST3_IS_SINGLE_FILE /DSA
                            /DIcon="${CMAKE_SOURCE_DIR}/resources/icon/SixSinesIcon.ico"
                            /DBanner="${CMAKE_SOURCE_DIR}/resources/SideQuestBanner.png"
                            /DArch="x64compatible"
                            /DLicense="${CMAKE_SOURCE_DIR}/resources/LICENSE_GPL3"
                            /DStagedAssets="${WINCOL}"
                            "$<TARGET_PROPERTY:innosetup::compiler,INSTALL_SCRIPT>"
                )
            endif()
        endforeach()

    else ()
        message(STATUS "Basic Installer: Target is installer/${OBXF_ZIP}")
        add_custom_command(
                TARGET ${TGT}
                POST_BUILD
                WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                COMMAND ${CMAKE_COMMAND} -E make_directory installer
                COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/resources/LICENSE_GPL3 ${CIN_ASSET_OUTPUT_DIRECTORY}
                COMMAND ${CMAKE_COMMAND} -E tar cvf installer/${INST_ZIP} --format=zip ${CIN_ASSET_OUTPUT_DIRECTORY}/
                COMMAND ${CMAKE_COMMAND} -E echo "Installer in: installer/${INST_ZIP}")

        # non-debian hosts still get the zip
        find_program(INST_DPKG_DEB dpkg-deb)
        if (INST_DPKG_DEB)
            set(INST_DEB ${CIN_INSTALLER_PREFIX}-${CMAKE_SYSTEM_NAME}${CIN_EXTRA_ZIP_NAME}-${INST_VERSION}.deb)
            if ("${GIT_IMPLIED_DISPLAY_VERSION}" MATCHES "^v([0-9].*)$")
                set(INST_DEB_VERSION "${CMAKE_MATCH_1}")
            else()
                set(INST_DEB_VERSION "NIGHTLY-${INST_DATE}-${GIT_COMMIT_HASH}")
            endif()
            message(STATUS "Deb File Name is ${INST_DEB} with version ${INST_DEB_VERSION}")

            add_custom_command(
                    TARGET ${TGT}
                    POST_BUILD
                    USES_TERMINAL
                    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
                    COMMAND ${CMAKE_COMMAND} -E env DEB_BASE_VERSION=${CMAKE_PROJECT_VERSION_MAJOR}.${CMAKE_PROJECT_VERSION_MINOR}.${CMAKE_PROJECT_VERSION_PATCH}
                        ${CMAKE_SOURCE_DIR}/scripts/installer_linux/make_deb.sh ${CIN_ASSET_OUTPUT_DIRECTORY} ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR}/installer/${INST_DEB} "${INST_DEB_VERSION}"
                    COMMAND ${CMAKE_COMMAND} -E echo "Deb in: installer/${INST_DEB}"
            )
        endif ()

    endif ()
endfunction()
