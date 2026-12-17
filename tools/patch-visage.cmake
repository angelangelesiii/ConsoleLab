# SPDX-License-Identifier: GPL-3.0-or-later
# FetchContent can repeat the patch step on every CMake configure.
find_package(Git REQUIRED)
foreach(name IN ITEMS sprite order dragdrop)
  set(patch "${CMAKE_CURRENT_LIST_DIR}/${name}.patch")
  execute_process(COMMAND "${GIT_EXECUTABLE}" apply --ignore-space-change --reverse --check "${patch}"
                  RESULT_VARIABLE already_applied ERROR_QUIET)
  if(NOT already_applied EQUAL 0)
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --ignore-space-change "${patch}"
                    COMMAND_ERROR_IS_FATAL ANY)
  endif()
endforeach()
