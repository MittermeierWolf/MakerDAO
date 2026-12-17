#include "dao/runtime/area_view.hpp"

#include <exception>
#include <iostream>

int main(int argc, char** argv) {
  try {
    auto task = dao::runtime::run_area_view(argc, argv, nullptr);
    while (!task.done()) {
      task.resume();
    }
    return task.result();
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: " << error.what() << '\n';
    return 1;
  }
}
