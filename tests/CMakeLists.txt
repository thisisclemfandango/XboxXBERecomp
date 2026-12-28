cmake_minimum_required(VERSION 3.16)
project(xbe_sdk_tests LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(tomlplusplus GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git GIT_TAG v3.4.0 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.0 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(tomlplusplus imgui)

add_executable(pushbuffer_test pushbuffer_test.cpp ../runtime/xdk/push_exec.cpp)
target_include_directories(pushbuffer_test PRIVATE ../runtime)

add_executable(insert_callback_test
    insert_callback_test.cpp
    ../runtime/xdk/insert_callback.cpp
    ../runtime/xdk/push_exec.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(insert_callback_test PRIVATE ../runtime)
target_compile_definitions(insert_callback_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(immediate_xyzrhw_test
    immediate_xyzrhw_test.cpp
    ../runtime/gpu/vertex.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(immediate_xyzrhw_test PRIVATE ../runtime)
target_compile_definitions(immediate_xyzrhw_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(blend_factor_test blend_factor_test.cpp ../runtime/gpu/blend_factor.cpp)
target_include_directories(blend_factor_test PRIVATE ../runtime)

add_executable(bink_pace_test bink_pace_test.cpp)
target_include_directories(bink_pace_test PRIVATE ../runtime)

add_executable(dsp_fx_test dsp_fx_test.cpp)
target_include_directories(dsp_fx_test PRIVATE ../runtime)

add_executable(audio_diag_test audio_diag_test.cpp)
target_include_directories(audio_diag_test PRIVATE ../runtime)

add_executable(output_layout_test output_layout_test.cpp)
target_include_directories(output_layout_test PRIVATE ../runtime)

add_executable(xaudio2_output_test
    xaudio2_output_test.cpp
    ../runtime/audio/xaudio2.cpp
    ../runtime/core/log.cpp)
target_include_directories(xaudio2_output_test PRIVATE ../runtime)
target_compile_definitions(xaudio2_output_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(xaudio2_output_test PRIVATE xaudio2 ole32)

add_executable(depth_fits_color_test depth_fits_color_test.cpp)
target_include_directories(depth_fits_color_test PRIVATE ../runtime)
target_compile_definitions(depth_fits_color_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(tap_box_test tap_box_test.cpp ../runtime/gpu/tap_box.cpp)
target_include_directories(tap_box_test PRIVATE ../runtime)
target_compile_definitions(tap_box_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(query_directory_test
    query_directory_test.cpp
    ../runtime/kernel/files.cpp
    ../runtime/kernel/disc.cpp
    ../runtime/kernel/objects.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(query_directory_test PRIVATE ../runtime)
target_compile_definitions(query_directory_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(delay_test
    delay_test.cpp
    ../runtime/kernel/objects.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(delay_test PRIVATE ../runtime)
target_compile_definitions(delay_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(frame_surfaces_test
    frame_surfaces_test.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(frame_surfaces_test PRIVATE ../runtime)
target_compile_definitions(frame_surfaces_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(material_test
    material_test.cpp
    ../runtime/kernel/memory.cpp
    ../runtime/core/log.cpp)
target_include_directories(material_test PRIVATE ../runtime)
target_compile_definitions(material_test PRIVATE _CRT_SECURE_NO_WARNINGS)

add_executable(settings_defaults_test
    settings_defaults_test.cpp
    ../runtime/app/settings.cpp
    ../runtime/app/user_data.cpp
    ../runtime/app/panel.cpp
    ../runtime/core/input_tune.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
target_include_directories(settings_defaults_test PRIVATE ../runtime ${imgui_SOURCE_DIR})
target_compile_definitions(settings_defaults_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(settings_defaults_test PRIVATE tomlplusplus::tomlplusplus user32 gdi32 shell32 ole32)

add_executable(input_settings_test
    input_settings_test.cpp
    ../runtime/app/settings.cpp
    ../runtime/app/user_data.cpp
    ../runtime/core/input_tune.cpp)
target_include_directories(input_settings_test PRIVATE ../runtime)
target_compile_definitions(input_settings_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(input_settings_test PRIVATE tomlplusplus::tomlplusplus user32)

add_executable(save_backup_test
    save_backup_test.cpp
    ../runtime/app/settings.cpp
    ../runtime/app/user_data.cpp
    ../runtime/core/input_tune.cpp)
target_include_directories(save_backup_test PRIVATE ../runtime)
target_compile_definitions(save_backup_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(save_backup_test PRIVATE tomlplusplus::tomlplusplus user32)

enable_testing()
add_test(NAME pushbuffer_test COMMAND pushbuffer_test)
add_test(NAME insert_callback_test COMMAND insert_callback_test)
add_test(NAME immediate_xyzrhw_test COMMAND immediate_xyzrhw_test)
add_test(NAME blend_factor_test COMMAND blend_factor_test)
add_test(NAME bink_pace_test COMMAND bink_pace_test)
add_test(NAME dsp_fx_test COMMAND dsp_fx_test)
add_test(NAME audio_diag_test COMMAND audio_diag_test)
add_test(NAME output_layout_test COMMAND output_layout_test)
add_test(NAME xaudio2_output_test COMMAND xaudio2_output_test)
add_test(NAME depth_fits_color_test COMMAND depth_fits_color_test)
add_test(NAME tap_box_test COMMAND tap_box_test)
add_test(NAME query_directory_test COMMAND query_directory_test)
add_test(NAME delay_test COMMAND delay_test)
add_test(NAME frame_surfaces_test COMMAND frame_surfaces_test "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME material_test COMMAND material_test "${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME settings_defaults_test COMMAND settings_defaults_test)
add_test(NAME input_settings_test COMMAND input_settings_test)
add_test(NAME save_backup_test COMMAND save_backup_test)
