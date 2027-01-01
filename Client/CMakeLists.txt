cmake_minimum_required(VERSION 3.20)
project(Chatter VERSION 1.8.0 LANGUAGES CXX RC)

enable_testing()

if(NOT WIN32)
    message(FATAL_ERROR "Chatter is a native Windows desktop application.")
endif()

add_executable(Chatter
    src/main.cpp
    src/app/App.cpp
    src/core/Json.cpp
    src/core/Logger.cpp
    src/core/CrashHandler.cpp
    src/core/CredentialStore.cpp
    src/core/PathUtil.cpp
    src/core/StringUtil.cpp
    src/config/Model.cpp
    src/config/Serialize.cpp
    src/config/ConfigManager.cpp
    src/config/ProfileManager.cpp
    src/input/HotkeyManager.cpp
    src/input/InputSender.cpp
    src/input/KeyNames.cpp
    src/input/GamepadMatcher.cpp
    src/input/GamepadState.cpp
    src/input/GamepadManager.cpp
    src/input/RadialSelection.cpp
    src/input/RadialControls.cpp
    src/input/ControllerCalibration.cpp
    src/game/RocketLeagueWindow.cpp
    src/game/OpponentContext.cpp
    src/chat/QuickChatManager.cpp
    src/chat/OpponentTemplate.cpp
    src/chat/SmartChatRules.cpp
    src/chat/VariantSelector.cpp
    src/net/AuthManager.cpp
    src/net/Community.cpp
    src/net/UpdateChecker.cpp
    src/net/UsageAnalytics.cpp
    src/ui/RadialWindow.cpp
    src/ui/ControllerArt.cpp
    src/ui/ControllerTextures.cpp
    src/ui/ControllerOverlay.cpp
    src/ui/RadialPresentation.cpp
    src/ui/WheelEditor.cpp
    src/ui/MainWindow.cpp
    src/ui/Renderer.cpp
    src/ui/Ui.cpp
    src/ui/Tray.cpp
    src/ui/DashboardPage.cpp
    src/ui/QuickChatsPage.cpp
    src/ui/ProfilesPage.cpp
    src/ui/CommunityPage.cpp
    src/ui/CommunityPreview.cpp
    src/ui/AccountPage.cpp
    src/ui/SettingsPage.cpp
    src/ui/TestPage.cpp
    src/ui/CalibrationPage.cpp
    src/ui/MappingPage.cpp
    src/ui/AboutPage.cpp
    res/Chatter.rc
)

# Private builds only: the Flipkit mechanics trainer plays gameplay inputs, which the public
# Bindly promises never to do. The output gets its own name so it can't be shipped by mistake.
option(BINDLY_FLIPKIT "Build Bindly-Flipkit.exe with the private mechanics trainer" OFF)
if(BINDLY_FLIPKIT)
    target_sources(Chatter PRIVATE
        src/mechanics/Mechanics.cpp
        src/mechanics/Playback.cpp
        src/mechanics/FreePlayGuard.cpp
        src/mechanics/Runtime.cpp
        src/mechanics/Trainer.cpp
        src/ui/MechanicsPage.cpp
    )
    target_compile_definitions(Chatter PRIVATE BINDLY_FLIPKIT)
    set(BINDLY_OUTPUT_NAME Bindly-Flipkit)
else()
    set(BINDLY_OUTPUT_NAME Bindly)
endif()

target_sources(Chatter PRIVATE src/chat/DirectChat.cpp src/chat/DirectInstall.cpp)

# The instant chat patcher is a Rust program carried inside the executable as a resource,
# because the updater replaces only that one file.
find_program(CARGO_EXECUTABLE cargo HINTS "$ENV{USERPROFILE}/.cargo/bin")
if(NOT CARGO_EXECUTABLE)
    message(FATAL_ERROR "Rust is required to build Bindly's instant chat patcher. Install it from https://rustup.rs.")
