// The nonlinear program: JSON reading, NLopt (#19) and, natively where it is installed, Ipopt.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "paperboat/toolkit/expression.hpp"
#include "paperboat/toolkit/optimization.hpp"

#ifdef PAPERBOAT_HAS_IPOPT
#include <IpIpoptApplication.hpp>
#include <IpSolveStatistics.hpp>
#include <IpTNLP.hpp>
#endif

#include <nlopt.h>

namespace paperboat::toolkit::optimization {
namespace {

constexpr double kInf = 1e20;

double number_or(const nlohmann::json& doc, const char* key, double fallback) {
  if (!doc.contains(key) || doc[key].is_null()) return fallback;
  if (!doc[key].is_number()) throw std::runtime_error(std::string("\"") + key + "\" must be a number");
  return doc[key].get<double>();
}

std::string string_of(const nlohmann::json& doc, const char* key, const std::string& at) {
  if (!doc.contains(key) || !doc[key].is_string() || doc[key].get<std::string>().empty())
    throw std::runtime_error(at + ": needs a non-empty \"" + key + "\"");
  return doc[key].get<std::string>();
}

}  // namespace

namespace {

std::string number_text(double value) {
  std::ostringstream out;
  out << std::setprecision(17) << value;
  return out.str();
}

/// fmincon writes x(1); the expression language uses x1. Accept x(k) and x[k] too.
std::string translate_x(std::string text, std::size_t count, const std::string& at) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size();) {
    const bool standalone = i == 0 || !(std::isalnum(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == '_');
    if (standalone && (text[i] == 'x' || text[i] == 'X') && i + 1 < text.size()) {
      std::size_t j = i + 1;
      while (j < text.size() && std::isspace(static_cast<unsigned char>(text[j]))) ++j;
      const char open = j < text.size() ? text[j] : '\0';
      if (open == '(' || open == '[') {
        const char close = open == '(' ? ')' : ']';
        std::size_t k = j + 1;
        while (k < text.size() && std::isspace(static_cast<unsigned char>(text[k]))) ++k;
        const std::size_t first = k;
        while (k < text.size() && std::isdigit(static_cast<unsigned char>(text[k]))) ++k;
        if (k > first) {
          const std::size_t index = static_cast<std::size_t>(std::stoul(text.substr(first, k - first)));
          const std::size_t after = k;
          while (k < text.size() && std::isspace(static_cast<unsigned char>(text[k]))) ++k;
          if (k < text.size() && text[k] == close) {
            if (index < 1 || index > count)
              throw std::runtime_error(at + ": x(" + std::to_string(index) + ") is out of range 1.." + std::to_string(count));
            out += "x" + std::to_string(index);
            i = k + 1;
            continue;
          }
          k = after;
        }
      }
    }
    out += text[i++];
  }
  return out;
}

std::string linear_expression(const Vector& row, double rhs) {
  std::string out;
  bool first = true;
  for (std::size_t j = 0; j < row.size(); ++j) {
    const double a = row[j];
    if (a == 0.0) continue;
    out += first ? (a < 0 ? "-" : "") : (a < 0 ? " - " : " + ");
    const double magnitude = std::abs(a);
    if (magnitude != 1.0) out += number_text(magnitude) + "*";
    out += "x" + std::to_string(j + 1);
    first = false;
  }
  if (first) out = "0";
  if (rhs != 0.0) out += (rhs < 0 ? " + " : " - ") + number_text(std::abs(rhs));
  return out;
}

Vector bound_of(const nlohmann::json& doc, const char* key, std::size_t count, double missing, const std::string& at) {
  if (!doc.contains(key) || doc[key].is_null()) return Vector(count, missing);
  if (!doc[key].is_array()) throw std::runtime_error(at + ": \"" + key + "\" must be an array");
  Vector out;
  for (const auto& item : doc[key]) {
    if (item.is_null()) out.push_back(missing);
    else if (item.is_number()) out.push_back(item.get<double>());
    else throw std::runtime_error(at + ": \"" + key + "\" must hold numbers or null");
  }
  if (out.size() != count)
    throw std::runtime_error(at + ": \"" + key + "\" needs " + std::to_string(count) + " numbers");
  return out;
}

void append_expressions(std::vector<NlpConstraint>& out, const nlohmann::json& value, double lower, double upper,
                        std::size_t count, const std::string& at, const char* key) {
  auto add = [&](const nlohmann::json& item) {
    if (!item.is_string() || item.get<std::string>().empty())
      throw std::runtime_error(at + ": every \"" + key + "\" entry must be a non-empty expression");
    out.push_back({.expression = translate_x(item.get<std::string>(), count, at), .lower = lower, .upper = upper});
  };
  if (value.is_string() || value.is_number()) { add(value); return; }
  if (!value.is_array()) throw std::runtime_error(at + ": \"" + key + "\" must be an expression or an array of them");
  for (const auto& item : value) add(item);
}

}  // namespace

