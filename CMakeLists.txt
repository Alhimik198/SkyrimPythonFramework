cmake_minimum_required(VERSION 3.23)

cmake_policy(SET CMP0091 NEW)
# Embedded CPython (python313.dll) and SkyrimSE.exe use the dynamic MSVC CRT (/MD).
# Using MultiThreadedDLL with the x64-windows-static-md vcpkg triplet keeps all C++ dependencies
# statically linked while sharing one CRT heap with python313.dll.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "" FORCE)

set(PRODUCT_NAME "SkyrimPythonFramework")
project(${PRODUCT_NAME} VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED COMMONLIB_SSE_FOLDER)
    if(DEFINED ENV{COMMONLIB_SSE_FOLDER})
        set(COMMONLIB_SSE_FOLDER "$ENV{COMMONLIB_SSE_FOLDER}")
    else()
        set(COMMONLIB_SSE_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/../donors/CommonLibSSE-NG-alandtse")
    endif()
endif()

set(SKSE_SUPPORT_XBYAK OFF CACHE BOOL "Disable Xbyak" FORCE)
set(SKSE_SUPPORT_PATCH_SAFETY OFF CACHE BOOL "Disable FetchContent minhook check" FORCE)
set(ENABLE_SKYRIM_SE ON CACHE BOOL "Enable Skyrim SE (1.5.97)" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "Enable Skyrim AE (1.6.x)" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "Disable Skyrim VR" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "Disable CommonLib tests" FORCE)
set(COMMONLIB_ENABLE_IPO OFF CACHE BOOL "Disable LTCG for fast Release builds" FORCE)

find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(directxtk CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(Python 3.13 REQUIRED COMPONENTS Interpreter Development)
find_package(pybind11 CONFIG REQUIRED)

add_subdirectory("${COMMONLIB_SSE_FOLDER}" ${CMAKE_CURRENT_BINARY_DIR}/_deps/clib-build)
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)

include(${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake)

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS "include/*.h" "include/*.hpp")

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/version.rc
    @ONLY
)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/SpfVersion.h
    @ONLY
)

set(BOOTSTRAP_SOURCES
    src/Bootstrap/BootstrapMain.cpp
    src/Core/Config.cpp
    src/Core/Paths.cpp
    src/Runtime/PythonLoader.cpp
)

set(CORE_SOURCES
    src/Core/Config.cpp
    src/Core/Diagnostics.cpp
    src/Core/Paths.cpp
    src/Core/SessionManager.cpp
    src/Engine/CombatHook.cpp
    src/Engine/CombatRuleEngine.cpp
    src/Engine/EventBridge.cpp
    src/Engine/Film.cpp
    src/Engine/FormJournal.cpp
    src/Engine/GameApi.cpp
    src/Engine/GameApiAi.cpp
    src/Engine/GameApiActors.cpp
    src/Engine/GameApiForms.cpp
    src/Engine/GameApiItems.cpp
    src/Engine/GameApiQuests.cpp
    src/Engine/GameApiShared.cpp
    src/Engine/GameThreadDispatcher.cpp
    src/Engine/AnimationEvents.cpp
    src/Engine/ArmReach.cpp
    src/Engine/BodyDrag.cpp
    src/Engine/Microphone.cpp
    src/Engine/MoreEvents.cpp
    src/Engine/NpcControl.cpp
    src/Engine/PackageFactory.cpp
    src/Engine/PackageKind.cpp
    src/Engine/ObjectHandle.cpp
    src/Engine/Observe.cpp
    src/Engine/PictureFile.cpp
    src/Engine/PlayerControl.cpp
    src/Engine/PlayerView.cpp
    src/Engine/Question.cpp
    src/Engine/QuietNpcs.cpp
    src/Engine/SessionEnd.cpp
    src/Engine/Screenshot.cpp
    src/Engine/ProjectileWatcher.cpp
    src/Engine/Speech.cpp
    src/Engine/StolenItems.cpp
    src/Engine/Highlight.cpp
    src/Engine/Catalog.cpp
    src/Engine/Inspect.cpp
    src/Engine/ItemMoves.cpp
    src/Engine/Overlap.cpp
    src/Engine/Shapes.cpp
    src/Engine/Subtitles.cpp
    src/Engine/WindowShot.cpp
    src/Engine/WorldFacts.cpp
    src/Papyrus/PapyrusBridge.cpp
    src/Papyrus/PapyrusEventHook.cpp
    src/Papyrus/PythonCall.cpp
    src/Persistence/StorageEngine.cpp
    src/Runtime/AgentSetup.cpp
    src/Runtime/FileWatcher.cpp
    src/Runtime/NativeBindings.cpp
    src/Runtime/ScriptWatchdog.cpp
    src/Runtime/NativeBindingsAi.cpp
    src/Runtime/PluginRegistry.cpp
    src/Runtime/PythonLoader.cpp
    src/Runtime/PythonRuntime.cpp
    src/Runtime/RuntimeTelemetry.cpp
    src/Runtime/Whisper.cpp
    src/UI/AgentChat.cpp
    src/UI/AgentTab.cpp
    src/UI/ControlCenter.cpp
    src/UI/Localization.cpp
    src/UI/SmfGui.cpp
    src/UI/SmfPanel.cpp
    src/UI/ScriptEditor.cpp
    src/UI/ScriptsTab.cpp
    src/UI/Style.cpp
    src/UI/VoiceInput.cpp
    src/UI/CustomUiManager.cpp
    src/main.cpp
)

