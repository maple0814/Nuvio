cmake_minimum_required(VERSION 3.24)
project(Nuvio VERSION 0.3.7 LANGUAGES CXX RC)

if(DEFINED WINDOCK_CL_INCLUDE_PREFIX AND NOT WINDOCK_CL_INCLUDE_PREFIX STREQUAL "")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${WINDOCK_CL_INCLUDE_PREFIX}")
endif()

if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "Nuvio currently requires Windows and MSVC.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(WINDOCK_PORTABLE "Keep the profile next to the executable" OFF)
set(WINDOCK_UPDATE_REPOSITORY "" CACHE STRING "Public GitHub repository (owner/name) for update checks")
set(WINDOCK_VELOPACK_SDK "" CACHE PATH "Extracted Velopack native SDK")
if(WINDOCK_UPDATE_REPOSITORY STREQUAL "")
    set(WINDOCK_UPDATE_REPOSITORY "maple0814/Nuvio")
elseif(NOT WINDOCK_UPDATE_REPOSITORY MATCHES "^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$")
    message(FATAL_ERROR "Set the public GitHub update repository as owner/name.")
endif()
if(WINDOCK_VELOPACK_SDK)
    if(WINDOCK_PORTABLE)
        message(FATAL_ERROR "Portable builds do not support the installed updater.")
    endif()
    set(WINDOCK_HAS_UPDATER 1)
else()
    set(WINDOCK_HAS_UPDATER 0)
endif()
configure_file(src/version.h.in generated/version.h @ONLY)

add_library(dock_model STATIC src/dock_model.cpp)
target_include_directories(dock_model PUBLIC src)
add_library(dock_applications STATIC src/applications.cpp src/installed_apps.cpp src/profile_store.cpp src/quick_search_model.cpp src/app_catalog.cpp src/everything_provider.cpp src/process_monitor.cpp src/system_performance.cpp src/task_inventory.cpp)
target_include_directories(dock_applications PUBLIC src)
target_compile_definitions(dock_applications PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(dock_applications PUBLIC user32 ole32 shell32 advapi32 dwmapi propsys psapi pdh iphlpapi ws2_32 powrprof dxgi)

add_executable(Nuvio WIN32
    src/main.cpp src/interaction.cpp src/app.cpp src/settings.cpp src/task_manager.cpp src/task_manager_performance.cpp src/system_tray.cpp src/quick_search.cpp src/clipboard_history.cpp src/clipboard_image.cpp src/glass_ui.cpp src/renderer.cpp src/diagnostics.cpp src/updates.cpp
    src/resources.rc)
target_include_directories(Nuvio PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(WINDOCK_HAS_UPDATER)
    set(velopack_libs "${WINDOCK_VELOPACK_SDK}/lib")
    set(velopack_dll "${velopack_libs}/velopack_libc_win_x64_msvc.dll")
    target_include_directories(Nuvio SYSTEM PRIVATE "${WINDOCK_VELOPACK_SDK}/include")
    target_link_libraries(Nuvio PRIVATE "${velopack_dll}.lib")
    add_custom_command(TARGET Nuvio POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${velopack_dll}" "$<TARGET_FILE_DIR:Nuvio>/velopack_libc.dll" VERBATIM)
endif()
set(dock_resource_dependencies
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/resource_ids.h"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/windock.ico"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/whitesur/settings.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/whitesur/folder.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/fluent-emoji-flat/desktop.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/whitesur/recycle-bin.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/whitesur/recycle-full.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/terminal.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/terminal.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/search-application.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/search-file.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/search-folder.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/search-clipboard.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/history-pin.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/history-link.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/history-view.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/history-copy.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/history-reset.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/status-power.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/status-desktop.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/fluent-emoji-flat/LICENSE.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set_source_files_properties(src/resources.rc PROPERTIES
    OBJECT_DEPENDS "${dock_resource_dependencies}")
target_link_libraries(Nuvio PRIVATE dock_model dock_applications
    user32 gdi32 ole32 oleaut32 shell32 advapi32 d2d1 dwrite windowscodecs psapi dwmapi shlwapi winhttp comctl32 uxtheme uiautomationcore version powrprof winsqlite3)
target_compile_definitions(Nuvio PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_options(Nuvio PRIVATE /MANIFEST:NO)

include(CTest)
if(BUILD_TESTING)
    add_executable(dock_model_tests tests/model_tests.cpp)
    target_link_libraries(dock_model_tests PRIVATE dock_model)
    add_test(NAME dock_model COMMAND dock_model_tests)
    add_executable(dock_application_tests tests/application_tests.cpp)
    target_link_libraries(dock_application_tests PRIVATE dock_applications)
    add_test(NAME dock_applications COMMAND dock_application_tests)
    set_tests_properties(dock_applications PROPERTIES TIMEOUT 30)
    add_executable(dock_process_monitor_tests tests/process_monitor_tests.cpp)
    target_link_libraries(dock_process_monitor_tests PRIVATE dock_applications)
    add_test(NAME dock_process_monitor COMMAND dock_process_monitor_tests)
    set_tests_properties(dock_process_monitor PROPERTIES TIMEOUT 30)
    add_executable(dock_quick_search_tests tests/quick_search_tests.cpp src/quick_search.cpp src/clipboard_history.cpp
        src/clipboard_image.cpp src/glass_ui.cpp src/renderer.cpp src/resources.rc)
    target_include_directories(dock_quick_search_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(dock_quick_search_tests PRIVATE dock_model dock_applications gdi32 d2d1 dwrite windowscodecs shlwapi comctl32 uxtheme winsqlite3)
    target_link_options(dock_quick_search_tests PRIVATE /MANIFEST:NO)
    add_test(NAME dock_quick_search COMMAND dock_quick_search_tests --search)
    add_test(NAME dock_clipboard_storage COMMAND dock_quick_search_tests --storage)
    set_tests_properties(dock_quick_search dock_clipboard_storage PROPERTIES TIMEOUT 30)
endif()

foreach(target dock_model dock_applications Nuvio dock_model_tests dock_application_tests dock_quick_search_tests dock_process_monitor_tests)
    if(TARGET ${target})
        set_property(TARGET ${target} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        target_compile_definitions(${target} PRIVATE WINVER=0x0A00 _WIN32_WINNT=0x0A00 NTDDI_VERSION=NTDDI_WIN10_VB)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /EHsc)
    endif()
endforeach()