NlpProblem read_nlp_problem(const std::string& file) {
  if (file.empty()) throw std::runtime_error("needs a file: a JSON fmincon problem or an NLP with variables");
  std::ifstream in(file);
  if (!in) throw std::runtime_error("cannot open " + file);
  std::stringstream text;
  text << in.rdbuf();
  return parse_nlp_problem(text.str(), file);
}

NlpProblem parse_nlp_problem(const std::string& text, const std::string& file) {
  nlohmann::json doc;
  try {
    doc = nlohmann::json::parse(text);
  } catch (const nlohmann::json::exception& err) {
    throw std::runtime_error(file + ": " + err.what());
  }
  if (!doc.is_object()) throw std::runtime_error(file + ": the problem must be a JSON object");

  NlpProblem problem;
  if (doc.contains("variables")) {
    // The control toolkit's named-variable form.
    if (!doc["variables"].is_array() || doc["variables"].empty())
      throw std::runtime_error(file + ": needs \"variables\" (a non-empty array)");
    for (const auto& v : doc["variables"]) {
      if (!v.is_object()) throw std::runtime_error(file + ": every variable must be an object");
      NlpVariable variable;
      variable.name = string_of(v, "name", file + ": variable");
      variable.initial = number_or(v, "initial", 0.0);
      variable.lower = number_or(v, "lower", -kInf);
      variable.upper = number_or(v, "upper", kInf);
      if (variable.lower > variable.upper)
        throw std::runtime_error(file + ": variable \"" + variable.name + "\" has lower > upper");
      problem.variables.push_back(std::move(variable));
    }
    problem.objective = string_of(doc, "objective", file);
    if (doc.contains("constraints")) {
      if (!doc["constraints"].is_array()) throw std::runtime_error(file + ": \"constraints\" must be an array");
      for (const auto& c : doc["constraints"]) {
        if (!c.is_object()) throw std::runtime_error(file + ": every constraint must be an object");
        NlpConstraint constraint;
        constraint.expression = string_of(c, "expression", file + ": constraint");
        constraint.lower = number_or(c, "lower", -kInf);
        constraint.upper = number_or(c, "upper", kInf);
        if (constraint.lower > constraint.upper)
          throw std::runtime_error(file + ": a constraint has lower > upper");
        problem.constraints.push_back(std::move(constraint));
      }
    }
  } else {
    // fmincon(fun, x0, A, b, Aeq, beq, lb, ub, nonlcon, options)
    if (!doc.contains("x0") || !doc["x0"].is_array() || doc["x0"].empty())
      throw std::runtime_error(file + ": fmincon needs \"x0\" (the starting point)");
    const Vector x0 = doc["x0"].get<Vector>();
    const std::size_t count = x0.size();
    const Vector lb = bound_of(doc, "lb", count, -kInf, file);
    const Vector ub = bound_of(doc, "ub", count, kInf, file);
    for (std::size_t i = 0; i < count; ++i) {
      if (lb[i] > ub[i])
        throw std::runtime_error(file + ": x(" + std::to_string(i + 1) + ") has lb > ub");
      problem.variables.push_back({.name = "x" + std::to_string(i + 1), .initial = x0[i], .lower = lb[i], .upper = ub[i]});
    }

    const std::string objective = doc.contains("fun") ? string_of(doc, "fun", file) : string_of(doc, "objective", file);
    problem.objective = translate_x(objective, count, file);

    const auto rows = [&](const char* key) {
      if (!doc.contains(key) || doc[key].is_null()) return Matrix{};
      if (!doc[key].is_array()) throw std::runtime_error(file + ": \"" + key + "\" must be an array of rows");
      Matrix out = doc[key].get<Matrix>();
      for (const auto& row : out)
        if (row.size() != count)
          throw std::runtime_error(file + ": every row of \"" + key + "\" needs " + std::to_string(count) + " numbers");
      return out;
    };
    const auto values = [&](const char* key, std::size_t expected) {
      Vector out = bound_of(doc, key, expected, 0.0, file);
      return out;
    };

    const Matrix A = rows("A");
    if (!A.empty()) {
      if (!doc.contains("b")) throw std::runtime_error(file + ": fmincon \"A\" needs \"b\"");
      const Vector b = values("b", A.size());
      for (std::size_t i = 0; i < A.size(); ++i)
        problem.constraints.push_back({.expression = linear_expression(A[i], b[i]), .lower = -kInf, .upper = 0.0});
    }
    const Matrix Aeq = rows("Aeq");
    if (!Aeq.empty()) {
      if (!doc.contains("beq")) throw std::runtime_error(file + ": fmincon \"Aeq\" needs \"beq\"");
      const Vector beq = values("beq", Aeq.size());
      for (std::size_t i = 0; i < Aeq.size(); ++i)
        problem.constraints.push_back({.expression = linear_expression(Aeq[i], beq[i]), .lower = 0.0, .upper = 0.0});
    }
    if (doc.contains("nonlcon") && !doc["nonlcon"].is_null()) {
      const auto& nonlcon = doc["nonlcon"];
      if (!nonlcon.is_object()) throw std::runtime_error(file + ": \"nonlcon\" must be an object with \"c\" and/or \"ceq\"");
      if (nonlcon.contains("c") && !nonlcon["c"].is_null())
        append_expressions(problem.constraints, nonlcon["c"], -kInf, 0.0, count, file, "c");
      if (nonlcon.contains("ceq") && !nonlcon["ceq"].is_null())
        append_expressions(problem.constraints, nonlcon["ceq"], 0.0, 0.0, count, file, "ceq");
    }
    if (doc.contains("options") && doc["options"].is_object()) {
      const auto& options = doc["options"];
      problem.tol = number_or(options, "tol", 0.0);
      problem.max_iter = static_cast<int>(number_or(options, "max_iter", 0.0));
      if (options.contains("display") && options["display"].is_string())
        problem.display = options["display"].get<std::string>();
    }
  }
  // the solver, in either form
  if (doc.contains("options") && doc["options"].is_object() && doc["options"].contains("algorithm")) {
    const auto& algorithm = doc["options"]["algorithm"];
    if (!algorithm.is_string()) throw std::runtime_error(file + ": \"algorithm\" must be a name (\"slsqp\", \"cobyla\", ...)");
    problem.algorithm = algorithm.get<std::string>();
  }

  // Compile the expressions once here so a bad name/operator fails at the file, not mid-solve.
  std::vector<std::string> names;
  names.reserve(problem.variables.size());
  for (const auto& v : problem.variables) names.push_back(v.name);
  try {
    Expression objective(problem.objective, names);
    (void)objective;
    for (const auto& c : problem.constraints) {
      Expression constraint(c.expression, names);
      (void)constraint;
    }
  } catch (const ExpressionError& err) {
    throw std::runtime_error(file + ": " + err.what());
  }
  return problem;
}

