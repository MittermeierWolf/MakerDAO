#include "dao/runtime/area_view.hpp"

#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  try {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index) {
      args.emplace_back(argv[index]);
    }
    for (;;) {
      std::vector<char*> pointers;
      pointers.reserve(args.size());
      for (auto& argument : args) {
        pointers.push_back(argument.data());
      }
      dao::runtime::AreaTransitionOutcome transition;
      auto task = dao::runtime::run_area_view(static_cast<int>(pointers.size()), pointers.data(),
                                              nullptr, nullptr, &transition);
      while (!task.done()) {
        task.resume();
      }
      const int status = task.result();
      if (status != 0 || !transition.requested || transition.area.empty()) {
        return status;
      }
      std::printf("loading destination area %s", transition.area.c_str());
      if (!transition.waypoint.empty()) {
        std::printf(" at waypoint %s", transition.waypoint.c_str());
      }
      std::printf("\n");
      std::fflush(stdout);
      std::vector<std::string> next;
      if (args.size() >= 2) {
        next.push_back(args[0]);
        next.push_back(args[1]);
      }
      for (std::size_t index = 2; index < args.size(); ++index) {
        if ((args[index] == "--area" || args[index] == "--waypoint" ||
             args[index] == "--use") &&
            index + 1 < args.size()) {
          ++index;
          continue;
        }
        next.push_back(args[index]);
      }
      next.push_back("--area");
      next.push_back(transition.area);
      if (!transition.waypoint.empty()) {
        next.push_back("--waypoint");
        next.push_back(transition.waypoint);
      }
      args = std::move(next);
    }
  } catch (const std::exception& error) {
    std::cerr << "dao-area-view: " << error.what() << '\n';
    return 1;
  }
}
