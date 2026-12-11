# cmake/strict_warnings.cmake
#
# Stricter warnings for code written for the scheduler assignment only. Provided sources keep
# the root-level -Wall -Wextra -Wpedantic. Applied per source file, so it must be called from
# the CMakeLists.txt that adds those sources to a target (source properties are directory-scoped).
#
# Conversion warnings (-Wconversion, -Wsign-conversion) are intentionally left out for now.

set(STRICT_WARNING_FLAGS
    -Werror
    -Wshadow
    -Wnon-virtual-dtor
    -Wold-style-cast
    -Wcast-align
    -Woverloaded-virtual
    -Wnull-dereference
    -Wformat=2
    -Wimplicit-fallthrough
    -Wundef
)

# GCC-only flags (-Wduplicated-cond, -Wduplicated-branches, -Wlogical-op) are left out: they land
# in compile_commands.json and clang-tidy (clang-based) rejects them as unknown options.

function(apply_strict_warnings)
    if (NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        return()
    endif()
    if (ARGN)
        set_source_files_properties(${ARGN} PROPERTIES COMPILE_OPTIONS "${STRICT_WARNING_FLAGS}")
    endif()
endfunction()