bool has_nlp() { return true; }

bool has_ipopt() {
#ifdef PAPERBOAT_HAS_IPOPT
  return true;
#else
  return false;
#endif
}

namespace {

std::string lowercase(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

/// The summary line of `display = "final"` (and "iter"), as the solvers' blocks print it.
void print_summary(const Result& result) {
  std::cout << "optimization/nlp: " << result.status << " · objective " << result.objective << " · "
            << result.iterations << " iterations · x = [";
  for (std::size_t i = 0; i < result.x.size(); ++i) std::cout << (i ? ", " : "") << result.x[i];
  std::cout << "]\n";
}

}  // namespace

#ifdef PAPERBOAT_HAS_IPOPT

namespace {

class NlpTNLP final : public Ipopt::TNLP {
 public:
  NlpTNLP(const NlpProblem& problem, std::vector<Expression> constraints, Vector x0)
      : problem_(problem), constraints_(std::move(constraints)), x0_(std::move(x0)) {
    names_.reserve(problem_.variables.size());
    for (const auto& v : problem_.variables) names_.push_back(v.name);
    objective_expr_ = std::make_unique<Expression>(problem_.objective, names_);
  }

  bool get_nlp_info(Ipopt::Index& n, Ipopt::Index& m, Ipopt::Index& nnz_jac_g, Ipopt::Index& nnz_h_lag,
                    IndexStyleEnum& index_style) override {
    n = static_cast<Ipopt::Index>(problem_.variables.size());
    m = static_cast<Ipopt::Index>(constraints_.size());
    nnz_jac_g = m * n;
    nnz_h_lag = 0;  // limited-memory Hessian
    index_style = C_STYLE;
    return true;
  }

