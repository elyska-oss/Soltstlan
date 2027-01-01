#
# Loads FFmpeg pre-compiled binaries from the prebuilt staging directory,
# the legacy build-deps submodule, or a user-specified FFMPEG_PREPARED_BINARIES path.
#
include_guard(GLOBAL)

if(NOT DEFINED FFMPEG_PLATFORM_LIBRARIES)
    if(WIN32)
        set(FFMPEG_PLATFORM_LIBRARIES mfplat ole32 strmiids mfuuid vpl)
    elseif(FREEBSD)
        set(FFMPEG_PLATFORM_LIBRARIES va va-drm va-x11 X11)
    elseif(UNIX AND NOT APPLE)
        set(FFMPEG_PLATFORM_LIBRARIES numa va va-drm va-x11 X11)
    endif()
endif()

if(NOT DEFINED FFMPEG_PREPARED_BINARIES)
    set(_sunshine_ffmpeg_prebuilt
            "${CMAKE_SOURCE_DIR}/third-party/ffmpeg-prebuilt/${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
    set(_sunshine_ffmpeg_build_deps
            "${CMAKE_SOURCE_DIR}/third-party/build-deps/dist/${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

    if(EXISTS "${_sunshine_ffmpeg_prebuilt}/lib/libavcodec.a")
        set(FFMPEG_PREPARED_BINARIES "${_sunshine_ffmpeg_prebuilt}")
    elseif(EXISTS "${_sunshine_ffmpeg_build_deps}/lib/libavcodec.a")
        set(FFMPEG_PREPARED_BINARIES "${_sunshine_ffmpeg_build_deps}")
    else()
        message(FATAL_ERROR
                "FFmpeg pre-compiled binaries not found at ${_sunshine_ffmpeg_prebuilt} or ${_sunshine_ffmpeg_build_deps}. "
                "On Windows, run 'bash scripts/windows-submodules.sh' first. "
                "Optionally, pass -DFFMPEG_PREPARED_BINARIES=<path> to specify a prepared FFmpeg directory.")
    endif()
    unset(_sunshine_ffmpeg_prebuilt)
    unset(_sunshine_ffmpeg_build_deps)
endif()

message(STATUS "Using FFmpeg pre-compiled binaries at ${FFMPEG_PREPARED_BINARIES}")

# Fallback static library list for packages without relocatable pkg-config metadata.
set(FFMPEG_LIBRARIES
        "${FFMPEG_PREPARED_BINARIES}/lib/libavcodec.a"
        "${FFMPEG_PREPARED_BINARIES}/lib/libswscale.a"
        "${FFMPEG_PREPARED_BINARIES}/lib/libavutil.a"
        "${FFMPEG_PREPARED_BINARIES}/lib/libcbs.a"
)
foreach(_sunshine_ffmpeg_optional_lib libSvtAv1Enc.a libx264.a libx265.a libhdr10plus.a libopus.a libvpl.a)
    if(EXISTS "${FFMPEG_PREPARED_BINARIES}/lib/${_sunshine_ffmpeg_optional_lib}")
        list(APPEND FFMPEG_LIBRARIES "${FFMPEG_PREPARED_BINARIES}/lib/${_sunshine_ffmpeg_optional_lib}")
    endif()
endforeach()
unset(_sunshine_ffmpeg_optional_lib)
list(APPEND FFMPEG_LIBRARIES ${FFMPEG_PLATFORM_LIBRARIES})

# Packages with relocatable pkg-config files supply the complete static dependency list.
set(_sunshine_ffmpeg_pc "${FFMPEG_PREPARED_BINARIES}/lib/pkgconfig/libavcodec.pc")
set(_sunshine_ffmpeg_relocatable -1)
if(EXISTS "${_sunshine_ffmpeg_pc}")
    file(READ "${_sunshine_ffmpeg_pc}" _sunshine_ffmpeg_metadata LIMIT 512)
    string(FIND "${_sunshine_ffmpeg_metadata}" "prefix=\${pcfiledir}/../.." _sunshine_ffmpeg_relocatable)
endif()
if(_sunshine_ffmpeg_relocatable GREATER_EQUAL 0)
    # Refresh cached paths when the package or system library search policy changes.
    get_cmake_property(_sunshine_cache_variables CACHE_VARIABLES)
    foreach(variable IN LISTS _sunshine_cache_variables)
        if(variable MATCHES "^(pkgcfg_lib_|__pkg_config_checked_)?SUNSHINE_BUNDLED_(FFMPEG|OPUS)")
            unset(${variable} CACHE)
        endif()
    endforeach()
    foreach(variable PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR)
        if(DEFINED ENV{${variable}})
            set(_sunshine_saved_${variable} "$ENV{${variable}}")
        else()
            unset(_sunshine_saved_${variable})
        endif()
    endforeach()
    set(_sunshine_saved_pkg_config_argn "${PKG_CONFIG_ARGN}")

    set(ENV{PKG_CONFIG_PATH} "${FFMPEG_PREPARED_BINARIES}/lib/pkgconfig")
    set(ENV{PKG_CONFIG_LIBDIR} "$ENV{PKG_CONFIG_PATH}")
    unset(ENV{PKG_CONFIG_SYSROOT_DIR})
    set(PKG_CONFIG_ARGN --static)
    if(WIN32)
        set(_sunshine_saved_library_suffixes "${CMAKE_FIND_LIBRARY_SUFFIXES}")
        set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
    endif()

    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SUNSHINE_BUNDLED_FFMPEG REQUIRED IMPORTED_TARGET GLOBAL libcbs libavcodec libswscale libavutil)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Explicit shared compiler runtimes bypass -static-libstdc++/-static-libgcc.
        get_target_property(_sunshine_ffmpeg_link_libraries
                PkgConfig::SUNSHINE_BUNDLED_FFMPEG INTERFACE_LINK_LIBRARIES)
        list(FILTER _sunshine_ffmpeg_link_libraries EXCLUDE
                REGEX "(^|/)(lib)?(stdc\\+\\+|gcc_s)(\\.[^/]*)?$")
        set_property(TARGET PkgConfig::SUNSHINE_BUNDLED_FFMPEG PROPERTY
                INTERFACE_LINK_LIBRARIES "${_sunshine_ffmpeg_link_libraries}")
    endif()
    if(EXISTS "${FFMPEG_PREPARED_BINARIES}/lib/libopus.a")
        pkg_check_modules(SUNSHINE_BUNDLED_OPUS REQUIRED IMPORTED_TARGET GLOBAL opus)
        # Map the bare `opus` link entry in compile_definitions/common.cmake to the
        # bundled static archive so audio.cpp and libavcodec share one Opus library.
        if(TARGET PkgConfig::SUNSHINE_BUNDLED_OPUS AND NOT TARGET opus)
            add_library(opus INTERFACE IMPORTED GLOBAL)
            target_link_libraries(opus INTERFACE PkgConfig::SUNSHINE_BUNDLED_OPUS)
        endif()
    endif()

    foreach(variable PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR)
        if(DEFINED _sunshine_saved_${variable})
            set(ENV{${variable}} "${_sunshine_saved_${variable}}")
        else()
            unset(ENV{${variable}})
        endif()
    endforeach()
    set(PKG_CONFIG_ARGN "${_sunshine_saved_pkg_config_argn}")
    if(WIN32)
        set(CMAKE_FIND_LIBRARY_SUFFIXES "${_sunshine_saved_library_suffixes}")
    endif()
    set(FFMPEG_LIBRARIES PkgConfig::SUNSHINE_BUNDLED_FFMPEG)
endif()

set(FFMPEG_INCLUDE_DIRS "${FFMPEG_PREPARED_BINARIES}/include")

# Do not let bundled ffnvcodec headers (e.g. SDK 13.1 in FFmpeg 8.1) shadow
# Soltstlan's pinned third-party/nv-codec-headers (SDK 12.0), because
# compile_definitions/common.cmake prepends FFMPEG_INCLUDE_DIRS with BEFORE.
set(_sunshine_ffmpeg_exclude_patterns)
if(IS_DIRECTORY "${FFMPEG_INCLUDE_DIRS}/ffnvcodec" AND
   EXISTS "${CMAKE_SOURCE_DIR}/third-party/nv-codec-headers/include/ffnvcodec/nvEncodeAPI.h")
    list(APPEND _sunshine_ffmpeg_exclude_patterns PATTERN "ffnvcodec" EXCLUDE)
endif()
if(UNIX AND NOT APPLE AND IS_DIRECTORY "${FFMPEG_INCLUDE_DIRS}/va")
    list(APPEND _sunshine_ffmpeg_exclude_patterns PATTERN "va" EXCLUDE)
endif()

if(_sunshine_ffmpeg_exclude_patterns)
    set(_sunshine_orig_include "${FFMPEG_INCLUDE_DIRS}")
    set(_sunshine_filtered_include "${CMAKE_BINARY_DIR}/_deps/ffmpeg-filtered-includes")
    file(REMOVE_RECURSE "${_sunshine_filtered_include}")
    file(COPY "${_sunshine_orig_include}/"
            DESTINATION "${_sunshine_filtered_include}"
            ${_sunshine_ffmpeg_exclude_patterns})
    set(FFMPEG_INCLUDE_DIRS "${_sunshine_filtered_include}")

    foreach(dependency FFMPEG OPUS)
        if(TARGET PkgConfig::SUNSHINE_BUNDLED_${dependency})
            get_target_property(_sunshine_include_dirs
                    PkgConfig::SUNSHINE_BUNDLED_${dependency} INTERFACE_INCLUDE_DIRECTORIES)
            if(_sunshine_include_dirs)
                set(_sunshine_rewritten_include_dirs)
                foreach(_sunshine_include_dir IN LISTS _sunshine_include_dirs)
                    cmake_path(NORMAL_PATH _sunshine_include_dir)
                    cmake_path(IS_PREFIX _sunshine_orig_include "${_sunshine_include_dir}" NORMALIZE _sunshine_in_orig)
                    if(_sunshine_in_orig)
                        cmake_path(RELATIVE_PATH _sunshine_include_dir BASE_DIRECTORY "${_sunshine_orig_include}"
                                OUTPUT_VARIABLE _sunshine_include_suffix)
                        if(_sunshine_include_suffix STREQUAL "." OR _sunshine_include_suffix STREQUAL "")
                            set(_sunshine_include_dir "${FFMPEG_INCLUDE_DIRS}")
                        else()
                            set(_sunshine_include_dir "${FFMPEG_INCLUDE_DIRS}/${_sunshine_include_suffix}")
                        endif()
                    endif()
                    list(APPEND _sunshine_rewritten_include_dirs "${_sunshine_include_dir}")
                endforeach()
                set_property(TARGET PkgConfig::SUNSHINE_BUNDLED_${dependency} PROPERTY
                        INTERFACE_INCLUDE_DIRECTORIES "${_sunshine_rewritten_include_dirs}")
            endif()
        endif()
    endforeach()
endif()
