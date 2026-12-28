# This is a separate private NSIS variant, never a default release input.
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The virtual display test kit requires Windows x64")
endif()

set(vda_suffix "-vda-test")
set(vda_source "${CMAKE_SOURCE_DIR}/scripts/virtual-display")
set(vda_stage "${CMAKE_CURRENT_BINARY_DIR}/private-display")
configure_file("${vda_source}/package.sha256" "${vda_stage}/package.sha256" COPYONLY)
file(SHA256 "${vda_stage}/package.sha256" vda_hash)
if(NOT vda_hash STREQUAL "76bb6d73f81a69e116c45248747ab1d5f4669e1f92ee6aa8c1fe8fc914567d01")
    message(FATAL_ERROR "Review the display kit manifest and trust pins together")
endif()

# No globs. In particular never include a signing identity or SDK utilities.
file(STRINGS "${vda_stage}/package.sha256" vda_files)
foreach(entry IN LISTS vda_files)
    if(NOT entry MATCHES "^([0-9a-f]+)  ((driver|notices)/[a-zA-Z0-9_.-]+)$")
        message(FATAL_ERROR "Invalid display kit manifest")
    endif()
    set(pin "${CMAKE_MATCH_1}")
    set(relative "${CMAKE_MATCH_2}")
    set(subdir "${CMAKE_MATCH_3}")
    # ZIP timestamps are local to the extractor. A future source timestamp
    # would make Ninja reconfigure continuously. Only the pinned bytes matter.
    file(MAKE_DIRECTORY "${vda_stage}/${subdir}")
    file(COPY_FILE "${SOLTSTLAN_VDA_PACKAGE}/${relative}" "${vda_stage}/${relative}" ONLY_IF_DIFFERENT)
    file(SHA256 "${vda_stage}/${relative}" actual)
    if(NOT actual STREQUAL pin)
        message(FATAL_ERROR "Unapproved display package input: ${relative}")
    endif()
    install(FILES "${vda_stage}/${relative}" DESTINATION "virtual-display/${subdir}" COMPONENT application)
endforeach()

# The cleanup path must still exist after an upgrade deselects the option.
install(TARGETS soltstlan-vda RUNTIME DESTINATION "tools" COMPONENT application)
install(FILES "${vda_source}/manage.ps1" "${vda_stage}/package.sha256"
        DESTINATION "virtual-display" COMPONENT application)
install(FILES "${vda_source}/TEST-DRIVER.txt" DESTINATION "virtual-display" COMPONENT virtualdisplay)
set(CPACK_COMPONENT_VIRTUALDISPLAY_DISPLAY_NAME "Virtual desktop (private test driver)")
set(CPACK_COMPONENT_VIRTUALDISPLAY_DESCRIPTION "Windows 11 x64 22621+. Requires separate approval to trust a self-signed certificate on this PC. Virtual screens are a separate choice for new configurations.")
set(CPACK_COMPONENT_VIRTUALDISPLAY_GROUP "Core")
set(CPACK_COMPONENT_VIRTUALDISPLAY_DISABLED true)
