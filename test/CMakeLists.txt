if(NOT MSVC AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_compile_options(itolib PRIVATE -fsanitize=thread -g)
    target_link_options(itolib PRIVATE -fsanitize=thread)
endif()

add_library(test_common INTERFACE)
target_compile_options(test_common INTERFACE
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive->
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic -g>
)

if(NOT MSVC AND (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_link_options(test_common INTERFACE -fsanitize=thread)
endif()
target_link_libraries(test_common INTERFACE itolib)

add_executable(test_stage2 test_stage2.cpp)
target_link_libraries(test_stage2 PRIVATE test_common)
add_test(NAME TestStage2 COMMAND test_stage2)

add_executable(test_stage3 test_stage3.cpp)
target_link_libraries(test_stage3 PRIVATE test_common)
add_test(NAME TestStage3 COMMAND test_stage3)

add_executable(test_latch test_latch.cpp)
target_link_libraries(test_latch PRIVATE test_common)
add_test(NAME TestLatch COMMAND test_latch)

add_executable(test_parallel_for test_parallel_for.cpp)
target_link_libraries(test_parallel_for PRIVATE test_common)
add_test(NAME TestParallelFor COMMAND test_parallel_for)

add_executable(test_parallel_for_2d test_parallel_for_2d.cpp)
target_link_libraries(test_parallel_for_2d PRIVATE test_common)
add_test(NAME TestParallelFor2D COMMAND test_parallel_for_2d)

# Create a custom target named 'build_tests'
add_custom_target(build_tests)

set_tests_properties(TestStage2 TestStage3 TestLatch TestParallelFor TestParallelFor2D PROPERTIES TIMEOUT 10)

# Attach your test executables to it
add_dependencies(build_tests test_stage2 test_stage3 test_latch test_parallel_for test_parallel_for_2d)
