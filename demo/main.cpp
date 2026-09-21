#include <hello.hpp>

int main() {
    auto helloThread = hello();
    helloThread.join();
    return 0;
}
