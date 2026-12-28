# windows specific target definitions
set_target_properties(sunshine PROPERTIES OUTPUT_NAME soltstlan LINK_SEARCH_START_STATIC 1)
find_file(ZLIB_RUNTIME zlib1.dll PATHS ENV PATH REQUIRED)
list(APPEND SUNSHINE_EXTERNAL_LIBRARIES
        $<TARGET_OBJECTS:sunshine_rc_object>
        Windowsapp.lib
        Wtsapi32.lib)
