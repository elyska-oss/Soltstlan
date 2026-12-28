# Keep the uninstall key stable across upgrades.
set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "Soltstlan")
set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
set(CPACK_NSIS_DISPLAY_NAME "Soltstlan")
set(CPACK_NSIS_PACKAGE_NAME "Soltstlan")
set(CPACK_NSIS_UNINSTALL_NAME "Uninstall-Soltstlan")
set(CPACK_NSIS_INSTALLED_ICON_NAME "soltstlan.exe")
set(CPACK_NSIS_MODIFY_PATH OFF)
# CPack otherwise silently runs the previous uninstaller on /S, including its
# legacy name-based firewall cleanup. Retain selections and upgrade in place.
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL OFF)
set(CPACK_NSIS_MANIFEST_DPI_AWARE true)
set(CPACK_NSIS_URL_INFO_ABOUT "${CMAKE_PROJECT_HOMEPAGE_URL}")
set(CPACK_NSIS_HELP_LINK "${SUNSHINE_PUBLISHER_ISSUE_URL}")
set(CPACK_NSIS_MUI_ICON "${PROJECT_ICON_PATH}")
set(CPACK_NSIS_MUI_UNIICON "${PROJECT_ICON_PATH}")

# CPack runs EXTRA_PREINSTALL_COMMANDS after it extracts component files.
# Inject the destination check ahead of them, keeping the rest of CPack's template.
set(nsis_template "${CMAKE_ROOT}/Modules/Internal/CPack/NSIS.template.in")
file(READ "${nsis_template}" nsis_contents)
set(component_marker "@CPACK_NSIS_COMPONENT_SECTIONS@")
if(NOT nsis_contents MATCHES "${component_marker}")
    message(FATAL_ERROR "Review the NSIS destination guard for this CPack version")
endif()
# Native makensis fails to resolve absolute !include paths with forward slashes.
set(nsis_hook "${CMAKE_CURRENT_LIST_DIR}/soltstlan.nsh")
cmake_path(NATIVE_PATH nsis_hook nsis_hook_native)
string(REPLACE "${component_marker}"
        "!include \"${nsis_hook_native}\"
${component_marker}"
        nsis_contents "${nsis_contents}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/nsis/NSIS.template.in" "${nsis_contents}")
set(CPACK_MODULE_PATH "${CMAKE_CURRENT_BINARY_DIR}/nsis;${CMAKE_MODULE_PATH}")

set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "!insertmacro SoltstlanInstall")
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "!insertmacro SoltstlanUninstall")
set(CPACK_NSIS_CREATE_ICONS_EXTRA "!insertmacro SoltstlanShortcut")
set(CPACK_NSIS_DELETE_ICONS_EXTRA "!insertmacro SoltstlanRemoveShortcut")
