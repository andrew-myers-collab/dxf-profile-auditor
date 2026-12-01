// main.cpp - entry point for the dxfaudit command.
#include <iostream>

#include "dxfaudit.h"

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  return dxa::run(args, std::cout, std::cerr);
}
