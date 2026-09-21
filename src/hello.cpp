#include "hello.hpp"
#include <iostream>

std::thread hello() {
    return std::thread([]() {
        std::cout << "Hello from mth!\n";
    });
}
