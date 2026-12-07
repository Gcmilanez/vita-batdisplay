cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(ShellBat C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

option(ENABLE_LOGGING "Enable debug logging to ux0:shellbat.log" OFF)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -Wall -Wextra -Werror -O2 -fno-builtin -std=gnu99")

set(TAIHEN_DIR "" CACHE PATH "Optional path to a local taiHEN include/lib directory")
if(TAIHEN_DIR AND EXISTS "${TAIHEN_DIR}/include/taihen.h")
  include_directories("${TAIHEN_DIR}/include")
endif()

link_directories(
  ${CMAKE_CURRENT_BINARY_DIR}
)
if(TAIHEN_DIR AND EXISTS "${TAIHEN_DIR}/lib/libtaihen_stub.a")
  link_directories("${TAIHEN_DIR}/lib")
endif()

set(SHELLBAT_SOURCES
  main.c
)

set(SHELLBAT_LIBS
  taihen_stub
  SceLibKernel_stub
  gcc
  ScePower_stub
  SceKernelModulemgr_stub
)

if(ENABLE_LOGGING)
  add_definitions(-DENABLE_LOGGING)
  list(APPEND SHELLBAT_SOURCES log.c)
  list(APPEND SHELLBAT_LIBS SceIofilemgr_stub)
endif()

add_executable(shellbat ${SHELLBAT_SOURCES})

target_link_libraries(shellbat ${SHELLBAT_LIBS})

set_target_properties(shellbat
  PROPERTIES LINK_FLAGS "-nostdlib"
)

vita_create_self(shellbat.suprx shellbat
  UNSAFE
  CONFIG ${CMAKE_SOURCE_DIR}/shellbat.yml
)
