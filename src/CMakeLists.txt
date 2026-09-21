add_library(MTH_LIB STATIC
    hello.cpp
)

target_include_directories(MTH_LIB PUBLIC 
    ${CMAKE_SOURCE_DIR}/include
)
