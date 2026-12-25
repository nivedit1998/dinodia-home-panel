cmake_minimum_required(VERSION 3.20)
project(dinodia_home_panel C)
set(CMAKE_C_STANDARD 11)

set(LV_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/sim/lv_conf.h CACHE STRING "" FORCE)
set(LV_CONF_BUILD_DISABLE_EXAMPLES ON CACHE BOOL "" FORCE)
set(LV_CONF_BUILD_DISABLE_DEMOS ON CACHE BOOL "" FORCE)
include(FetchContent)
# LVGL v9.2.2, pinned by commit
FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git
  GIT_TAG 7f07a129e8d77f4984fff8e623fd5be18ff42e74)
FetchContent_MakeAvailable(lvgl)

find_package(SDL2 REQUIRED)
target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})

file(GLOB PANEL_SOURCES CONFIGURE_DEPENDS src/*.c fonts/*.c)
add_executable(panel_sim sim/main.c ${PANEL_SOURCES})
target_include_directories(panel_sim PRIVATE src)
target_link_libraries(panel_sim PRIVATE lvgl SDL2::SDL2)
target_compile_options(panel_sim PRIVATE -Wall -Wextra)

enable_testing()
add_executable(test_model tests/test_model.c src/model.c src/sample_home.c)
target_include_directories(test_model PRIVATE src)
target_compile_options(test_model PRIVATE -Wall -Wextra -UNDEBUG)
add_test(NAME model COMMAND test_model)
