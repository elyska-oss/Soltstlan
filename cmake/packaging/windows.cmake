# windows specific packaging
install(TARGETS sunshine RUNTIME DESTINATION "." COMPONENT application)

# Hardening: include zlib1.dll (loaded via LoadLibrary() in openssl's libcrypto.a)
install(FILES "${ZLIB_RUNTIME}" DESTINATION "." COMPONENT application)

# Adding tools
install(TARGETS dxgi-info RUNTIME DESTINATION "tools" COMPONENT dxgi)
install(TARGETS audio-info RUNTIME DESTINATION "tools" COMPONENT audio)

# Mandatory tools
install(TARGETS sunshinesvc RUNTIME DESTINATION "tools" COMPONENT application)

set(SOLTSTLAN_VDA_PACKAGE "" CACHE PATH "Unpacked, pinned private Windows 11 x64 display kit")
if(SOLTSTLAN_VDA_PACKAGE)
    include("${CMAKE_CURRENT_LIST_DIR}/virtual_display.cmake")
else()
# Never install the inherited self-issued certificate or partial driver payload.
# This optional component is inventory-only until a production release is approved.
install(FILES "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/drivers/sudovda/manage-sudovda.ps1"
        DESTINATION "scripts"
        COMPONENT sudovda)
set(CPACK_COMPONENT_SUDOVDA_DISPLAY_NAME "Virtual display (SudoVDA inventory)")
set(CPACK_COMPONENT_SUDOVDA_DESCRIPTION "Inspect existing drivers and trust. No approved driver is bundled.")
set(CPACK_COMPONENT_SUDOVDA_GROUP "Scripts")
set(CPACK_COMPONENT_SUDOVDA_DISABLED true)
endif()

install(FILES "${CMAKE_SOURCE_DIR}/LICENSE" "${CMAKE_SOURCE_DIR}/NOTICE"
        DESTINATION "." COMPONENT application)

# Mandatory scripts
install(DIRECTORY "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/service/"
        DESTINATION "scripts"
        COMPONENT assets)

# Configurable options for the service
install(DIRECTORY "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/autostart/"
        DESTINATION "scripts"
        COMPONENT autostart)

# scripts
# Refresh the managed cleanup code even when an upgrade deselects firewall
# support. Never run an older installation's deletion script.
install(FILES "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/firewall/firewall.ps1"
              "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/firewall/delete-firewall-rule.bat"
        DESTINATION "scripts"
        COMPONENT assets)
install(FILES "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/firewall/add-firewall-rule.bat"
        DESTINATION "scripts"
        COMPONENT firewall)

# Windows assets
install(DIRECTORY "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/assets/"
        DESTINATION "${SUNSHINE_ASSETS_DIR}"
        COMPONENT assets)

# copy assets (excluding shaders) to build directory, for running without install
file(COPY "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/assets/"
        DESTINATION "${CMAKE_BINARY_DIR}/assets"
        PATTERN "shaders" EXCLUDE)
# use junction for shaders directory
cmake_path(CONVERT "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/assets/shaders"
        TO_NATIVE_PATH_LIST shaders_in_build_src_native)
cmake_path(CONVERT "${CMAKE_BINARY_DIR}/assets/shaders" TO_NATIVE_PATH_LIST shaders_in_build_dest_native)
execute_process(COMMAND cmd.exe /c mklink /J "${shaders_in_build_dest_native}" "${shaders_in_build_src_native}")

set(CPACK_PACKAGE_ICON "${PROJECT_ICON_PATH}")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION}${vda_suffix}-Windows-x64")
else()
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION}-Windows-${CMAKE_SYSTEM_PROCESSOR}")
endif()

# The name of the directory that will be created in C:/Program files/
set(CPACK_PACKAGE_INSTALL_DIRECTORY "${CPACK_PACKAGE_NAME}")

# Setting components groups and dependencies
set(CPACK_COMPONENT_GROUP_CORE_EXPANDED true)