# ---------------------------------------------------------------------------
# Target 1: SKSE Bootstrap Proxy DLL (zero dependency on python313.dll)
# ---------------------------------------------------------------------------
add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "SkyrimPythonFramework"
    AUTHOR "SPF"
    VERSION ${PROJECT_VERSION}
    MINIMUM_SKSE_VERSION 0.0.0.0
    SOURCES
        ${BOOTSTRAP_SOURCES}
        ${HEADERS}
        ${CMAKE_CURRENT_BINARY_DIR}/version.rc
)

# ---------------------------------------------------------------------------
# Target 2: Core Runtime + pybind11 + ImGui DX11 DLL
# ---------------------------------------------------------------------------
add_library(
    SkyrimPythonFrameworkCore
    SHARED
        ${CORE_SOURCES}
        ${HEADERS}
        ${CMAKE_CURRENT_BINARY_DIR}/version.rc
)

set_target_properties(
    SkyrimPythonFrameworkCore
    PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}/Release/SkyrimPythonFramework"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}/Debug/SkyrimPythonFramework"
        PDB_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_BINARY_DIR}/Release/SkyrimPythonFramework"
        PDB_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_BINARY_DIR}/Debug/SkyrimPythonFramework"
)

foreach(_spf_target ${PROJECT_NAME} SkyrimPythonFrameworkCore)
    target_compile_features(${_spf_target} PRIVATE cxx_std_23)
    target_precompile_headers(${_spf_target} PRIVATE include/PCH.h)
    target_compile_definitions(
        ${_spf_target}
        PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
    )
    if(MSVC)
        target_compile_options(${_spf_target} PRIVATE /utf-8 /W4 /wd4100 /wd4201 /wd4324)
        target_compile_options(${_spf_target} PRIVATE $<$<CONFIG:Release>:/Zi>)
        target_link_options(
            ${_spf_target}
            PRIVATE
                $<$<CONFIG:Release>:/DEBUG /OPT:REF /OPT:ICF>
        )
    endif()
    target_include_directories(
        ${_spf_target}
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_BINARY_DIR}/generated
    )
endforeach()

target_link_libraries(
    ${PROJECT_NAME}
    PRIVATE
        spdlog::spdlog
        nlohmann_json::nlohmann_json
)

target_link_libraries(
    SkyrimPythonFrameworkCore
    PRIVATE
        CommonLibSSE
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        imgui::imgui
        pybind11::embed
        d3d11.lib
        dxgi.lib
        windowscodecs.lib
        winhttp.lib
        winmm.lib
        bcrypt.lib
)

