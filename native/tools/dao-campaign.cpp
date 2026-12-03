#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "dao/content/campaign.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  try {
    fs::path path;
    fs::path root;
    bool summary = false;
    bool pretty = false;
    bool validate = false;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "-h" || argument == "--help") {
        std::cout << "usage: dao-campaign <cif> [--summary] [--pretty] "
                     "[--root <root> --validate]\n";
        return 0;
      }
      if (argument == "--summary") {
        summary = true;
      } else if (argument == "--pretty") {
        pretty = true;
      } else if (argument == "--validate") {
        validate = true;
      } else if (argument == "--root") {
        if (index + 1 >= argc) {
          throw std::runtime_error("--root requires a value");
        }
        root = argv[++index];
      } else if (argument.starts_with('-')) {
        throw std::runtime_error("unknown option: " + std::string(argument));
      } else if (path.empty()) {
        path = argument;
      } else {
        throw std::runtime_error("unexpected argument: " + std::string(argument));
      }
    }
    if (path.empty()) {
      throw std::runtime_error("missing CIF path");
    }

    const auto config = dao::content::read_campaign(path);
    if (validate) {
      if (root.empty()) {
        throw std::runtime_error("--validate requires --root");
      }
      std::cout << dao::content::validation_json(
                       dao::content::validate_areas(root, config), pretty)
                << '\n';
    } else if (summary) {
      std::cout << dao::content::summary_json(dao::content::summarize(config), pretty)
                << '\n';
    } else {
      std::cout << dao::content::campaign_json(config, pretty) << '\n';
    }
    return 0;
  } catch (const std::exception& exception) {
    std::cerr << "dao-campaign: " << exception.what() << '\n';
    return 2;
  }
}