# sunshine binary
set(CPACK_COMPONENT_APPLICATION_DISPLAY_NAME "${CMAKE_PROJECT_NAME}")
set(CPACK_COMPONENT_APPLICATION_DESCRIPTION "${CMAKE_PROJECT_NAME} main application and required components.")
set(CPACK_COMPONENT_APPLICATION_GROUP "Core")
set(CPACK_COMPONENT_APPLICATION_REQUIRED true)
set(CPACK_COMPONENT_APPLICATION_DEPENDS assets)

# service auto-start script
set(CPACK_COMPONENT_AUTOSTART_DISPLAY_NAME "Launch on Startup")
set(CPACK_COMPONENT_AUTOSTART_DESCRIPTION "Start Soltstlan Service at boot and run the host in the active Windows session.")
set(CPACK_COMPONENT_AUTOSTART_GROUP "Core")
set(CPACK_COMPONENT_AUTOSTART_DISABLED false)

# assets
set(CPACK_COMPONENT_ASSETS_DISPLAY_NAME "Required Assets")
set(CPACK_COMPONENT_ASSETS_DESCRIPTION "Shaders, default box art, and web UI.")
set(CPACK_COMPONENT_ASSETS_GROUP "Core")
set(CPACK_COMPONENT_ASSETS_REQUIRED true)

# audio tool
set(CPACK_COMPONENT_AUDIO_DISPLAY_NAME "audio-info")
set(CPACK_COMPONENT_AUDIO_DESCRIPTION "CLI tool providing information about sound devices.")
set(CPACK_COMPONENT_AUDIO_GROUP "Tools")

# display tool
set(CPACK_COMPONENT_DXGI_DISPLAY_NAME "dxgi-info")
set(CPACK_COMPONENT_DXGI_DESCRIPTION "CLI tool providing information about graphics cards and displays.")
set(CPACK_COMPONENT_DXGI_GROUP "Tools")

# firewall scripts
set(CPACK_COMPONENT_FIREWALL_DISPLAY_NAME "Add Firewall Exclusions")
set(CPACK_COMPONENT_FIREWALL_DESCRIPTION "Allow Soltstlan on private local subnets.")
set(CPACK_COMPONENT_FIREWALL_GROUP "Scripts")

if(SOLTSTLAN_ENABLE_VIGEM)
    # ViGEmBus installer
    set(VIGEMBUS_INSTALLER "${CMAKE_BINARY_DIR}/vigembus_installer.exe")
    file(DOWNLOAD
            "https://github.com/nefarius/ViGEmBus/releases/download/v1.21.442.0/ViGEmBus_1.21.442_x64_x86_arm64.exe"
            ${VIGEMBUS_INSTALLER}
            TLS_VERIFY ON
            SHOW_PROGRESS
            EXPECTED_HASH SHA256=155c50f1eec07bdc28d2f61a3e3c2c6c132fee7328412de224695f89143316bc
            TIMEOUT 60
    )
    install(FILES ${VIGEMBUS_INSTALLER}
            DESTINATION "scripts"
            RENAME "vigembus_installer.exe"
            COMPONENT gamepad)
    install(DIRECTORY "${SUNSHINE_SOURCE_ASSETS_DIR}/windows/misc/gamepad/"
            DESTINATION "scripts"
            COMPONENT gamepad)
    set(CPACK_COMPONENT_GAMEPAD_DISPLAY_NAME "Virtual Gamepad")
    set(CPACK_COMPONENT_GAMEPAD_DESCRIPTION "Install the shared ViGEmBus driver if needed.")
    set(CPACK_COMPONENT_GAMEPAD_GROUP "Scripts")
    set(CPACK_COMPONENT_GAMEPAD_DISABLED true)
endif()

# include specific packaging
include(${CMAKE_MODULE_PATH}/packaging/windows_nsis.cmake)
include(${CMAKE_MODULE_PATH}/packaging/windows_wix.cmake)