  bool get_bounds_info(Ipopt::Index n, Ipopt::Number* x_l, Ipopt::Number* x_u, Ipopt::Index m,
                       Ipopt::Number* g_l, Ipopt::Number* g_u) override {
    for (Ipopt::Index i = 0; i < n; ++i) {
      x_l[i] = problem_.variables[static_cast<std::size_t>(i)].lower;
      x_u[i] = problem_.variables[static_cast<std::size_t>(i)].upper;
    }
    for (Ipopt::Index i = 0; i < m; ++i) {
      g_l[i] = problem_.constraints[static_cast<std::size_t>(i)].lower;
      g_u[i] = problem_.constraints[static_cast<std::size_t>(i)].upper;
    }
    return true;
  }

  bool get_starting_point(Ipopt::Index n, bool init_x, Ipopt::Number* x, bool init_z, Ipopt::Number* /*z_L*/,
                          Ipopt::Number* /*z_U*/, Ipopt::Index /*m*/, bool init_lambda,
                          Ipopt::Number* /*lambda*/) override {
    if (!init_x) return false;
    for (Ipopt::Index i = 0; i < n; ++i) {
      const std::size_t at = static_cast<std::size_t>(i);
      x[i] = at < x0_.size() ? x0_[at] : problem_.variables[at].initial;
    }
    return !init_z && !init_lambda;
  }

  bool eval_f(Ipopt::Index n, const Ipopt::Number* x, bool /*new_x*/, Ipopt::Number& obj_value) override {
    obj_value = (*objective_expr_)(std::span<const double>(x, static_cast<std::size_t>(n)));
    return true;
  }

  bool eval_grad_f(Ipopt::Index n, const Ipopt::Number* x, bool /*new_x*/, Ipopt::Number* grad_f) override {
    for (Ipopt::Index i = 0; i < n; ++i) {
      const std::size_t at = static_cast<std::size_t>(i);
      const double h = 1e-6 * std::max(1.0, std::abs(x[at]));
      std::vector<double> plus(x, x + n), minus(x, x + n);
      plus[at] += h;
      minus[at] -= h;
      grad_f[at] = ((*objective_expr_)(plus) - (*objective_expr_)(minus)) / (2.0 * h);
    }
    return true;
  }

  bool eval_g(Ipopt::Index n, const Ipopt::Number* x, bool /*new_x*/, Ipopt::Index m,
              Ipopt::Number* g) override {
    for (Ipopt::Index i = 0; i < m; ++i)
      g[i] = constraints_[static_cast<std::size_t>(i)](std::span<const double>(x, static_cast<std::size_t>(n)));
    return true;
  }

  bool eval_jac_g(Ipopt::Index n, const Ipopt::Number* x, bool /*new_x*/, Ipopt::Index m, Ipopt::Index /*nele_jac*/,
                  Ipopt::Index* iRow, Ipopt::Index* jCol, Ipopt::Number* values) override {
    if (values == nullptr) {
      Ipopt::Index k = 0;
      for (Ipopt::Index i = 0; i < m; ++i)
        for (Ipopt::Index j = 0; j < n; ++j) {
          iRow[k] = i;
          jCol[k] = j;
          ++k;
        }
      return true;
    }
    for (Ipopt::Index i = 0; i < m; ++i) {
      const auto& expression = constraints_[static_cast<std::size_t>(i)];
      for (Ipopt::Index j = 0; j < n; ++j) {
        const std::size_t at = static_cast<std::size_t>(j);
        const double h = 1e-6 * std::max(1.0, std::abs(x[at]));
        std::vector<double> plus(x, x + n), minus(x, x + n);
        plus[at] += h;
        minus[at] -= h;
        values[static_cast<std::size_t>(i * n + j)] =
            (expression(plus) - expression(minus)) / (2.0 * h);
      }
    }
    return true;
  }

