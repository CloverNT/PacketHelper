cmake_minimum_required(VERSION 4.0)
include(FetchContent)

set(CLOVER_RUNTIME_MODE "desktop" CACHE STRING "CloverNT target runtime mode (desktop or headless)")
set_property(CACHE CLOVER_RUNTIME_MODE PROPERTY STRINGS desktop headless)
if (NOT CLOVER_RUNTIME_MODE STREQUAL "desktop" AND NOT CLOVER_RUNTIME_MODE STREQUAL "headless")
    message(FATAL_ERROR "Invalid CLOVER_RUNTIME_MODE='${CLOVER_RUNTIME_MODE}' (expected 'desktop' or 'headless')")
endif ()

if (CLOVER_RUNTIME_MODE STREQUAL "headless" AND WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif ()

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif ()

set(CLOVER_MANIFEST_IN "${CMAKE_CURRENT_SOURCE_DIR}/clover.json.in")
file(READ "${CLOVER_MANIFEST_IN}" CLOVER_MANIFEST)
string(JSON PLUGIN_NAME GET "${CLOVER_MANIFEST}" name)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CLOVER_MANIFEST_IN}")

project(${PLUGIN_NAME} LANGUAGES C CXX)

if (NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|AppleClang)$")
    message(FATAL_ERROR "PacketHelper must be compiled with Clang (clang-cl on Windows). Current compiler: ${CMAKE_CXX_COMPILER_ID}")
endif ()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CLOVERNT_GENERATE_DTS OFF CACHE BOOL "" FORCE)
set(CLOVERNT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
        CloverCore
        GIT_REPOSITORY https://github.com/CloverNT/CloverCore.git
        GIT_TAG main
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
)
FetchContent_Declare(
        CloverUIKit
        GIT_REPOSITORY https://github.com/CloverNT/CloverUIKit.git
        GIT_TAG main
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(CloverCore CloverUIKit)
target_use_libcxx(CloverUIKit)

set(PH_CORE_SOURCES
        src/main.cpp
        src/Core/EventBridge.cpp
        src/Core/NtGateway.cpp
        src/Core/Plugin.cpp
        src/Core/RuleEngine.cpp
)

set(PH_UI_DATA_SOURCES
        src/UI/Data/OutputLog.cpp
        src/UI/Data/PacketStore.cpp
        src/UI/Data/Protobuf.cpp
        src/UI/Data/ProtoSchema.cpp
        src/UI/Data/SchemaStore.cpp
        src/UI/Data/SendWorker.cpp
        src/UI/Data/SessionIo.cpp
)

set(PH_UI_APP_SOURCES
        src/UI/UiApp.cpp
        src/UI/App/AppPaths.cpp
        src/UI/App/CaptureView.cpp
        src/UI/App/ComposerView.cpp
        src/UI/App/CredentialPane.cpp
        src/UI/App/InspectorPanes.cpp
        src/UI/App/MainWindow.cpp
        src/UI/App/OutputPane.cpp
        src/UI/App/PropertyPane.cpp
        src/UI/App/RulesPane.cpp
        src/UI/App/StatusBar.cpp
        src/UI/App/TitleBar.cpp
        src/UI/App/ToolBar.cpp
)

add_library(${PROJECT_NAME} SHARED
        ${PH_CORE_SOURCES}
        ${PH_UI_DATA_SOURCES}
        ${PH_UI_APP_SOURCES}
)

set_target_properties(${PROJECT_NAME} PROPERTIES
        PREFIX ""
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        BUILD_WITH_INSTALL_RPATH ON
)
target_include_directories(${PROJECT_NAME} PRIVATE
        src
        src/UI
        $<TARGET_PROPERTY:CloverNT::Core,INTERFACE_INCLUDE_DIRECTORIES>
)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE
        $<TARGET_PROPERTY:CloverNT::Runtime,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(${PROJECT_NAME} PRIVATE
        CloverUIKit::CloverUIKit
        CloverNT::CompileOptions
)

if (WIN32)
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-deprecated-declarations -Wno-microsoft-cast)
    target_link_libraries(${PROJECT_NAME} PRIVATE CloverNT::Core)
else ()
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-deprecated-declarations)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--exclude-libs,ALL")
endif ()

target_use_libcxx(${PROJECT_NAME})

set(PLUGIN_DIST "${CMAKE_BINARY_DIR}/dist/${PROJECT_NAME}")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PLUGIN_DIST}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${PLUGIN_DIST}/"
        VERBATIM)

foreach (_asset IN ITEMS fonts schema)
    if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/${_asset}")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                        "${CMAKE_CURRENT_SOURCE_DIR}/assets/${_asset}" "${PLUGIN_DIST}/${_asset}"
                VERBATIM)
    endif ()
endforeach ()

if (WIN32)
    set(PLUGIN_PLATFORM "windows")
else ()
    set(PLUGIN_PLATFORM "linux")
endif ()
set(PLUGIN_ENTRY "${PROJECT_NAME}${CMAKE_SHARED_LIBRARY_SUFFIX}")
configure_file("${CLOVER_MANIFEST_IN}" "${PLUGIN_DIST}/clover.json" @ONLY)

set(PH_DEPLOY_DIR "" CACHE PATH "Optional plugin deployment directory")
if (PH_DEPLOY_DIR)
    add_custom_target(${PROJECT_NAME}_deploy ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory "${PH_DEPLOY_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PLUGIN_DIST}" "${PH_DEPLOY_DIR}"
            COMMENT "Deploying ${PROJECT_NAME} to ${PH_DEPLOY_DIR}"
            VERBATIM)
    add_dependencies(${PROJECT_NAME}_deploy ${PROJECT_NAME})
endif ()
