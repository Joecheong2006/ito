add_library(itolib STATIC
    ThreadPool.cpp
)

target_include_directories(itolib PUBLIC 
    ${CMAKE_SOURCE_DIR}/include
)
