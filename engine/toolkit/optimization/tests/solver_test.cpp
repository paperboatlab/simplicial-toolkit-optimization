// The public workspace API: solve, update the same pattern, warm start, and read a file.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <nlohmann/json.hpp>

#include "paperboat/toolkit/descriptor.hpp"
#include "paperboat/toolkit/optimization.hpp"

namespace opt = paperboat::toolkit::optimization;
namespace tk = paperboat::toolkit;

namespace {

opt::Problem qp() {
  opt::Problem p;
  p.P = {{2.0, 0.0}, {0.0, 2.0}};
  p.q = {-2.0, -1.0};
  p.A = {{1.0, 1.0}};
  p.l = {1.0};
  p.u = {1.0};
  p.variables = 2;
  p.constraints = 1;
  return p;
}

}  // namespace

TEST_CASE("a QP solves, and the workspace updates the same pattern") {
  opt::Workspace workspace;
  auto result = workspace.solve(qp());
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  CHECK(std::abs(result.x[0] - 0.75) < 1e-4);
  CHECK(std::abs(result.x[1] - 0.25) < 1e-4);
  CHECK(result.iterations > 0.0);
  CHECK(result.solve_time >= 0.0);

  // Same dimensions and sparsity: update q, warm start from the last x.
  opt::Problem next = qp();
  next.q = {-4.0, -2.0};
  auto again = workspace.solve(next);
  CHECK(again.status.find("solved") != std::string::npos);
  REQUIRE(again.x.size() == 2);
  CHECK(std::abs(again.x[0] - 1.0) < 1e-4);
  CHECK(std::abs(again.x[1]) < 1e-4);
}

TEST_CASE("the workspace reads a JSON problem file") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_test.qp.json";
  {
    std::ofstream out(path);
    out << R"({"P": [[2, 0], [0, 2]], "q": [-2, -1], "A": [[1, 1]], "l": [1], "u": [1]})";
  }
  opt::Workspace workspace;
  const auto result = workspace.solve(path.string(), true);
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  std::filesystem::remove(path);
}

TEST_CASE("the package registers Step blocks") {
  tk::Registry registry = tk::builtins();
  opt::register_optimization(registry);
  const auto catalog = tk::load_descriptor(R"(
domain = "opt"
import = ["optimization"]
[graph]
nodes = []
edges = []
)", registry);
  const auto message = nlohmann::json::parse(tk::catalog_message(catalog));
  const auto qp = std::ranges::find_if(message.at("blocks"), [](const nlohmann::json& b) {
    return b.value("type", "") == "qp";
  });
  REQUIRE(qp != message.at("blocks").end());
  CHECK(qp->at("flows") == nlohmann::json{"step"});
  CHECK(qp->at("inputs").at(0).at("type") == "step");
  CHECK(qp->at("outputs").at(0).at("type") == "step");
}

TEST_CASE("an NLP problem reads from JSON") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_test.nlp.json";
  {
    std::ofstream out(path);
    out << R"({
      "variables": [
        {"name": "x", "initial": 0, "lower": -5, "upper": 5},
        {"name": "y", "initial": 0, "lower": -5, "upper": 5}
      ],
      "objective": "x^2 + y^2",
      "constraints": [{"expression": "x + y - 1", "lower": 0, "upper": 0}]
    })";
  }
  const auto problem = opt::read_nlp_problem(path.string());
  REQUIRE(problem.variables.size() == 2);
  CHECK(problem.variables[0].name == "x");
  CHECK(problem.objective == "x^2 + y^2");
  REQUIRE(problem.constraints.size() == 1);
  CHECK(problem.constraints[0].lower == 0.0);
  CHECK(problem.constraints[0].upper == 0.0);
  std::filesystem::remove(path);
}

TEST_CASE("the NLP workspace solves with NLopt, in every build") {
  opt::NlpProblem problem;
  problem.variables = {{.name = "x", .initial = 0.0, .lower = -5.0, .upper = 5.0},
                       {.name = "y", .initial = 0.0, .lower = -5.0, .upper = 5.0}};
  problem.objective = "x^2 + y^2";
  problem.constraints = {{.expression = "x + y - 1", .lower = 0.0, .upper = 0.0}};

  CHECK(opt::has_nlp());
  opt::NlpWorkspace workspace;
  const auto result = workspace.solve(problem);
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  CHECK(std::abs(result.x[0] - 0.5) < 1e-4);
  CHECK(std::abs(result.x[1] - 0.5) < 1e-4);
}