  bool eval_h(Ipopt::Index /*n*/, const Ipopt::Number* /*x*/, bool /*new_x*/, Ipopt::Number /*obj_factor*/,
              Ipopt::Index /*m*/, const Ipopt::Number* /*lambda*/, bool /*new_lambda*/, Ipopt::Index /*nele_hess*/,
              Ipopt::Index* /*iRow*/, Ipopt::Index* /*jCol*/, Ipopt::Number* /*values*/) override {
    return false;  // limited-memory
  }

  void finalize_solution(Ipopt::SolverReturn status, Ipopt::Index n, const Ipopt::Number* x,
                         const Ipopt::Number* /*z_L*/, const Ipopt::Number* /*z_U*/, Ipopt::Index /*m*/,
                         const Ipopt::Number* /*g*/, const Ipopt::Number* /*lambda*/, Ipopt::Number obj_value,
                         const Ipopt::IpoptData* /*ip_data*/, Ipopt::IpoptCalculatedQuantities* /*ip_cq*/) override {
    x_.assign(x, x + n);
    objective_value_ = obj_value;
    status_ = status;
  }

  const Vector& x() const { return x_; }
  double objective() const { return objective_value_; }
  Ipopt::SolverReturn status() const { return status_; }

 private:
  NlpProblem problem_;
  std::vector<Expression> constraints_;
  Vector x0_;
  std::vector<std::string> names_;
  std::unique_ptr<Expression> objective_expr_;
  Vector x_;
  double objective_value_ = 0.0;
  Ipopt::SolverReturn status_ = Ipopt::UNASSIGNED;
};

std::string status_of(Ipopt::ApplicationReturnStatus status) {
  switch (status) {
    case Ipopt::Solve_Succeeded: return "solved";
    case Ipopt::Solved_To_Acceptable_Level: return "solved (acceptable)";
    case Ipopt::Infeasible_Problem_Detected: return "infeasible";
    case Ipopt::Maximum_Iterations_Exceeded: return "max iter";
    case Ipopt::Restoration_Failed: return "restoration failed";
    case Ipopt::Invalid_Number_Detected: return "invalid number";
    default: return "ipopt status " + std::to_string(static_cast<int>(status));
  }
}

}  // namespace


namespace {

Result solve_ipopt(const NlpProblem& problem, const Vector& x0, double tol, int max_iter, const std::string& display) {
  std::vector<std::string> names;
  names.reserve(problem.variables.size());
  for (const auto& v : problem.variables) names.push_back(v.name);
  std::vector<Expression> constraints;
  constraints.reserve(problem.constraints.size());
  for (const auto& c : problem.constraints) constraints.emplace_back(c.expression, names);

  Ipopt::SmartPtr<NlpTNLP> nlp = new NlpTNLP(problem, std::move(constraints), x0);
  Ipopt::SmartPtr<Ipopt::IpoptApplication> app = IpoptApplicationFactory();
  app->Options()->SetNumericValue("tol", tol);
  app->Options()->SetIntegerValue("max_iter", max_iter);
  app->Options()->SetStringValue("hessian_approximation", "limited-memory");
  app->Options()->SetIntegerValue("print_level", display == "iter" || display == "iter-detailed" ? 5 : 0);
  app->Options()->SetStringValue("sb", "yes");
  if (app->Initialize() != Ipopt::Solve_Succeeded) throw std::runtime_error("Ipopt failed to initialize");

  const auto started = std::chrono::steady_clock::now();
  const Ipopt::ApplicationReturnStatus status = app->OptimizeTNLP(nlp);
  const auto finished = std::chrono::steady_clock::now();

  Result result;
  result.x = nlp->x();
  result.objective = nlp->objective();
  result.iterations = static_cast<double>(app->Statistics()->IterationCount());
  result.solve_time = std::chrono::duration<double>(finished - started).count();
  result.status = status_of(status);
  return result;
}

}  // namespace

#endif  // PAPERBOAT_HAS_IPOPT

namespace {

// NLopt (#19). Its algorithms by the names a problem file may give: NLopt's own ("LD_SLSQP"), without the prefix
// ("slsqp"), or these short names.
nlopt_algorithm algorithm_of(const std::string& given) {
  static const std::pair<const char*, nlopt_algorithm> kShort[] = {
      {"slsqp", NLOPT_LD_SLSQP},        {"mma", NLOPT_LD_MMA},
      {"ccsaq", NLOPT_LD_CCSAQ},        {"cobyla", NLOPT_LN_COBYLA},
      {"bobyqa", NLOPT_LN_BOBYQA},      {"newuoa", NLOPT_LN_NEWUOA_BOUND},
      {"praxis", NLOPT_LN_PRAXIS},      {"neldermead", NLOPT_LN_NELDERMEAD},
      {"nelder-mead", NLOPT_LN_NELDERMEAD}, {"sbplx", NLOPT_LN_SBPLX},
      {"lbfgs", NLOPT_LD_LBFGS},        {"tnewton", NLOPT_LD_TNEWTON_PRECOND_RESTART},
      {"isres", NLOPT_GN_ISRES},        {"direct", NLOPT_GN_DIRECT_L},
      {"crs2", NLOPT_GN_CRS2_LM},       {"esch", NLOPT_GN_ESCH}};
  const std::string name = lowercase(given);
  if (name.empty()) return NLOPT_LD_SLSQP;
  for (const auto& [short_name, algorithm] : kShort)
    if (name == short_name) return algorithm;
  std::string upper = given;
  for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  if (upper.rfind("NLOPT_", 0) == 0) upper.erase(0, 6);
  for (const char* prefix : {"", "LD_", "LN_", "GN_", "GD_"}) {
    const int found = static_cast<int>(nlopt_algorithm_from_string((prefix + upper).c_str()));
    if (found >= 0 && found < NLOPT_NUM_ALGORITHMS) return static_cast<nlopt_algorithm>(found);
  }
  throw std::runtime_error("\"algorithm\": \"" + given +
                           "\" isn't one of NLopt's (slsqp, mma, ccsaq, cobyla, bobyqa, ... or NLopt's name, LD_SLSQP), nor \"ipopt\"");
}

/// NLopt's bounds: the files' 1e20 is no bound.
double bound_for_nlopt(double value) {
  if (value <= -kInf) return -HUGE_VAL;
  if (value >= kInf) return HUGE_VAL;
  return value;
}

// One side of a constraint as NLopt has it: sign * (g(x) - offset), <= 0 (an inequality) or = 0 (an equality).
struct Side {
  const Expression* g;
  double offset;
  double sign;
};

struct Callbacks {
  const Expression* objective = nullptr;
  std::vector<Side> inequalities;
  std::vector<Side> equalities;
  std::vector<double> scratch;  // x, moved one coordinate at a time
  nlopt_opt opt = nullptr;
  int evaluations = 0;
  bool print = false;
  std::string error;
};

// The central difference the Ipopt path takes: step 1e-6 * max(1, |x_j|).
template <class F>
void gradient(F&& f, unsigned n, const double* x, std::vector<double>& scratch, double* out, std::size_t stride) {
  scratch.assign(x, x + n);
  for (unsigned j = 0; j < n; ++j) {
    const double h = 1e-6 * std::max(1.0, std::abs(x[j]));
    scratch[j] = x[j] + h;
    const double plus = f(scratch);
    scratch[j] = x[j] - h;
    const double minus = f(scratch);
    scratch[j] = x[j];
    out[static_cast<std::size_t>(j) * stride] = (plus - minus) / (2.0 * h);
  }
}

double nlopt_objective(unsigned n, const double* x, double* grad, void* data) {
  auto& cb = *static_cast<Callbacks*>(data);
  try {
    const auto f = [&](const std::vector<double>& at) { return (*cb.objective)(at); };
    const double value = (*cb.objective)(std::span<const double>(x, n));
    if (grad) gradient(f, n, x, cb.scratch, grad, 1);
    ++cb.evaluations;
    if (cb.print) {
      std::ostringstream line;
      line << std::setw(6) << cb.evaluations << "  " << std::setprecision(10) << value << "\n";
      std::cout << line.str();
    }
    return value;
  } catch (const std::exception& err) {
    cb.error = err.what();
    nlopt_force_stop(cb.opt);
    return HUGE_VAL;
  }
}

void nlopt_sides(const std::vector<Side>& sides, Callbacks& cb, unsigned m, double* result, unsigned n, const double* x,
                 double* grad) {
  try {
    for (unsigned i = 0; i < m; ++i) {
      const Side& side = sides[i];
      const auto f = [&](const std::vector<double>& at) { return side.sign * ((*side.g)(at) - side.offset); };
      result[i] = side.sign * ((*side.g)(std::span<const double>(x, n)) - side.offset);
      if (grad) gradient(f, n, x, cb.scratch, grad + static_cast<std::size_t>(i) * n, 1);
    }
  } catch (const std::exception& err) {
    cb.error = err.what();
    nlopt_force_stop(cb.opt);
  }
}

void nlopt_inequalities(unsigned m, double* result, unsigned n, const double* x, double* grad, void* data) {
  auto& cb = *static_cast<Callbacks*>(data);
  nlopt_sides(cb.inequalities, cb, m, result, n, x, grad);
}

void nlopt_equalities(unsigned m, double* result, unsigned n, const double* x, double* grad, void* data) {
  auto& cb = *static_cast<Callbacks*>(data);
  nlopt_sides(cb.equalities, cb, m, result, n, x, grad);
}

struct NloptHandle {
  nlopt_opt opt;
  ~NloptHandle() { nlopt_destroy(opt); }
};

Result solve_nlopt(const NlpProblem& problem, const Vector& x0, double tol, int max_iter, const std::string& display) {
  const nlopt_algorithm algorithm = algorithm_of(problem.algorithm);
  const unsigned n = static_cast<unsigned>(problem.variables.size());
  std::vector<std::string> names;
  names.reserve(n);
  for (const auto& v : problem.variables) names.push_back(v.name);
  const Expression objective(problem.objective, names);
  std::vector<Expression> constraints;
  constraints.reserve(problem.constraints.size());
  for (const auto& c : problem.constraints) constraints.emplace_back(c.expression, names);

  Callbacks cb;
  cb.objective = &objective;
  for (std::size_t i = 0; i < constraints.size(); ++i) {
    const NlpConstraint& c = problem.constraints[i];
    if (c.lower == c.upper) {
      cb.equalities.push_back({&constraints[i], c.lower, 1.0});
      continue;
    }
    if (c.upper < kInf) cb.inequalities.push_back({&constraints[i], c.upper, 1.0});
    if (c.lower > -kInf) cb.inequalities.push_back({&constraints[i], c.lower, -1.0});
  }

  NloptHandle handle{nlopt_create(algorithm, n)};
  if (!handle.opt) throw std::runtime_error("NLopt couldn't set up " + std::string(nlopt_algorithm_to_string(algorithm)));
  cb.opt = handle.opt;
  const std::string name = nlopt_algorithm_to_string(algorithm);
  Vector lower(n), upper(n), x(n);
  for (unsigned i = 0; i < n; ++i) {
    lower[i] = bound_for_nlopt(problem.variables[i].lower);
    upper[i] = bound_for_nlopt(problem.variables[i].upper);
    x[i] = std::clamp(i < x0.size() ? x0[i] : problem.variables[i].initial, lower[i], upper[i]);
  }
  nlopt_set_lower_bounds(handle.opt, lower.data());
  nlopt_set_upper_bounds(handle.opt, upper.data());
  nlopt_set_min_objective(handle.opt, nlopt_objective, &cb);
  const auto refuse = [&](const char* what, const char* choose) {
    throw std::runtime_error("NLopt's " + name + " doesn't take " + what + ": choose " + choose);
  };
  if (!cb.inequalities.empty()) {
    const Vector tolerances(cb.inequalities.size(), tol);
    if (nlopt_add_inequality_mconstraint(handle.opt, static_cast<unsigned>(cb.inequalities.size()), nlopt_inequalities,
                                         &cb, tolerances.data()) != NLOPT_SUCCESS)
      refuse("inequality constraints", "slsqp (the default), cobyla, mma, ccsaq or isres");
  }
  if (!cb.equalities.empty()) {
    const Vector tolerances(cb.equalities.size(), tol);
    if (nlopt_add_equality_mconstraint(handle.opt, static_cast<unsigned>(cb.equalities.size()), nlopt_equalities, &cb,
                                       tolerances.data()) != NLOPT_SUCCESS)
      refuse("equality constraints", "slsqp (the default), cobyla or isres");
  }
  nlopt_set_xtol_rel(handle.opt, tol);
  nlopt_set_ftol_rel(handle.opt, tol);
  nlopt_set_maxeval(handle.opt, max_iter);
  nlopt_srand(1);  // the stochastic algorithms (isres, crs2, esch): the same run every time, everywhere

  cb.print = display == "iter" || display == "iter-detailed";
  if (cb.print) std::cout << "optimization/nlp: NLopt " << name << "\n  eval  objective\n";
  double value = 0.0;
  const auto started = std::chrono::steady_clock::now();
  const nlopt_result code = nlopt_optimize(handle.opt, x.data(), &value);
  const auto finished = std::chrono::steady_clock::now();
  if (!cb.error.empty()) throw std::runtime_error(cb.error);

  // the largest constraint violation at the answer: NLopt keeps the bounds, not always the constraints
  double violation = 0.0;
  for (const Side& side : cb.inequalities)
    violation = std::max(violation, side.sign * ((*side.g)(x) - side.offset));
  for (const Side& side : cb.equalities) violation = std::max(violation, std::abs((*side.g)(x) - side.offset));
  const bool feasible = violation <= std::max(10.0 * tol, 1e-6);

  Result result;
  result.x = x;
  result.objective = value;
  result.iterations = static_cast<double>(cb.evaluations);
  result.solve_time = std::chrono::duration<double>(finished - started).count();
  switch (code) {
    case NLOPT_SUCCESS:
    case NLOPT_STOPVAL_REACHED:
    case NLOPT_FTOL_REACHED:
    case NLOPT_XTOL_REACHED: result.status = feasible ? "solved" : "infeasible"; break;
    case NLOPT_MAXEVAL_REACHED: result.status = "max iter"; break;
    case NLOPT_MAXTIME_REACHED: result.status = "max time"; break;
    case NLOPT_ROUNDOFF_LIMITED: result.status = feasible ? "solved (acceptable)" : "infeasible"; break;
    case NLOPT_FAILURE: result.status = feasible ? "failed" : "infeasible"; break;
    case NLOPT_INVALID_ARGS: {
      const char* why = nlopt_get_errmsg(handle.opt);
      result.status = std::string("invalid problem") + (why ? std::string(": ") + why : std::string{});
      break;
    }
    case NLOPT_OUT_OF_MEMORY: result.status = "out of memory"; break;
    case NLOPT_FORCED_STOP: result.status = "stopped"; break;
    default: result.status = "nlopt status " + std::to_string(static_cast<int>(code));
  }
  return result;
}

}  // namespace

struct NlpWorkspace::Impl {
  explicit Impl(Options o) : options(o) {}
  Options options;

