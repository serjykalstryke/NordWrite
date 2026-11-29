cmake_minimum_required(VERSION 3.16)
project(NordWrite LANGUAGES CXX)

set(NORD_WRITE_PRODUCT_NAME "Nord Write" CACHE STRING
    "Product display name")

option(NORD_WRITE_APPLIANCE_DEFAULT
    "Start in appliance mode" OFF)

configure_file(
    product_profile.h.in
    product_profile.h
    @ONLY
)


set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(NordToolkit CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(window_symbols)
set(window_masks)
foreach(action Minimize Maximize Restore Close Tiling)
    list(APPEND window_symbols "${CMAKE_CURRENT_SOURCE_DIR}/window-symbols/${action}Icon.svg")
    list(APPEND window_masks "${CMAKE_CURRENT_BINARY_DIR}/window-symbols/${action}Icon.svg")
endforeach()
add_custom_command(OUTPUT ${window_masks}
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/window-symbols/make-masks.py"
            "${CMAKE_CURRENT_BINARY_DIR}/window-symbols" ${window_symbols}
    DEPENDS ${window_symbols} "${CMAKE_CURRENT_SOURCE_DIR}/window-symbols/make-masks.py"
    VERBATIM)
add_custom_target(nord-window-symbols DEPENDS ${window_masks})

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS drafts.sql cloud-schema.sql projects.sql)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/drafts.sql" DRAFT_SCHEMA)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/cloud-schema.sql" CLOUD_SCHEMA)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/projects.sql" PROJECT_SCHEMA)
configure_file(schema.h.in schema.h @ONLY)

add_library(nord-write-library STATIC library.cpp projects.cpp)
target_link_libraries(nord-write-library PUBLIC SQLite::SQLite3 Nord::ToolkitBase)
target_include_directories(nord-write-library PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

add_library(nord-write-appearance STATIC appearance.cpp)
target_link_libraries(nord-write-appearance PUBLIC Nord::Toolkit)
add_executable(nord-write-editor editor.cpp cloud_panel.cpp projectpanel.cpp versions.cpp appliance_files.cpp)
add_dependencies(nord-write-editor nord-window-symbols)

target_include_directories(
    nord-write-editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(nord-write-editor PRIVATE nord-write-library nord-write-appearance)
set(NORD_WRITE_USER_API_EXECUTABLE
    "/usr/local/bin/nord-user-api"
    CACHE FILEPATH "NordOS User API executable")

target_compile_definitions(nord-write-editor PRIVATE
    NORD_WRITE_USER_API_EXECUTABLE="${NORD_WRITE_USER_API_EXECUTABLE}")

set_target_properties(nord-write-editor PROPERTIES OUTPUT_NAME editor)
install(TARGETS nord-write-editor RUNTIME DESTINATION lib/nord-write)
install(FILES sync.py cloud-schema.sql DESTINATION lib/nord-write)
install(FILES ${window_masks} DESTINATION lib/nord-write/window-symbols)

option(NORD_WRITE_TESTS "Build native library regression tests" OFF)
if(NORD_WRITE_TESTS)
    enable_testing()
    add_executable(nord-write-visual-edit-test
        tests/visual_edit_test.cpp)

    add_test(NAME visual-edit
        COMMAND nord-write-visual-edit-test)

    add_executable(nord-write-format-test
        tests/manuscript_format_test.cpp)

    add_test(NAME manuscript-format
        COMMAND nord-write-format-test)

    add_executable(nord-write-library-test tests/projects_test.cpp)
    target_link_libraries(nord-write-library-test PRIVATE nord-write-library)
    add_test(NAME writing-library COMMAND nord-write-library-test)
    add_executable(nord-write-files-test tests/appliance_files_test.cpp appliance_files.cpp)
    target_link_libraries(nord-write-files-test PRIVATE nord-write-appearance)
    add_test(NAME appliance-files COMMAND nord-write-files-test)
    add_executable(nord-write-decoration-test tests/window_symbols_test.cpp)
    target_link_libraries(nord-write-decoration-test PRIVATE nord-write-appearance)
    add_dependencies(nord-write-decoration-test nord-window-symbols)
    add_test(NAME window-symbols COMMAND nord-write-decoration-test)
endif()