TEST_CASE("fmincon fields read into an OSQP QP") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_fmincon.qp.json";
  {
    std::ofstream out(path);
    out << R"({"H": [[2, 0], [0, 2]], "f": [-2, -1],
               "Aeq": [[1, 1]], "beq": [1],
               "lb": [0, 0], "ub": [1, 1],
               "options": {"display": "off"}})";
  }
  opt::Workspace workspace;
  const auto result = workspace.solve(path.string(), true);
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  CHECK(std::abs(result.x[0] - 0.75) < 1e-4);
  CHECK(std::abs(result.x[1] - 0.25) < 1e-4);
  std::filesystem::remove(path);
}

TEST_CASE("fmincon fields read into an LP") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_fmincon.lp.json";
  {
    std::ofstream out(path);
    out << R"({"f": [-3, -2], "A": [[2, 1], [1, 2], [1, 1]], "b": [8, 8, 5], "lb": [0, 0],
               "options": {"display": "off"}})";
  }
  const opt::Problem problem = opt::read_problem(path.string(), false);
  REQUIRE(problem.variables == 2);
  REQUIRE(problem.constraints == 5);  // three inequalities + two bound rows
  const auto result = opt::solve(problem);
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  CHECK(std::abs(result.x[0] - 3.0) < 1e-4);
  CHECK(std::abs(result.x[1] - 2.0) < 1e-4);
  CHECK(std::abs(result.objective + 13.0) < 1e-4);
  std::filesystem::remove(path);
}

TEST_CASE("fmincon fields read into an NLP, with x(1) translated") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_fmincon.nlp.json";
  {
    std::ofstream out(path);
    out << R"({
      "fun": "(x(1) - 1)^2 + (x(2) - 2)^2",
      "x0": [0.5, 1.5],
      "Aeq": [[1, 1]], "beq": [2],
      "lb": [0, 0], "ub": [2, 2],
      "nonlcon": { "c": ["x(1)^2 + x(2)^2 - 2"] },
      "options": { "tol": 1e-8, "max_iter": 400, "display": "off" }
    })";
  }
  const opt::NlpProblem problem = opt::read_nlp_problem(path.string());
  REQUIRE(problem.variables.size() == 2);
  CHECK(problem.variables[0].name == "x1");
  CHECK(problem.objective == "(x1 - 1)^2 + (x2 - 2)^2");
  REQUIRE(problem.constraints.size() == 2);  // Aeq x = beq, then c(x) <= 0
  CHECK(problem.constraints[0].lower == 0.0);
  CHECK(problem.constraints[0].upper == 0.0);
  CHECK(problem.constraints[1].upper == 0.0);
  CHECK(problem.tol == 1e-8);
  CHECK(problem.max_iter == 400);
  CHECK(problem.display == "off");

  opt::NlpWorkspace workspace;
  const auto result = workspace.solve(problem);
  CHECK(result.status.find("solved") != std::string::npos);
  REQUIRE(result.x.size() == 2);
  CHECK(std::abs(result.x[0] - 1.0) < 1e-4);
  CHECK(std::abs(result.x[1] - 1.0) < 1e-4);
  // the line x1 + x2 = 2 only touches the disc x1^2 + x2^2 <= 2, at (1, 1): no interior, so a solver comes to it
  // at about sqrt(tol) and the objective (slope 2 there) is off by a little over 1e-4 (Ipopt from inside)
  CHECK(std::abs(result.objective - 1.0) < 1e-3);
  std::filesystem::remove(path);
}

TEST_CASE("fmincon x(1) translation leaves max(...) alone") {
  const auto path = std::filesystem::temp_directory_path() / "paperboat_optimization_fmincon.names.json";
  {
    std::ofstream out(path);
    out << R"json({"fun": "max(x(1), 0) + x(2)", "x0": [0, 0]})json";
  }
  const opt::NlpProblem problem = opt::read_nlp_problem(path.string());
  CHECK(problem.objective == "max(x1, 0) + x2");
  std::filesystem::remove(path);
}

// NLopt (#19) on the problems CI also gives optimization.wasm (tests/problems), against what is known of each and,
// where the toolkit has Ipopt (natively, where it is installed), against Ipopt's answer where both converge.
namespace {

struct Known {
  const char* file;
  std::vector<double> x;  // empty: no optimum (infeasible)
  double objective;
};

const std::vector<Known>& known() {
  static const std::vector<Known> k = {
      // Ipopt's own example (HS071)
      {"hs071.nlp.json", {1.0, 4.742999643, 3.821149978, 1.379408293}, 17.014017145},
      // Rosenbrock on the unit circle (MATLAB's fmincon example, with an equality)
      {"rosenbrock-circle.nlp.json", {0.7864151542, 0.6176983125}, 0.04567480871},
      // the same inside the unit disc, derivative free (COBYLA)
      {"rosenbrock-cobyla.nlp.json", {0.7864151542, 0.6176983125}, 0.04567480871},
      // MATLAB's fmincon example with nonlinear inequalities
      {"exp-constrained.nlp.json", {-9.547405025, 1.047405025}, 0.02355037962},
      // linear inequalities and bounds: the optimum on x1 + 2 x2 <= 2 and x2 >= 0
      {"linear-bounds.nlp.json", {2.0, 0.0}, 2.0},
      {"infeasible.nlp.json", {}, 0.0},
  };
  return k;
}

std::string problem_path(const char* file) { return std::string(PAPERBOAT_OPTIMIZATION_PROBLEMS) + "/" + file; }

}  // namespace