  Result solve(const NlpProblem& problem, const Vector& x0) {
    const double tol = problem.tol > 0.0 ? problem.tol : (options.eps_abs > 0.0 ? options.eps_abs : 1e-7);
    const int max_iter = problem.max_iter > 0 ? problem.max_iter : (options.max_iter > 0 ? options.max_iter : 500);
    const std::string display = lowercase(problem.display.empty() ? options.display : problem.display);
    Result result;
    if (lowercase(problem.algorithm) == "ipopt") {
#ifdef PAPERBOAT_HAS_IPOPT
      result = solve_ipopt(problem, x0, tol, max_iter, display);
#else
      throw std::runtime_error(
          "\"algorithm\": \"ipopt\" needs a native build with Ipopt (coinor-libipopt-dev); NLopt's slsqp, the default, "
          "solves everywhere");
#endif
    } else {
      result = solve_nlopt(problem, x0, tol, max_iter, display);
    }
    if (display != "off") print_summary(result);
    return result;
  }
};

NlpWorkspace::NlpWorkspace(Options options) : impl_(std::make_unique<Impl>(options)) {}
NlpWorkspace::~NlpWorkspace() = default;

Result NlpWorkspace::solve(const NlpProblem& problem, const Vector& x0) { return impl_->solve(problem, x0); }

Result NlpWorkspace::solve(const std::string& file, const Vector& x0) {
  return impl_->solve(read_nlp_problem(file), x0);
}

const Options& NlpWorkspace::options() const { return impl_->options; }

void NlpWorkspace::set_options(const Options& options) { impl_->options = options; }

}  // namespace paperboat::toolkit::optimization
