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
if(APPLE AND EXISTS /opt/homebrew/opt/openssl@3)
  set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl@3)
endif()
find_package(OpenSSL 3 REQUIRED)
find_package(Threads REQUIRED)
target_include_directories(lvgl PUBLIC ${SDL2_INCLUDE_DIRS})

file(GLOB PANEL_SOURCES CONFIGURE_DEPENDS src/*.c fonts/*.c)
# cJSON v1.7.18, bundled; the board uses the same library from ESP-IDF
add_library(cjson STATIC third_party/cjson/cJSON.c)
target_include_directories(cjson PUBLIC third_party/cjson)
add_compile_definitions(SAMPLE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sim/data" CONTRACT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/contract/examples")

add_executable(panel_sim sim/main.c sim/hub.c sim/port_mac.c ${PANEL_SOURCES})
target_include_directories(panel_sim PRIVATE src)
target_link_libraries(panel_sim PRIVATE lvgl SDL2::SDL2 cjson OpenSSL::Crypto OpenSSL::SSL Threads::Threads)
target_compile_options(panel_sim PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

enable_testing()
add_executable(test_model tests/test_model.c sim/hub.c src/store.c src/model.c src/floors.c src/sample_home.c)
target_include_directories(test_model PRIVATE src sim)
target_link_libraries(test_model PRIVATE cjson)
target_compile_options(test_model PRIVATE -Wall -Wextra -Wno-missing-field-initializers -UNDEBUG)
add_test(NAME model COMMAND test_model)
add_executable(test_link tests/test_link.c sim/port_mac.c src/link.c src/events.c src/store.c src/model.c src/floors.c)
target_include_directories(test_link PRIVATE src sim)
target_link_libraries(test_link PRIVATE cjson OpenSSL::Crypto OpenSSL::SSL Threads::Threads)
target_compile_options(test_link PRIVATE -Wall -Wextra -Wno-missing-field-initializers -UNDEBUG)
add_test(NAME link COMMAND test_link)
