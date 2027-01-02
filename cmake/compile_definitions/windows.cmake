# windows specific compile definitions

add_compile_definitions(SUNSHINE_PLATFORM="windows")

enable_language(RC)
set(CMAKE_RC_COMPILER windres)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")

# gcc complains about misleading indentation in some mingw includes
list(APPEND SUNSHINE_COMPILE_OPTIONS -Wno-misleading-indentation)

# see gcc bug 98723
add_definitions(-DUSE_BOOST_REGEX)

# curl
add_definitions(-DCURL_STATICLIB)
include_directories(SYSTEM ${CURL_STATIC_INCLUDE_DIRS})
link_directories(${CURL_STATIC_LIBRARY_DIRS})

# miniupnpc
add_definitions(-DMINIUPNP_STATICLIB)

# extra tools/binaries for audio/display devices
add_subdirectory(tools)  # todo - this is temporary, only tools for Windows are needed, for now

# nvidia
include_directories(SYSTEM "${CMAKE_SOURCE_DIR}/third-party/nvapi-open-source-sdk")
file(GLOB NVPREFS_FILES CONFIGURE_DEPENDS
        "${CMAKE_SOURCE_DIR}/third-party/nvapi-open-source-sdk/*.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/nvprefs/*.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/nvprefs/*.h")

option(SOLTSTLAN_ENABLE_VIGEM "Build legacy Windows gamepad emulation and package the optional ViGEmBus installer" OFF)
if(SOLTSTLAN_ENABLE_VIGEM)
    if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/src/ViGEmClient.cpp")
        message(FATAL_ERROR "Run bash scripts/windows-submodules.sh --with-vigem before enabling ViGEm")
    endif()
    add_compile_definitions(SOLTSTLAN_ENABLE_VIGEM=1)
    include_directories(SYSTEM "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include")
endif()

if(NOT DEFINED PROJECT_ICON_PATH)
    set(PROJECT_ICON_PATH "${SUNSHINE_SOURCE_ASSETS_DIR}/common/assets/web/public/images/soltstlan.ico")
endif()

# Keep windres command lines short and avoid shell quoting in version strings.
configure_file(src/platform/windows/version.h.in soltstlan-version.h @ONLY)
foreach(resource IN ITEMS sunshine_rc_object service_rc_object)
    add_library(${resource} OBJECT "${CMAKE_SOURCE_DIR}/src/platform/windows/windows.rc")
    set_target_properties(${resource} PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")
endforeach()
target_compile_definitions(service_rc_object PRIVATE SOLTSTLAN_SERVICE)
target_sources(sunshinesvc PRIVATE $<TARGET_OBJECTS:service_rc_object>)

set(PLATFORM_TARGET_FILES
        "${CMAKE_SOURCE_DIR}/src/physical_display.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/physical_outputs.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/publish.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/misc.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/misc.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/input.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/display.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/display_base.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/display_vram.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/display_ram.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/display_wgc.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/dpi_scale_policy.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/dpi_scale.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/dpi_scale.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/audio.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/silence_pacer.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/virtual_display.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/virtual_display.cpp"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/utils.h"
        "${CMAKE_SOURCE_DIR}/src/platform/windows/utils.cpp"
        "${CMAKE_SOURCE_DIR}/third-party/sudovda/sudovda-ioctl.h"
        "${CMAKE_SOURCE_DIR}/third-party/sudovda/sudovda.h"
        ${NVPREFS_FILES})

if(SOLTSTLAN_ENABLE_VIGEM)
    list(APPEND PLATFORM_TARGET_FILES
            "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/src/ViGEmClient.cpp"
            "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include/ViGEm/Client.h"
            "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include/ViGEm/Common.h"
            "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include/ViGEm/Util.h"
            "${CMAKE_SOURCE_DIR}/third-party/ViGEmClient/include/ViGEm/km/BusShared.h")
endif()

set(OPENSSL_LIBRARIES
        libssl.a
        libcrypto.a)

list(PREPEND PLATFORM_LIBRARIES
        ${CURL_STATIC_LIBRARIES}
        avrt
        d3d11
        D3DCompiler
        dwmapi
        dxgi
        iphlpapi
        ksuser
        libssp.a
        libstdc++.a
        libwinpthread.a
        minhook::minhook
        ntdll
        setupapi
        shlwapi
        synchronization.lib
        userenv
        ws2_32
        wsock32
)

if(SUNSHINE_ENABLE_TRAY)
    list(APPEND PLATFORM_TARGET_FILES
            "${CMAKE_SOURCE_DIR}/third-party/tray/src/tray_windows.c")
endif()
