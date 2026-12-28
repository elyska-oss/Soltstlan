# Apply boostorg/locale@f51b58cd34a2 to the verified FetchContent copy only.
# CMake 4.5 requires every TREE member to be a descendant of the root.
# The umbrella header already has its own source_group in Boost 1.89.
set(file "libs/locale/CMakeLists.txt")
file(READ "${file}" original)
set(exclude [[list(REMOVE_ITEM sources_inc "${CMAKE_CURRENT_SOURCE_DIR}/include/boost/locale.hpp")]])
string(FIND "${original}" "${exclude}" already_fixed)
if(already_fixed EQUAL -1)
    set(group [[source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/include/boost/locale"]])
    string(REPLACE "${group}" "${exclude}\n${group}" fixed "${original}")
    if(original STREQUAL fixed)
        message(FATAL_ERROR "Unexpected Boost.Locale header group in ${file}")
    endif()
    file(WRITE "${file}" "${fixed}")
endif()
