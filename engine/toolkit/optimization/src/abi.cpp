// optimization.wasm's C ABI (paperboat#260): the toolkit's QP, LP and NLP solves, for JulixOptim.jl and any other
// host that runs the module in Wasmtime. The same code as the native toolkit (src/solver.cpp, OSQP; src/nlp.cpp,
// NLopt), built with the engine's WebAssembly flags in paperboat's build image (wasm/build.sh), and natively for the
// tests that compare the two (tests/abi_main.cpp).
//
//   ptr = pb_opt_alloc(n)                      memory for n bytes of problem JSON, written by the host
//   out = pb_opt_solve(kind, ptr, n)           kind 0 = LP, 1 = QP, 2 = NLP (#19); returns the result JSON,
//                                              NUL-terminated
//   pb_opt_result_size()                       its length in bytes
//   pb_opt_free(ptr)                           the problem's memory, which the host frees after every solve, an
//                                              error's too (the result stays until the next solve)
//   pb_opt_abi()                               2: this ABI (1 had LP and QP only; 2 adds kind 2, NLP)
//
// The problem is the toolkit's fmincon-shaped JSON (docs/problems.rst), plus optional "x0" (a warm start) and in
// "options": "eps_abs", "eps_rel", "max_iter", "polish" and "display" ("off" unless given). An NLP is the nlp block's
// file, solved with the block's defaults (tol 1e-7, max_iter 500) unless its "options" say otherwise. The result is
// { "status", "x", "objective", "iterations", "solve_time" }, or { "error": "..." } for a problem that doesn't fit.
// One solve at a time, each with a fresh workspace.

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "paperboat/toolkit/optimization.hpp"

namespace opt = paperboat::toolkit::optimization;

#if defined(__wasm__)
#define PB_EXPORT(name) __attribute__((export_name(name)))
#else
#define PB_EXPORT(name)
#endif

namespace {

std::string g_result;

std::string solve_nlp(const std::string& text) {
  opt::NlpProblem problem = opt::parse_nlp_problem(text);
  if (problem.display.empty()) problem.display = "off";
  // the nlp block's defaults (src/optimization/nlp/nlp.cpp): the same file, the same answer
  opt::NlpWorkspace workspace({.eps_abs = 1e-7, .max_iter = 500, .display = "off"});
  const opt::Result r = workspace.solve(problem);
  return nlohmann::json{{"status", r.status}, {"x", r.x}, {"objective", r.objective}, {"iterations", r.iterations},
                        {"solve_time", r.solve_time}}
      .dump();
}

std::string solve(int kind, const std::string& text) {
  if (kind == 2) return solve_nlp(text);
  const nlohmann::json doc = nlohmann::json::parse(text);
  opt::Problem problem = opt::parse_problem(text, kind == 1);
  opt::Options options;
  options.display = "off";
  if (doc.contains("options") && doc["options"].is_object()) {
    const auto& o = doc["options"];
    if (o.contains("eps_abs")) options.eps_abs = o["eps_abs"].get<double>();
    if (o.contains("eps_rel")) options.eps_rel = o["eps_rel"].get<double>();
    if (o.contains("max_iter")) options.max_iter = o["max_iter"].get<int>();
    if (o.contains("polish")) options.polish = o["polish"].get<bool>();
    if (o.contains("display")) options.display = o["display"].get<std::string>();
  }
  if (problem.display.empty()) problem.display = options.display;
  const opt::Vector x0 = doc.contains("x0") ? doc["x0"].get<opt::Vector>() : opt::Vector{};
  const opt::Result r = opt::solve(problem, options, x0);
  return nlohmann::json{{"status", r.status}, {"x", r.x}, {"objective", r.objective}, {"iterations", r.iterations},
                        {"solve_time", r.solve_time}}
      .dump();
}

}  // namespace

extern "C" {

PB_EXPORT("pb_opt_abi") int pb_opt_abi() { return 2; }

PB_EXPORT("pb_opt_alloc") char* pb_opt_alloc(std::size_t size) {
  return static_cast<char*>(std::malloc(size ? size : 1));
}

PB_EXPORT("pb_opt_free") void pb_opt_free(char* ptr) { std::free(ptr); }

PB_EXPORT("pb_opt_solve") const char* pb_opt_solve(int kind, const char* problem, std::size_t size) {
  try {
    if (kind < 0 || kind > 2) throw std::runtime_error("kind is 0 (LP), 1 (QP) or 2 (NLP), not " + std::to_string(kind));
    g_result = solve(kind, std::string(problem, size));
  } catch (const std::exception& err) {
    g_result = nlohmann::json{{"error", err.what()}}.dump();
  }
  return g_result.c_str();
}

PB_EXPORT("pb_opt_result_size") std::size_t pb_opt_result_size() { return g_result.size(); }

}  // extern "C"