add_dependencies(${PROJECT_NAME} SkyrimPythonFrameworkCore)

# ---------------------------------------------------------------------------
# Offline C++23 Unit Tests (pure logic, no Skyrim runtime required)
# ---------------------------------------------------------------------------
enable_testing()
add_executable(
    spf_unit_tests
    tests/cpp/test_main.cpp
    src/Engine/CombatRuleEngine.cpp
    src/Engine/Overlap.cpp
    src/Runtime/PluginRegistry.cpp
    src/UI/CustomUiManager.cpp
)
target_compile_features(spf_unit_tests PRIVATE cxx_std_23)
target_compile_definitions(spf_unit_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(spf_unit_tests PRIVATE /utf-8 /W4 /wd4100)
endif()
target_include_directories(spf_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(spf_unit_tests PRIVATE nlohmann_json::nlohmann_json)
add_test(NAME spf_cpp_unit_tests COMMAND spf_unit_tests)

# The same way of text into Python as in the game, with a real interpreter.
add_executable(spf_text_tests tests/cpp/test_text.cpp)
target_compile_features(spf_text_tests PRIVATE cxx_std_23)
if(MSVC)
    target_compile_options(spf_text_tests PRIVATE /utf-8 /W4)
endif()
target_include_directories(spf_text_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(spf_text_tests PRIVATE pybind11::embed)
add_test(NAME spf_cpp_text_tests COMMAND spf_text_tests)
set_tests_properties(spf_cpp_text_tests PROPERTIES ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:${Python_ROOT_DIR};PYTHONHOME=set:${Python_ROOT_DIR}")

# ---------------------------------------------------------------------------
# Optional deployment (disabled by default; set SPF_DEPLOY_DIR to enable)
# ---------------------------------------------------------------------------
if(DEFINED ENV{SPF_DEPLOY_DIR})
    set(_spf_default_deploy "$ENV{SPF_DEPLOY_DIR}")
else()
    set(_spf_default_deploy "")
endif()
set(SPF_DEPLOY_DIR "${_spf_default_deploy}" CACHE PATH "Target SKSE/Plugins folder for optional deploy (empty = disabled)")
option(SPF_DEPLOY_OVERWRITE_INI "Overwrite an existing deployed SkyrimPythonFramework.ini" OFF)

if(SPF_DEPLOY_DIR)
    set(_spf_ini_src "${CMAKE_CURRENT_SOURCE_DIR}/config/SkyrimPythonFramework.ini")
    set(_spf_ini_dst "${SPF_DEPLOY_DIR}/SkyrimPythonFramework.ini")
    if(SPF_DEPLOY_OVERWRITE_INI)
        set(_spf_ini_cmd ${CMAKE_COMMAND} -E copy_if_different "${_spf_ini_src}" "${_spf_ini_dst}")
    else()
        set(_spf_ini_cmd ${CMAKE_COMMAND} -DSRC=${_spf_ini_src} -DDST=${_spf_ini_dst}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyIfMissing.cmake")
    endif()

    add_custom_command(
        TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SPF_DEPLOY_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SPF_DEPLOY_DIR}/SkyrimPythonFramework"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${SPF_DEPLOY_DIR}/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:SkyrimPythonFrameworkCore>" "${SPF_DEPLOY_DIR}/SkyrimPythonFramework/$<TARGET_FILE_NAME:SkyrimPythonFrameworkCore>"
        COMMAND ${_spf_ini_cmd}
        COMMAND "${Python_EXECUTABLE}" -m tools.package_release --docs-only "${SPF_DEPLOY_DIR}/SkyrimPythonFramework"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Deploying SkyrimPythonFramework ${PROJECT_VERSION} (proxy + core + docs) to ${SPF_DEPLOY_DIR}"
        VERBATIM
    )
    message(STATUS "SkyrimPythonFramework: deploy -> ${SPF_DEPLOY_DIR}")
else()
    message(STATUS "SkyrimPythonFramework: SPF_DEPLOY_DIR empty, post-build deploy disabled")
endif()
