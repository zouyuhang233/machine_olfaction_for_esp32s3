# ============================================================
# LVGL PC 仿真工程（Windows GDI 后端，不需要 SDL / 不需要硬件）
#
# 复用固件源码，不复制、不修改：
#   ../machine_olfaction_system/managed_components/lvgl__lvgl   LVGL 9.4.0
#   ../machine_olfaction_system/components/ui                   全部 UI + app_ui.c
#
# 只有 sim/shim 与 sim/src 是仿真专属的替身实现。
# 业务服务层用 sim/src/services_sim.c（假数据），不编固件那份走 I²C 的 services.c。
# ============================================================
cmake_minimum_required(VERSION 3.21)
project(OlfactionSim LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

get_filename_component(FW_ROOT "${CMAKE_CURRENT_LIST_DIR}/../machine_olfaction_system" ABSOLUTE)
set(LVGL_ROOT "${FW_ROOT}/managed_components/lvgl__lvgl")
set(UI_ROOT   "${FW_ROOT}/components/ui")

if(NOT EXISTS "${LVGL_ROOT}/lvgl.h")
    message(FATAL_ERROR "找不到 LVGL：${LVGL_ROOT}")
endif()
if(NOT EXISTS "${UI_ROOT}/app_ui.c")
    message(FATAL_ERROR "找不到 UI 组件：${UI_ROOT}")
endif()

# ---------------- 源码 ----------------
file(GLOB_RECURSE LVGL_SOURCES CONFIGURE_DEPENDS "${LVGL_ROOT}/src/*.c")
file(GLOB_RECURSE UI_SOURCES   CONFIGURE_DEPENDS "${UI_ROOT}/*.c")
file(GLOB_RECURSE SIM_SOURCES  CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/src/*.c")

add_executable(olfaction_sim
    main_sim.c
    ${SIM_SOURCES}
    ${UI_SOURCES}
    ${LVGL_SOURCES}
)

# ---------------- 头文件 ----------------
# 全部用 -iquote（只参与 #include "..." 搜索），不用 -I。
# 原因：windows.h -> winnt.h -> immintrin.h 里是 #include <avx512...intrin.h>，
# 若把本工程的长路径挂进 -I，MinGW 会在这些目录里找系统内建头并直接报
# "Invalid argument" 编译中断。本工程所有 include 都是双引号形式，-iquote 足够。
set(SIM_QUOTE_DIRS
    "${CMAKE_CURRENT_LIST_DIR}"          # lv_conf.h
    "${CMAKE_CURRENT_LIST_DIR}/shim"     # esp_*.h / driver/*.h 一律命中仿真替身
    "${CMAKE_CURRENT_LIST_DIR}/src"
    "${LVGL_ROOT}"
    "${LVGL_ROOT}/src"
    "${UI_ROOT}"
    "${UI_ROOT}/custom"
    "${FW_ROOT}/components/bsp/include"
    "${FW_ROOT}/components/lcd/include"
    "${FW_ROOT}/components/font/include"
    "${FW_ROOT}/components/buttons/include"
    "${FW_ROOT}/components/app_services/include"
    "${FW_ROOT}/components/mq137/include"
    "${FW_ROOT}/components/scd41/include"
)
foreach(dir IN LISTS SIM_QUOTE_DIRS)
    target_compile_options(olfaction_sim PRIVATE "-iquote${dir}")
endforeach()

# LV_CONF_INCLUDE_SIMPLE：让 LVGL 直接 #include "lv_conf.h"
target_compile_definitions(olfaction_sim PRIVATE
    LV_CONF_INCLUDE_SIMPLE=1
    APP_UI_SIM_HOOKS=1
    _CRT_SECURE_NO_WARNINGS
)

if(MINGW)
    target_compile_options(olfaction_sim PRIVATE
        -O2 -Wall
        -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
        -Wno-misleading-indentation -Wno-sign-compare
    )
    target_link_options(olfaction_sim PRIVATE -static-libgcc)
endif()

# Windows GDI 后端需要的系统库
target_link_libraries(olfaction_sim PRIVATE user32 gdi32 winmm imm32)