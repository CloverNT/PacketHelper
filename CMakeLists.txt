cmake_minimum_required(VERSION 4.0)
include(FetchContent)

set(CLOVER_RUNTIME_MODE "desktop" CACHE STRING "CloverNT target runtime mode (desktop or headless)")
set_property(CACHE CLOVER_RUNTIME_MODE PROPERTY STRINGS desktop headless)
if (NOT CLOVER_RUNTIME_MODE STREQUAL "desktop" AND NOT CLOVER_RUNTIME_MODE STREQUAL "headless")
    message(FATAL_ERROR "Invalid CLOVER_RUNTIME_MODE='${CLOVER_RUNTIME_MODE}' (expected 'desktop' or 'headless')")
endif ()

if (CLOVER_RUNTIME_MODE STREQUAL "headless" AND WIN32)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif ()

set(CLOVER_MANIFEST_IN "${CMAKE_CURRENT_SOURCE_DIR}/clover.json.in")
file(READ "${CLOVER_MANIFEST_IN}" CLOVER_MANIFEST)
string(JSON PLUGIN_NAME GET "${CLOVER_MANIFEST}" name)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CLOVER_MANIFEST_IN}")

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif ()

project(${PLUGIN_NAME} LANGUAGES C CXX)

if (CLOVER_RUNTIME_MODE STREQUAL "desktop" AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "Desktop mode must be compiled with Clang (clang-cl on Windows). Current compiler: ${CMAKE_CXX_COMPILER_ID}")
endif ()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options(
            $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
            $<$<COMPILE_LANGUAGE:CXX>:/utf-8>
            $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
endif ()

set(PH_DEPLOY_DIR "" CACHE PATH "Optional plugin deployment directory")
set(CLOVERCORE_SOURCE_DIR "" CACHE PATH "Optional local CloverCore source root")
set(CLOVERCORE_BUILD_DIR "" CACHE PATH "Optional prebuilt CloverCore build directory")
set(CLOVERLOADER_SDK_DIR "" CACHE PATH "Optional local CloverLoader SDK prefix")
set(CLOVERUIKIT_SOURCE_DIR "" CACHE PATH "Optional local CloverUIKit source root")

if (NOT CLOVERUIKIT_SOURCE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../CloverUIKit/CMakeLists.txt")
    get_filename_component(CLOVERUIKIT_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../CloverUIKit" ABSOLUTE)
endif ()

if (CLOVERCORE_SOURCE_DIR AND CLOVERCORE_BUILD_DIR)
    if (NOT EXISTS "${CLOVERCORE_SOURCE_DIR}/include/CloverNT/API/Logger.hpp")
        message(FATAL_ERROR "CloverCore headers not found at ${CLOVERCORE_SOURCE_DIR}/include")
    endif ()
    set(clovercore_SOURCE_DIR "${CLOVERCORE_SOURCE_DIR}")

    if (WIN32)
        find_library(PH_CLOVERCORE_LIB
                NAMES CloverCore
                PATHS "${CLOVERCORE_BUILD_DIR}" "${CLOVERCORE_BUILD_DIR}/Release" "${CLOVERCORE_BUILD_DIR}/Debug"
                NO_DEFAULT_PATH)
        if (NOT PH_CLOVERCORE_LIB)
            message(FATAL_ERROR "CloverCore import library not found in ${CLOVERCORE_BUILD_DIR}")
        endif ()
        add_library(CloverCore SHARED IMPORTED)
        set_target_properties(CloverCore PROPERTIES
                IMPORTED_IMPLIB "${PH_CLOVERCORE_LIB}"
                INTERFACE_INCLUDE_DIRECTORIES "${CLOVERCORE_SOURCE_DIR}/include")

        if (NOT CLOVERLOADER_SDK_DIR OR NOT EXISTS "${CLOVERLOADER_SDK_DIR}/include/CloverNT/Runtime/Kernel.h")
            message(FATAL_ERROR "CLOVERLOADER_SDK_DIR ('${CLOVERLOADER_SDK_DIR}') must contain include/CloverNT/Runtime/Kernel.h")
        endif ()
        add_library(PH_CloverRuntime INTERFACE)
        target_include_directories(PH_CloverRuntime SYSTEM INTERFACE "${CLOVERLOADER_SDK_DIR}/include")
        target_link_libraries(PH_CloverRuntime INTERFACE "${CLOVERLOADER_SDK_DIR}/lib/CloverLoader.lib")
        add_library(CloverNT::Runtime ALIAS PH_CloverRuntime)
    else ()
        set(PH_LOADER_SDK_DIR "${CLOVERLOADER_SDK_DIR}")
    endif ()
else ()
    set(CLOVERNT_GENERATE_DTS OFF CACHE BOOL "" FORCE)
    set(CLOVERNT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
            CloverCore
            GIT_REPOSITORY https://github.com/CloverNT/CloverCore.git
            GIT_TAG main
            GIT_SHALLOW TRUE
            EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(CloverCore)
endif ()

if (CLOVER_RUNTIME_MODE STREQUAL "desktop" AND NOT COMMAND use_libcxx_globally)
    set(LIBCXX_GITHUB_REPO "CloverNT/libcxx-build")
    set(LIBCXX_ABI_NAMESPACE "__Cr")
    include("${clovercore_SOURCE_DIR}/cmake/Libc++.cmake")
    use_libcxx_globally()
endif ()

if (WIN32 AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
        AND DEFINED LIBCXX_ROOT AND NOT EXISTS "${LIBCXX_ROOT}/include/c++/v1/generator")
    file(WRITE "${CMAKE_BINARY_DIR}/_libcxx_guard/generator" "\n")
    include_directories(SYSTEM "${CMAKE_BINARY_DIR}/_libcxx_guard")
endif ()

if (CLOVERUIKIT_SOURCE_DIR AND EXISTS "${CLOVERUIKIT_SOURCE_DIR}/CMakeLists.txt")
    add_subdirectory("${CLOVERUIKIT_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/CloverUIKit" EXCLUDE_FROM_ALL)
else ()
    FetchContent_Declare(
            CloverUIKit
            GIT_REPOSITORY https://github.com/CloverNT/CloverUIKit.git
            GIT_TAG main
            GIT_SHALLOW TRUE
            EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(CloverUIKit)
endif ()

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
)
target_include_directories(${PROJECT_NAME} PRIVATE src src/UI)
target_link_libraries(${PROJECT_NAME} PRIVATE CloverUIKit::CloverUIKit)

if (WIN32)
    set(PH_SYSTEM_MACRO CloverNT_SYSTEM_WINDOWS)
else ()
    set(PH_SYSTEM_MACRO CloverNT_SYSTEM_LINUX)
endif ()
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" PH_ARCH_LOWER)
if (PH_ARCH_LOWER MATCHES "arm64|aarch64")
    set(PH_ARCH_MACRO CloverNT_ARCH_ARM64)
else ()
    set(PH_ARCH_MACRO CloverNT_ARCH_X64)
endif ()
target_compile_definitions(${PROJECT_NAME} PRIVATE ${PH_SYSTEM_MACRO} ${PH_ARCH_MACRO})

if (CLOVER_RUNTIME_MODE STREQUAL "headless")
    target_compile_definitions(${PROJECT_NAME} PRIVATE CloverNT_HEADLESS_MODE=1)
    if (MSVC)
        target_compile_definitions(${PROJECT_NAME} PRIVATE _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
    endif ()
endif ()

if (WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE
            WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS
            NTDDI_VERSION=0x0A000000 _WIN32_WINNT=0x0A00)
    if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_compile_options(${PROJECT_NAME} PRIVATE -Wno-deprecated-declarations -Wno-microsoft-cast)
    elseif (MSVC)
        target_compile_options(${PROJECT_NAME} PRIVATE /Zc:preprocessor /permissive- /W3 /wd4251 /wd4275 /wd4297)
    endif ()
    target_link_libraries(${PROJECT_NAME} PRIVATE CloverCore CloverNT::Runtime)
else ()
    if (NOT PH_LOADER_SDK_DIR)
        FetchContent_GetProperties(CloverLoaderSDK SOURCE_DIR PH_LOADER_SDK_DIR)
    endif ()
    target_include_directories(${PROJECT_NAME} PRIVATE "${clovercore_SOURCE_DIR}/include" "${PH_LOADER_SDK_DIR}/include")
    target_compile_options(${PROJECT_NAME} PRIVATE -Wno-deprecated-declarations)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--exclude-libs,ALL")
endif ()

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

if (PH_DEPLOY_DIR)
    add_custom_target(${PROJECT_NAME}_deploy ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory "${PH_DEPLOY_DIR}"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PLUGIN_DIST}" "${PH_DEPLOY_DIR}"
            COMMENT "Deploying ${PROJECT_NAME} to ${PH_DEPLOY_DIR}"
            VERBATIM)
    add_dependencies(${PROJECT_NAME}_deploy ${PROJECT_NAME})
endif ()
