cmake_minimum_required(VERSION 3.0.0 FATAL_ERROR)

project(driver VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Module info
add_definitions(-D__KERNEL__ -DMODULE)

execute_process(
        COMMAND uname -r
        OUTPUT_VARIABLE KERNEL_RELEASE
        OUTPUT_STRIP_TRAILING_WHITESPACE
)

find_path(
        KERNEL_HEADERS_DIR
        include/linux/user.h
        PATHS /usr/src/linux-headers-${KERNEL_RELEASE}
)

message(STATUS "Kernel release: ${KERNEL_RELEASE}")
message(STATUS "Kernel headers: ${KERNEL_HEADERS_DIR}")

include_directories(${KERNEL_HEADERS_DIR}/include)

set(DRIVER_NAME xdma_driver)
set(SOURCE_NAMES xdma_lib xdma_cdev xdma_mod)

add_compile_definitions(KBUILD_MODNAME="${DRIVER_NAME}")

foreach (NAME ${SOURCE_NAMES})
    set(SOURCE_FILES ${SOURCE_FILES} ${NAME}.c)
endforeach()

# Generate the Kbuild file through cmake.
FILE(WRITE ${CMAKE_CURRENT_SOURCE_DIR}/Kbuild "obj-m := ${DRIVER_NAME}.o\n")
FILE(APPEND ${CMAKE_CURRENT_SOURCE_DIR}/Kbuild "${DRIVER_NAME}-y := ")
foreach (NAME ${SOURCE_NAMES})
        FILE(APPEND ${CMAKE_CURRENT_SOURCE_DIR}/Kbuild "${NAME}.o ")
endforeach ()

## Parse c files
add_library(dummy_lib STATIC ${SOURCE_FILES})

set(KBUILD_CMD
        $(MAKE) -C ${KERNEL_HEADERS_DIR} modules
        M=${CMAKE_CURRENT_BINARY_DIR} src=${CMAKE_CURRENT_SOURCE_DIR}
)

set(DRIVER_KO_FILE ${DRIVER_NAME}.ko)
add_custom_command(OUTPUT ${DRIVER_KO_FILE}
        COMMAND ${KBUILD_CMD}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        DEPENDS ${SOURCE_FILES}
        VERBATIM
)

add_custom_target(kernel_module DEPENDS ${DRIVER_KO_FILE})
