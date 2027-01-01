cmake_minimum_required(VERSION 3.22)
project(rcx CXX)
set(CMAKE_CXX_STANDARD 20)
add_subdirectory(${YOGA_DIR}/yoga yogacore)
add_library(hermesvm SHARED IMPORTED)
set_target_properties(hermesvm PROPERTIES IMPORTED_LOCATION ${HERMES_LIBS}/${ANDROID_ABI}/libhermesvm.so)
add_library(jsi SHARED ${HERMES_DIR}/API/jsi/jsi/jsi.cpp ${HERMES_DIR}/API/jsi/jsi/jsilib-posix.cpp)
target_include_directories(jsi PRIVATE ${HERMES_DIR}/API/jsi)
find_program(NODE_EXECUTABLE node)
if(NODE_EXECUTABLE)
  execute_process(
    COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../cli/gen-supported-props.mjs
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..
  )
endif()
add_library(rcx SHARED jni.cpp ../../../../../core/rcx.cpp)
target_include_directories(rcx PRIVATE ../../../../../core ${YOGA_DIR} ${HERMES_DIR}/API ${HERMES_DIR}/API/jsi ${HERMES_DIR}/public)
target_link_libraries(rcx yogacore hermesvm jsi log)
