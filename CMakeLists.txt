cmake_minimum_required(VERSION 3.16)

set(CMAKE_TOOLCHAIN_FILE "${CMAKE_SOURCE_DIR}/sys/cmake/toolchain.cmake")
project(${PROJNAME} VERSION 1.0 LANGUAGES ASM C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(config/config.cmake)

file(GLOB_RECURSE SOURCES_ASM ${PROJECT_SOURCE_DIR}/src/*.S)
file(GLOB_RECURSE SOURCES_C ${PROJECT_SOURCE_DIR}/src/*.c)
file(GLOB_RECURSE SOURCES_CXX ${PROJECT_SOURCE_DIR}/src/*.cpp)
set(SOURCES ${SOURCES_ASM} ${SOURCES_C} ${SOURCES_CXX})
add_executable(${PROJECT_NAME} ${SOURCES})

target_include_directories(${PROJECT_NAME} PRIVATE lib)
target_include_directories(${PROJECT_NAME} PRIVATE lib/imgui)
target_include_directories(${PROJECT_NAME} PRIVATE lib/custom)
target_include_directories(${PROJECT_NAME} PRIVATE lib/OdysseyHeaders)

file(GLOB LIBS_OH LIST_DIRECTORIES true lib/OdysseyHeaders/*)
file(GLOB LIBS_CUST LIST_DIRECTORIES true lib/custom/*)
target_include_directories(${PROJECT_NAME} PRIVATE ${LIBS_CUST} ${LIBS_OH})

include(sys/cmake/module.cmake)
include(sys/cmake/deploy.cmake)
include(sys/cmake/sail.cmake)
usesail(${PROJECT_NAME})


option(GAME_141 "Build for game 1.4.1 instead of 1.0.0" OFF)
if (GAME_141)
    target_compile_definitions(${PROJECT_NAME} PRIVATE SMO_141)
    set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/syms141/smo130.sym)
    # The same table again, with 1.4.1's addresses (syms141/): sail takes the one for the running game first.
    add_custom_command(TARGET ${PROJECT_NAME} PRE_LINK
        COMMAND ${SAIL_BIN} ${CMAKE_CURRENT_SOURCE_DIR}/config/ModuleList.sym ${CMAKE_CURRENT_SOURCE_DIR}/config/VersionList.sym
            ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CXX_COMPILER} 0 ${SAIL_REVISION}
            ${CMAKE_CURRENT_SOURCE_DIR}/syms ${CMAKE_CURRENT_SOURCE_DIR}/sys/addons/*/syms ${CMAKE_CURRENT_SOURCE_DIR}/syms141)
endif()

target_compile_definitions(${PROJECT_NAME} PRIVATE DEBUGLOG=${DEBUGLOG})
target_compile_definitions(${PROJECT_NAME} PRIVATE SERVERIP="${SERVERIP}")
target_compile_definitions(${PROJECT_NAME} PRIVATE BUILDVER="${BUILDVER}")

target_compile_definitions(${PROJECT_NAME} PRIVATE IMGUI_USER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/include/imconfig.h")
