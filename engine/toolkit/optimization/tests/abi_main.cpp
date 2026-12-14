// The C ABI (src/abi.cpp) natively: `paperboat_optimization_abi <lp|qp|nlp> <out.jsonl> <problem.json>...` writes each
// result JSON without its solve_time to <out.jsonl>, one per line, as wasm/check.py writes optimization.wasm's, so CI
// can compare the two builds. What the solver prints goes to stdout.

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

extern "C" const char* pb_opt_solve(int kind, const char* problem, std::size_t size);

int main(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: paperboat_optimization_abi <lp|qp|nlp> <out.jsonl> <problem.json>...\n";
    return 2;
  }
  const std::string name = argv[1];
  const int kind = name == "nlp" ? 2 : name == "qp" ? 1 : 0;
  std::ofstream out(argv[2]);
  int code = 0;
  for (int i = 3; i < argc; ++i) {
    std::ifstream in(argv[i]);
    std::stringstream text;
    text << in.rdbuf();
    const std::string problem = text.str();
    auto result = nlohmann::json::parse(pb_opt_solve(kind, problem.data(), problem.size()));
    result.erase("solve_time");
    out << result.dump() << "\n";
    if (result.contains("error")) code = 1;
  }
  return code;
}
