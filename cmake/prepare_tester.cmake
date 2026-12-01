# Runs after otesa.exe is linked into TEST_DIR.
# Copies runtime DLLs, points ArenaPaths at the user's game folder, and
# links data/ARENA at that folder so the original files are not duplicated.

if(NOT TEST_DIR)
    message(FATAL_ERROR "TEST_DIR is required")
endif()

if(DLL_DIR AND EXISTS "${DLL_DIR}")
    file(GLOB tester_dlls "${DLL_DIR}/*.dll")
    foreach(dll ${tester_dlls})
        execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${dll}" "${TEST_DIR}")
    endforeach()
endif()

set(options_file "${TEST_DIR}/options/options-default.txt")
if(EXISTS "${options_file}")
    file(READ "${options_file}" options_text)
    if(ARENA_DIR)
        file(TO_CMAKE_PATH "${ARENA_DIR}" arena_cmake_path)
        string(REGEX REPLACE "ArenaPaths=[^\r\n]*" "ArenaPaths=${arena_cmake_path}" options_text "${options_text}")
    endif()
    string(REGEX REPLACE "OptionsSaveOverridePath=[^\r\n]*" "OptionsSaveOverridePath=options" options_text "${options_text}")
    if(SOFTWARE_RENDERER)
        string(REGEX REPLACE "GraphicsAPI=[^\r\n]*" "GraphicsAPI=1" options_text "${options_text}")
    endif()
    string(REGEX REPLACE "ShowIntro=[^\r\n]*" "ShowIntro=false" options_text "${options_text}")
    file(WRITE "${options_file}" "${options_text}")
endif()

if(ARENA_DIR)
    file(TO_CMAKE_PATH "${ARENA_DIR}" arena_src_path)
    set(arena_has_game OFF)
    if(EXISTS "${arena_src_path}/ACD.EXE")
        set(arena_has_game ON)
    elseif(EXISTS "${arena_src_path}/acd.exe")
        set(arena_has_game ON)
    endif()

    if(arena_has_game)
        set(arena_link "${TEST_DIR}/data/ARENA")
        if(NOT EXISTS "${arena_link}")
            if(WIN32)
                execute_process(
                    COMMAND cmd /c mklink /J "${arena_link}" "${arena_src_path}"
                    RESULT_VARIABLE link_result)
                if(NOT link_result EQUAL 0)
                    message(FATAL_ERROR "Could not link ${arena_link} to ${arena_src_path}")
                endif()
            else()
                execute_process(
                    COMMAND ${CMAKE_COMMAND} -E create_symlink "${arena_src_path}" "${arena_link}"
                    RESULT_VARIABLE link_result)
                if(NOT link_result EQUAL 0)
                    message(FATAL_ERROR "Could not symlink ${arena_link} to ${arena_src_path}")
                endif()
            endif()
        endif()
    endif()
endif()
