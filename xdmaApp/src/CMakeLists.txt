cmake_minimum_required(VERSION 3.8)
project(xdma_api2)

#set(CMAKE_BUILD_TYPE "Debug")
#set(CMAKE_CXX_FLAGS_DEBUG "$ENV{CXXFLAGS} -O0 -Wall -g2 -ggdb")

add_definitions("-fvisibility=hidden")
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)

add_library(${CMAKE_PROJECT_NAME} SHARED
    uxi_xdma.cpp
    xdma_api2.cpp
    xdma_api2_hub.cpp
    xdma_api2_ip.cpp
    xdma_api2_platform.cpp
    xdma_api2_tool.cpp
    xdma_driver_core.cpp
)
target_link_libraries(${PROJECT_NAME} )
set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "")
set_target_properties(${PROJECT_NAME} PROPERTIES INSTALL_RPATH "$ORIGIN")