endif()
set(DIRECT_CHAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tools/direct-chat")
set(DIRECT_CHAT_TARGET "${CMAKE_CURRENT_BINARY_DIR}/direct-chat")
set(DIRECT_CHAT_EXE "${DIRECT_CHAT_TARGET}/release/bindly-direct-chat.exe")
file(GLOB_RECURSE DIRECT_CHAT_SOURCES CONFIGURE_DEPENDS "${DIRECT_CHAT_DIR}/src/*")
add_custom_command(OUTPUT "${DIRECT_CHAT_EXE}"
    COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${DIRECT_CHAT_TARGET}"
            "${CARGO_EXECUTABLE}" build --release --locked
    COMMAND "${CMAKE_COMMAND}" -E touch "${DIRECT_CHAT_EXE}"
    DEPENDS ${DIRECT_CHAT_SOURCES} "${DIRECT_CHAT_DIR}/Cargo.toml" "${DIRECT_CHAT_DIR}/Cargo.lock"
            "${DIRECT_CHAT_DIR}/.cargo/config.toml"
    WORKING_DIRECTORY "${DIRECT_CHAT_DIR}"
    COMMENT "Building the instant chat patcher"
    VERBATIM)
add_custom_target(direct_chat_patcher DEPENDS "${DIRECT_CHAT_EXE}")
add_dependencies(Chatter direct_chat_patcher)
target_include_directories(Chatter PRIVATE "${DIRECT_CHAT_TARGET}/release")

# windres does not always track nested includes on incremental builds.
set_property(SOURCE res/Chatter.rc APPEND PROPERTY OBJECT_DEPENDS
    "${DIRECT_CHAT_EXE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app/Version.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/res/Chatter.manifest"
)
target_compile_features(Chatter PRIVATE cxx_std_20)
set_target_properties(Chatter PROPERTIES
    OUTPUT_NAME ${BINDLY_OUTPUT_NAME}
    CXX_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)
target_include_directories(Chatter PRIVATE src res third_party/sdl2/include)
target_link_libraries(Chatter PRIVATE windowscodecs)
target_compile_definitions(Chatter PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00 WINVER=0x0A00
)
if(MINGW)
    target_link_libraries(Chatter PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl2/lib/libSDL2.a"
        d2d1 dwrite d3d11 dxgi dwmapi shcore ole32 shell32 shlwapi
        user32 gdi32 comctl32 advapi32 uxtheme uuid
        winmm imm32 oleaut32 version setupapi dinput8 wininet crypt32 dbghelp ws2_32
    )
elseif(MSVC)
    target_link_libraries(Chatter PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl2/lib/SDL2.lib"
        d2d1 dwrite d3d11 dxgi dwmapi shcore ole32 shell32 shlwapi
        user32 gdi32 comctl32 advapi32 uxtheme uuid
        winmm imm32 oleaut32 version setupapi wininet crypt32 dbghelp ws2_32
    )
endif()

if(MSVC)
    target_compile_options(Chatter PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8;/EHsc>")
    # The resource script contains the single authoritative application manifest.
    target_link_options(Chatter PRIVATE /MANIFEST:NO)
elseif(MINGW)
    target_compile_options(Chatter PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-pthread;-finput-charset=UTF-8>")
    target_link_options(Chatter PRIVATE -municode -mwindows -static -static-libgcc -static-libstdc++ -pthread
        "$<$<CONFIG:Release>:-s>")
else()
    message(FATAL_ERROR "Use MSVC or a MinGW-w64 toolchain to build Chatter.")
endif()

install(TARGETS Chatter RUNTIME DESTINATION .)

add_executable(smoke_test
    tools/smoke_test.cpp
    src/core/Json.cpp
    src/core/CredentialStore.cpp
    src/core/Logger.cpp
    src/core/PathUtil.cpp
    src/core/StringUtil.cpp
    src/config/Model.cpp
    src/config/Serialize.cpp
    src/config/ConfigManager.cpp
    src/config/ProfileManager.cpp
    src/input/HotkeyManager.cpp
    src/input/InputSender.cpp
    src/input/KeyNames.cpp
    src/input/GamepadMatcher.cpp
    src/input/GamepadState.cpp
    src/input/GamepadManager.cpp
    src/input/RadialSelection.cpp
    src/input/RadialControls.cpp
    src/input/ControllerCalibration.cpp
    src/game/RocketLeagueWindow.cpp
    src/game/OpponentContext.cpp
    src/chat/QuickChatManager.cpp
    src/chat/OpponentTemplate.cpp
    src/chat/SmartChatRules.cpp
    src/chat/VariantSelector.cpp
    src/chat/DirectChat.cpp
    src/net/UsageAnalytics.cpp
    src/ui/RadialPresentation.cpp
    src/ui/WheelEditor.cpp
)
target_compile_features(smoke_test PRIVATE cxx_std_20)
target_include_directories(smoke_test PRIVATE src res third_party/sdl2/include)
target_compile_definitions(smoke_test PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    _WIN32_WINNT=0x0A00 WINVER=0x0A00
)
if(MINGW)
    target_link_libraries(smoke_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl2/lib/libSDL2.a"
        winmm imm32 oleaut32 version setupapi dinput8 wininet crypt32 dbghelp ws2_32
        user32 gdi32 comctl32 advapi32 uxtheme uuid
    )
    target_compile_options(smoke_test PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-pthread;-finput-charset=UTF-8>")
    target_link_options(smoke_test PRIVATE -municode -static -static-libgcc -static-libstdc++ -pthread)
elseif(MSVC)
    target_link_libraries(smoke_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdl2/lib/SDL2.lib"
        winmm imm32 oleaut32 version setupapi wininet crypt32 dbghelp ws2_32
        user32 gdi32 comctl32 advapi32 uxtheme uuid
        winmm imm32 oleaut32 version setupapi
    )
    target_compile_options(smoke_test PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8;/EHsc>")
endif()

# These programs use assert for checks and setup; Release builds must run both.
add_executable(test_controller_textures tools/test_controller_textures.cpp
    src/ui/ControllerTextures.cpp src/ui/ControllerArt.cpp src/core/PathUtil.cpp)
target_compile_definitions(test_controller_textures PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(test_controller_textures PRIVATE windowscodecs ole32 shell32 uuid d2d1 dwrite bcrypt)
if(MINGW)
    target_link_options(test_controller_textures PRIVATE -static -pthread)
endif()
add_executable(test_smart_rules tools/test_smart_rules.cpp src/chat/SmartChatRules.cpp src/config/Model.cpp)
add_executable(test_stats_api_payload tools/test_stats_api_payload.cpp src/core/Json.cpp src/core/StringUtil.cpp)
add_executable(test_usage_analytics tools/test_usage_analytics.cpp src/net/UsageAnalytics.cpp
    src/core/Json.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp)
target_compile_definitions(test_usage_analytics PRIVATE BINDLY_USAGE_TEST _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(test_usage_analytics PRIVATE bcrypt ole32 shell32 uuid)
foreach(target IN ITEMS Chatter smoke_test)
    target_link_libraries(${target} PRIVATE winhttp bcrypt)
endforeach()
add_executable(test_community tools/test_community.cpp src/net/Community.cpp src/core/Json.cpp src/core/StringUtil.cpp)
target_compile_definitions(test_community PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(test_community PRIVATE winhttp crypt32)
if(MINGW)
    target_link_options(test_community PRIVATE -static -pthread)
endif()
add_executable(test_update tools/test_update.cpp src/net/UpdateChecker.cpp
    src/core/Json.cpp src/core/Logger.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp)
target_compile_definitions(test_update PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(test_update PRIVATE ole32 shell32 uuid wininet bcrypt)
if(MINGW)
    target_link_options(test_update PRIVATE -static -pthread)
endif()
add_executable(test_live_roster tools/test_live_roster.cpp src/game/OpponentContext.cpp
    src/core/Json.cpp src/core/Logger.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp)
target_compile_definitions(test_live_roster PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_link_libraries(test_live_roster PRIVATE ole32 shell32 uuid wininet ws2_32)
if(MINGW)
    target_link_options(test_live_roster PRIVATE -static -pthread)
endif()
# The mechanics code is tested in every configuration, even though only BINDLY_FLIPKIT
# builds link it into the app.
add_executable(test_mechanics tools/test_mechanics.cpp src/mechanics/Mechanics.cpp src/mechanics/Runtime.cpp
    src/input/KeyNames.cpp src/core/Json.cpp src/core/StringUtil.cpp)
add_executable(test_direct_chat tools/test_direct_chat.cpp src/chat/DirectChat.cpp
    src/core/Json.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp)
add_executable(test_direct_install tools/test_direct_install.cpp src/chat/DirectChat.cpp src/chat/DirectInstall.cpp
    src/core/Json.cpp src/core/Logger.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp)
foreach(target IN ITEMS test_direct_chat test_direct_install)
    target_compile_definitions(${target} PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_link_libraries(${target} PRIVATE ole32 shell32 uuid user32 ws2_32)
    if(MINGW)
        target_link_options(${target} PRIVATE -static -pthread)
    endif()
endforeach()
add_executable(test_input_sender tools/test_input_sender.cpp src/input/InputSender.cpp src/core/StringUtil.cpp)
add_executable(test_chat_pipeline tools/test_chat_pipeline.cpp
    src/core/Json.cpp src/core/Logger.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp
    src/config/Model.cpp src/config/Serialize.cpp src/config/ConfigManager.cpp src/config/ProfileManager.cpp
    src/input/KeyNames.cpp src/input/InputSender.cpp src/game/OpponentContext.cpp
    src/chat/QuickChatManager.cpp src/chat/OpponentTemplate.cpp src/chat/SmartChatRules.cpp
    src/chat/VariantSelector.cpp src/net/UsageAnalytics.cpp)
target_compile_definitions(test_chat_pipeline PRIVATE BINDLY_CHAT_TEST)
target_link_libraries(test_chat_pipeline PRIVATE ole32 shell32 uuid wininet ws2_32 winhttp bcrypt)
add_executable(test_direct_pipeline tools/test_direct_pipeline.cpp
    src/core/Json.cpp src/core/Logger.cpp src/core/PathUtil.cpp src/core/StringUtil.cpp
    src/config/Model.cpp src/config/Serialize.cpp src/config/ConfigManager.cpp src/config/ProfileManager.cpp
    src/input/KeyNames.cpp src/input/InputSender.cpp src/game/OpponentContext.cpp
    src/chat/QuickChatManager.cpp src/chat/OpponentTemplate.cpp src/chat/SmartChatRules.cpp
    src/chat/VariantSelector.cpp src/net/UsageAnalytics.cpp)
target_compile_definitions(test_direct_pipeline PRIVATE BINDLY_CHAT_TEST)
target_link_libraries(test_direct_pipeline PRIVATE ole32 shell32 uuid wininet ws2_32 winhttp bcrypt)
foreach(target IN ITEMS test_input_sender test_chat_pipeline test_direct_pipeline)
    target_compile_definitions(${target} PRIVATE BINDLY_INPUT_TEST _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_link_libraries(${target} PRIVATE user32)
    if(MINGW)
        target_link_options(${target} PRIVATE -static -pthread)
    endif()
endforeach()
foreach(test IN ITEMS smoke_test test_smart_rules test_stats_api_payload test_live_roster test_usage_analytics test_controller_textures test_input_sender test_chat_pipeline test_community test_update test_mechanics test_direct_chat test_direct_install test_direct_pipeline)
    target_compile_features(${test} PRIVATE cxx_std_20)
    target_include_directories(${test} PRIVATE src)
    target_compile_definitions(${test} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MSVC)
        target_compile_options(${test} PRIVATE /UNDEBUG /utf-8)
    else()
        target_compile_options(${test} PRIVATE -UNDEBUG)
    endif()
    add_test(NAME ${test} COMMAND ${test})
    set_tests_properties(${test} PROPERTIES TIMEOUT 60)
endforeach()
add_test(NAME test_usage_first_run COMMAND test_usage_analytics first-run)
set_tests_properties(test_usage_first_run PROPERTIES TIMEOUT 60)
