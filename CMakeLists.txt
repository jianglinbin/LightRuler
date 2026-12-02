cmake_minimum_required(VERSION 3.20)
project(LightRuler VERSION 0.1.0 LANGUAGES CXX)

# 版本号唯一真值：本文件 project(VERSION)（AGENTS.md §0 单一真值条款）
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 嵌入版本信息与程序图标（RC 资源）；版本号单一真值为本文件 project(VERSION)
string(REPLACE "." "," RC_FILEVERSION "${PROJECT_VERSION}")
set(RC_FILEVERSION "${RC_FILEVERSION},0")
set(ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/lightruler.ico")
configure_file(src/app/lightruler.rc.in ${CMAKE_CURRENT_BINARY_DIR}/lightruler.rc @ONLY)

# WIN32 = GUI 子系统（wWinMain 入口，无控制台）
add_executable(lightruler WIN32
    src/main.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/lightruler.rc
    src/util/log.cpp
    src/util/strconv.cpp
    src/core/display_edid.cpp
    src/core/display_manager.cpp
    src/core/backend.cpp
    src/core/backend_wmi.cpp
    src/core/backend_ddc.cpp
    src/core/backend_gamma.cpp
    src/core/gamma_unlock.cpp
    src/core/config.cpp
    src/core/hotkeys.cpp
    src/core/scheduler.cpp
    src/app/tray.cpp
    src/app/panel.cpp
    src/app/app.cpp
)

target_include_directories(lightruler PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(lightruler PRIVATE
    user32 gdi32 shell32 comctl32 ole32 oleaut32 wbemuuid dxva2 advapi32)

if(MSVC)
    # 零警告门槛：/WX 把警告当错误（AGENTS.md §0），/utf-8 保证源码中文注释安全
    target_compile_options(lightruler PRIVATE /W4 /permissive- /WX /utf-8)
    target_compile_definitions(lightruler PRIVATE
        WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()
