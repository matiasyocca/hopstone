#
# SPDX-FileCopyrightText: 2026 Hopstone contributors
#
# SPDX-License-Identifier: GPL-3.0-only
#
# Unit tests, run by CTest. drive.py beside this file drives the whole
# simulator and needs a virtual display, so it is run by hand.

function(quickshare_add_test name)
    add_executable(${name} unit/main.cpp unit/${name}.cpp)
    target_link_libraries(${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endfunction()

quickshare_add_test(text_test ${PROJECT_NAME}_model)
quickshare_add_test(files_test ${PROJECT_NAME}_model)
quickshare_add_test(session_test ${PROJECT_NAME}_model)
quickshare_add_test(engine_messages_test ${PROJECT_NAME}_model nlohmann_json::nlohmann_json)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    quickshare_add_test(platform_test ${PROJECT_NAME}_core)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    quickshare_add_test(engine_process_test ${PROJECT_NAME}_model)
    target_compile_definitions(engine_process_test
        PRIVATE FAKE_ENGINE="${PROJECT_SOURCE_DIR}/tools/fake_engine.py")
endif()
