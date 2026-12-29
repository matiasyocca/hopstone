#
# SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
#
# SPDX-License-Identifier: MIT
# Packaging and install layout for CardputerZero Debian builds.

include(GNUInstallDirs)

set(APP_DISPLAY_NAME "Hopstone" CACHE STRING "Human-readable application name used by launchers")
set(APP_DEBIAN_REVISION "rev1" CACHE STRING "Debian package revision/vendor suffix")
set(APP_DEBIAN_ARCHITECTURE "arm64" CACHE STRING "Debian package architecture")
set(APP_MAINTAINER "Matias Alejandro Yocca <5626046+matiasyocca@users.noreply.github.com>" CACHE STRING "Debian package maintainer")
set(APP_PACKAGE_DESCRIPTION "Send files to and receive files from nearby Android phones, using their Quick Share" CACHE STRING "Debian package summary")

set(APP_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/package")
configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/templates/app.desktop.in"
    "${APP_GENERATED_DIR}/${PROJECT_NAME}.desktop"
    @ONLY
)

install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/config/hopstone.conf"
    DESTINATION "/etc"
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/${APP_NAME}/fonts"
    PATTERN ".DS_Store" EXCLUDE
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets/images/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/APPLaunch/share/images"
    FILES_MATCHING
    PATTERN "hopstone.png"
    PATTERN "hopstone_80.png"
    PATTERN "hopstone_100.png"
)

install(FILES "${APP_GENERATED_DIR}/${PROJECT_NAME}.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/APPLaunch/applications"
)

# The engine is built apart from this project, so check for it when packaging and
# not when configuring: a plain build of the UI needs no engine.
install(CODE "
    set(engine_binary \"${QUICKSHARE_ENGINE_BINARY}\")
    if(engine_binary STREQUAL \"\")
        message(FATAL_ERROR
            \"QUICKSHARE_ENGINE_BINARY is not set, so the package would have no transfer engine. \"
            \"Build the engine for arm64, then configure with \"
            \"-DQUICKSHARE_ENGINE_BINARY=/path/to/quickshare-engine.\")
    endif()
    if(NOT EXISTS \"\${engine_binary}\" OR IS_DIRECTORY \"\${engine_binary}\")
        message(FATAL_ERROR \"QUICKSHARE_ENGINE_BINARY is not a file: \${engine_binary}\")
    endif()
    file(READ \"\${engine_binary}\" engine_magic LIMIT 20 HEX)
    if(\"${APP_DEBIAN_ARCHITECTURE}\" STREQUAL \"arm64\" AND NOT engine_magic MATCHES \"^7f454c460201.*b700$\")
        message(FATAL_ERROR \"QUICKSHARE_ENGINE_BINARY is not an arm64 program: \${engine_binary}\")
    endif()
    file(INSTALL DESTINATION \"\${CMAKE_INSTALL_PREFIX}/lib/hopstone\"
        TYPE PROGRAM FILES \"\${engine_binary}\" RENAME \"quickshare-engine\")
")

# Lets the engine make temporary Wi-Fi connections; the file says why it's needed.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/49-hopstone.rules"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/rules.d"
)

install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/LICENSE.txt"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
    RENAME "third-party-assets-license.txt"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
    RENAME "copyright"
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/dist")
set(CPACK_PACKAGE_NAME "${PROJECT_NAME}")
set(CPACK_PACKAGE_VENDOR "${APP_MAINTAINER}")
set(CPACK_PACKAGE_CONTACT "${APP_MAINTAINER}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${APP_PACKAGE_DESCRIPTION}")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}_${PROJECT_VERSION}_${APP_DEBIAN_REVISION}_${APP_DEBIAN_ARCHITECTURE}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")

set(CPACK_DEBIAN_PACKAGE_NAME "${PROJECT_NAME}")
set(CPACK_DEBIAN_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_DEBIAN_PACKAGE_RELEASE "${APP_DEBIAN_REVISION}")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${APP_DEBIAN_ARCHITECTURE}")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${APP_MAINTAINER}")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
# bluez and network-manager are for the engine, which drives them over D-Bus.
set(APP_DEBIAN_DEPENDS "libc6, libstdc++6, libgcc-s1, libfreetype6, libpng16-16, zlib1g, bluez, network-manager")
if(FMT_INCLUDE_DIR AND FMT_LIBRARY)
    string(APPEND APP_DEBIAN_DEPENDS ", libfmt10")
endif()
set(CPACK_DEBIAN_PACKAGE_DEPENDS "${APP_DEBIAN_DEPENDS}")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
# The app's earlier names. They use the same radio, so installing this one removes them. The three
# fields together are Debian's way to rename a package without a transitional one.
set(APP_EARLIER_PACKAGES "vecino, quickshare-zero")
set(CPACK_DEBIAN_PACKAGE_PROVIDES "${APP_EARLIER_PACKAGES}")
set(CPACK_DEBIAN_PACKAGE_CONFLICTS "${APP_EARLIER_PACKAGES}")
set(CPACK_DEBIAN_PACKAGE_REPLACES "${APP_EARLIER_PACKAGES}")
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION TRUE)

configure_file(
    "${CMAKE_CURRENT_LIST_DIR}/templates/conffiles.in"
    "${APP_GENERATED_DIR}/conffiles"
    @ONLY
)
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${APP_GENERATED_DIR}/conffiles")

include(CPack)
