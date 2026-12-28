cmake_minimum_required(VERSION 3.16)
project(moteos VERSION 2.0 LANGUAGES C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(MSVC)
  message(FATAL_ERROR "Use MinGW GCC or Clang")
endif()
add_compile_options(-Wall -Wextra -Werror -pedantic -Wvla)
enable_testing()

add_executable(abi_model tests/rv32e/arithmetic.c tests/rv32e/check.c)
add_test(NAME abi_model COMMAND abi_model)

function(host name)
  add_library(mote_${name} STATIC moteos/src/mote.c moteos/port/host/host.c)
  target_include_directories(mote_${name} PUBLIC moteos/include moteos/port/host PRIVATE moteos/port)
  target_compile_definitions(mote_${name} PUBLIC ${ARGN})
  add_executable(test_${name} tests/main.c)
  target_link_libraries(test_${name} PRIVATE mote_${name})
  add_test(NAME ${name} COMMAND test_${name})
endfunction()

host(default)
add_executable(blink examples/host/main.c)
target_link_libraries(blink PRIVATE mote_default)
add_test(NAME blink COMMAND blink)
host(checked MOTE_ASSERT=1)
host(max MOTE_QUEUE=255 MOTE_SLOTS=16)
host(min MOTE_QUEUE=1 MOTE_SLOTS=1)
host(no_mail MOTE_MAIL=0)
host(tickless MOTE_TICKLESS=1)
host(small MOTE_QUEUE=3 MOTE_SLOTS=4 MOTE_MAIL=0)

# 指定新目标时，故意用非法配置编译。正常构建不会生成这些目标。
function(reject name definition)
  add_library(${name} OBJECT EXCLUDE_FROM_ALL moteos/src/mote.c)
  target_compile_definitions(${name} PRIVATE ${definition})
  target_include_directories(${name} PRIVATE moteos/include moteos/port)
  add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ${name})
  set_tests_properties(${name} PROPERTIES WILL_FAIL TRUE RUN_SERIAL TRUE)
endfunction()

reject(queue_zero MOTE_QUEUE=0)
reject(queue_over MOTE_QUEUE=256)
reject(slots_zero MOTE_SLOTS=0)
reject(slots_over MOTE_SLOTS=17)
reject(invalid_mail MOTE_MAIL=2)
reject(invalid_tickless MOTE_TICKLESS=2)

add_executable(clock_48mhz tests/clock/model.c moteos/port/mote_port.c moteos/src/mote.c)
target_include_directories(clock_48mhz PRIVATE tests/clock moteos/include moteos/port)
target_compile_definitions(clock_48mhz PRIVATE MOTE_HZ=48000000u MOTE_TICKLESS=1)
add_test(NAME clock_48mhz COMMAND clock_48mhz)

add_executable(clock_model tests/clock/model.c moteos/port/mote_port.c moteos/src/mote.c)
target_include_directories(clock_model PRIVATE tests/clock moteos/include moteos/port)
target_compile_definitions(clock_model PRIVATE MOTE_HZ=1000000u MOTE_TICKLESS=1)
add_test(NAME clock_model COMMAND clock_model)


# 一个入口完成构建和回归。故意失败的编译只由 CTest 驱动。
add_custom_target(check
  COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
  DEPENDS abi_model blink test_default test_checked test_min test_max
          test_no_mail test_tickless test_small clock_model clock_48mhz
  USES_TERMINAL)
