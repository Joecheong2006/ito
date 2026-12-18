find_package(benchmark CONFIG REQUIRED)
add_executable(ito_bench ito_bench.cpp)
target_link_libraries(ito_bench PRIVATE itolib benchmark::benchmark)

target_compile_options(ito_bench PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra>
)

target_compile_definitions(ito_bench PRIVATE
    ITO_BUILD_TYPE="$<CONFIG>"
    ITO_COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
