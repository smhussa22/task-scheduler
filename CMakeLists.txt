cmake_minimum_required(VERSION 3.20)
project(task_scheduler LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# no build type given -> release (optimized). benchmarks are meaningless without -O2/-O3.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# lets VS Code (clangd / C++ extension) see the real compile flags
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- flags every program gets -------------------------------------------------
add_library(project_options INTERFACE)
target_compile_options(project_options INTERFACE -Wall -Wextra -Wpedantic)

# Debug builds: no optimization, debug info, and sanitizers that catch memory bugs and undefined behavior
target_compile_options(project_options INTERFACE
    $<$<CONFIG:Debug>:-O0 -g -fsanitize=address,undefined -fno-omit-frame-pointer>)
target_link_options(project_options INTERFACE
    $<$<CONFIG:Debug>:-fsanitize=address,undefined>)

# ---- the filter programs: each reads stdin and writes stdout ------------------
# (LogEntry.hh is header-only, so it needs no target of its own)
set(PROGRAMS parse filter count topk)
foreach(program IN LISTS PROGRAMS)
    add_executable(${program} src/${program}.cc)
    target_link_libraries(${program} PRIVATE project_options)
endforeach()

# ---- the scheduler -------------------------------------------------------------
# EXCLUDE_FROM_ALL: a plain build skips it, so unfinished code here can't break the programs above.
# build it explicitly with:  ./build.sh scheduler
add_executable(scheduler EXCLUDE_FROM_ALL src/main.cc)
target_link_libraries(scheduler PRIVATE project_options)