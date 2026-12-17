find_package(benchmark CONFIG REQUIRED)
add_executable(ito_bench ito_bench.cpp)
target_compile_options(ito_bench PRIVATE -Wall -Wextra)
target_link_libraries(ito_bench PRIVATE itolib benchmark::benchmark)
