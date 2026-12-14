// The nlp block: a nonlinear program from a JSON file, solved by NLopt (SLSQP unless the file's "algorithm" names
// another; "ipopt" natively where it is installed). A Step block: the path arrives at `in`, one solve, the path leaves
// by `out`.

#include <memory>
#include <string>

#include "paperboat/toolkit/block.hpp"
#include "paperboat/toolkit/optimization.hpp"

namespace paperboat::toolkit::optimization {
namespace {

class SolveNlpStep final : public Step {
 public:
  SolveNlpStep(const Values& p, const Config& c)
      : file_(c.contains("file") ? c.at("file") : std::string{}),
        options_{.eps_abs = get_or(p, "tol", 1e-7),
                 .max_iter = static_cast<int>(get_or(p, "max_iter", 500.0))},
        workspace_(options_) {}

  void enter(const Context&, const Values&) override {
    result_ = workspace_.solve(read_nlp_problem(file_));
    ticks_ = 0;
  }

  // the clock step it solved in, then out, as qp and lp (solve_shared.hpp): its solution is on the board first
  std::string tick(const Context&, const Values&) override { return ++ticks_ > 1 ? "out" : ""; }

  Values outputs() const override {
    return {{"x", result_.x},
            {"objective", result_.objective},
            {"iterations", result_.iterations},
            {"status", result_.status}};
  }

 private:
  std::string file_;
  Options options_;
  NlpWorkspace workspace_;
  int ticks_ = 0;  // ticks since it solved
  Result result_;
};

Template nlp_program() {
  Template t;
  t.name = "optimization/nlp";
  t.def.type = "nlp";
  t.def.label = "Solve NLP";
  t.def.kind = Kind::Function;
  t.def.inputs = {{"in", "step"}};
  t.def.outputs = {{"out", "step"}, numbers_port("x"), PortDef{.id = "objective"},
                   PortDef{.id = "iterations"}, PortDef{.id = "status", .type = "text"}};
  t.def.params = {{.id = "file", .type = "file"},
                  {.id = "tol", .default_value = 1e-7, .type = "number"},
                  {.id = "max_iter", .default_value = 500.0, .type = "number"}};
  t.def.description = "Solves min f(x) with g_l <= g(x) <= g_u from a JSON file (NLopt, SLSQP by default).";
  t.def.view = {.compact = false, .value = "{file}"};
  t.def.flows = {"step"};
  t.make_step = [](const Values& p, const Config& c) { return std::make_unique<SolveNlpStep>(p, c); };
  return t;
}

}  // namespace

void add_nlp(Registry& registry) { registry.add(nlp_program()); }

}  // namespace paperboat::toolkit::optimization