TEST_CASE("NLopt solves the fixture problems to their known optimum") {
  for (const auto& k : known()) {
    INFO(k.file);
    opt::NlpWorkspace workspace({.eps_abs = 1e-7, .max_iter = 500, .display = "off"});
    const auto result = workspace.solve(opt::read_nlp_problem(problem_path(k.file)));
    INFO(result.status);
    if (k.x.empty()) {
      CHECK(result.status == "infeasible");
      continue;
    }
    CHECK(result.status.find("solved") == 0);
    REQUIRE(result.x.size() == k.x.size());
    for (std::size_t i = 0; i < k.x.size(); ++i) CHECK(std::abs(result.x[i] - k.x[i]) < 1e-4);
    CHECK(std::abs(result.objective - k.objective) < 1e-5 * (1.0 + std::abs(k.objective)));
  }
}

TEST_CASE("NLopt and Ipopt agree where both converge") {
  if (!opt::has_ipopt()) SKIP("built without Ipopt");
  for (const auto& k : known()) {
    INFO(k.file);
    opt::NlpWorkspace workspace({.eps_abs = 1e-7, .max_iter = 500, .display = "off"});
    opt::NlpProblem problem = opt::read_nlp_problem(problem_path(k.file));
    const auto nlopt = workspace.solve(problem);
    problem.algorithm = "ipopt";
    const auto ipopt = workspace.solve(problem);
    INFO(nlopt.status << " / " << ipopt.status);
    if (k.x.empty()) {
      CHECK(nlopt.status == "infeasible");
      CHECK(ipopt.status == "infeasible");
      continue;
    }
    REQUIRE(ipopt.status.find("solved") == 0);
    REQUIRE(nlopt.status.find("solved") == 0);
    for (std::size_t i = 0; i < k.x.size(); ++i) CHECK(std::abs(nlopt.x[i] - ipopt.x[i]) < 1e-4);
    CHECK(std::abs(nlopt.objective - ipopt.objective) < 1e-5 * (1.0 + std::abs(ipopt.objective)));
  }
}

TEST_CASE("the NLP's algorithm: SLSQP unless named, NLopt's names, Ipopt only where it is built") {
  opt::NlpProblem problem;
  problem.variables = {{.name = "x", .initial = 0.0, .lower = -5.0, .upper = 5.0},
                       {.name = "y", .initial = 0.0, .lower = -5.0, .upper = 5.0}};
  problem.objective = "(x - 1)^2 + (y + 2)^2";
  opt::NlpWorkspace workspace({.display = "off"});
  for (const char* name : {"", "slsqp", "LD_SLSQP", "mma", "ccsaq", "cobyla", "bobyqa", "lbfgs"}) {
    INFO(name);
    problem.algorithm = name;
    const auto result = workspace.solve(problem);
    CHECK(result.status.find("solved") == 0);
    CHECK(std::abs(result.x[0] - 1.0) < 1e-3);
    CHECK(std::abs(result.x[1] + 2.0) < 1e-3);
  }
  problem.algorithm = "newton-raphson";
  CHECK_THROWS_WITH(workspace.solve(problem), Catch::Matchers::ContainsSubstring("isn't one of NLopt's"));
  // an algorithm without constraints, given one
  problem.algorithm = "lbfgs";
  problem.constraints = {{.expression = "x + y", .lower = 0.0, .upper = 0.0}};
  CHECK_THROWS_WITH(workspace.solve(problem), Catch::Matchers::ContainsSubstring("doesn't take equality constraints"));
  problem.algorithm = "ipopt";
  if (opt::has_ipopt())
    CHECK(workspace.solve(problem).status.find("solved") == 0);
  else
    CHECK_THROWS_WITH(workspace.solve(problem), Catch::Matchers::ContainsSubstring("needs a native build with Ipopt"));
}

TEST_CASE("an NLP's algorithm is read from its options") {
  const auto problem = opt::parse_nlp_problem(R"({"fun": "x(1)^2", "x0": [1], "options": {"algorithm": "cobyla"}})");
  CHECK(problem.algorithm == "cobyla");
  CHECK_THROWS_WITH(opt::parse_nlp_problem(R"({"fun": "x(1)^2", "x0": [1], "options": {"algorithm": 3}})", "p.json"),
                    Catch::Matchers::ContainsSubstring("p.json: \"algorithm\" must be a name"));
}
