// The solve blocks in a Step flow, as the examples use them: start → solve → stop, the solution wired to a monitor.
// Paperboat's QA of P8 (B3): opt-01 ran to "done" and its board showed x = 0, as the monitors are sampled at the start
// of each clock step and the path solved and reached Stop in the same one. The solution has to be what the board shows.

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <fstream>
#include <stop_token>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "paperboat/core/run.hpp"
#include "paperboat/toolkit/descriptor.hpp"
#include "paperboat/toolkit/optimization.hpp"
#include "paperboat/toolkit/wasm_plugin.hpp"

namespace core = paperboat::core;
namespace tk = paperboat::toolkit;
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

// The last `signal` a monitor showed: its value, as the board keeps it
json last_shown(const std::vector<json>& messages, const std::string& node) {
  json v;
  for (const auto& m : messages)
    if (m.value("type", "") == "signal" && m.value("node", "") == node) v = m["v"];
  return v;
}

// The toolkit as the engine has it: compiled in, or, with OPTIMIZATION_PLUGIN, its WebAssembly plugin
// (optimization.plugin.wasm, simplicial#412) loaded on Wasmtime. CI runs the flows both ways and compares the records.
tk::Registry& registry() {
  static tk::Registry r = [] {
    tk::Registry made = tk::builtins();
    if (const char* plugin = std::getenv("OPTIMIZATION_PLUGIN"); plugin && *plugin) {
      REQUIRE(tk::wasm_plugins_available());
      // as a station host gives it files: the problems are written to the temp folder, read from there
      REQUIRE_FALSE(tk::load_wasm_plugin(made, plugin, {.read = {fs::temp_directory_path()}}).empty());
    } else {
      paperboat::toolkit::optimization::register_optimization(made);
    }
    return made;
  }();
  return r;
}

// With OPTIMIZATION_RECORDS, each run's status and the signals its monitors showed, a line each, appended there.
void record(const std::string& what, const std::string& status, const std::vector<json>& messages) {
  const char* file = std::getenv("OPTIMIZATION_RECORDS");
  if (!file || !*file) return;
  std::ofstream out(file, std::ios::app);
  out << what << " " << status << "\n";
  for (const auto& m : messages)
    if (m.value("type", "") == "signal") out << what << " " << json{{"node", m.value("node", "")}, {"t", m["t"]}, {"v", m["v"]}}.dump() << "\n";
}

std::vector<json> run_flow(const std::string& block, const std::string& problem, const std::string& after = "stop", bool done = true,
                           const std::string& what = "") {
  const fs::path file = fs::temp_directory_path() / ("pb_opt_flow_" + block + ".json");
  std::ofstream(file) << problem;
  // a Stop right after the solve (as the examples have it), or a path that just ends there
  const std::string stop = after == "stop" ? R"(, { id = "stop", type = "stop" })" : "";
  const std::string edge = after == "stop" ? R"(, { from = ["solve", "out"], to = ["stop", "in"] })" : "";
  static std::vector<tk::Catalog> keep;
  keep.push_back(tk::load_descriptor(
      "domain = \"flow\"\nimport = [\"optimization\", \"step\", \"board\"]\n[graph]\nnodes = [\n"
      "  { id = \"start\", type = \"start\" },\n"
      "  { id = \"solve\", type = \"" + block + "\", params = { file = " + json(file.string()).dump() + " } },\n"
      "  { id = \"shown\", type = \"display\" },\n  { id = \"value\", type = \"display\" }" + stop + "\n]\n"
      "edges = [\n  { from = [\"start\", \"next\"], to = [\"solve\", \"in\"] },\n"
      "  { from = [\"solve\", \"x\"], to = [\"shown\", \"in\"] },\n  { from = [\"solve\", \"objective\"], to = [\"value\", \"in\"] }" + edge + "\n]\n",
      registry()));
  const core::Station station{.engine = "test", .catalog = &keep.back(), .run = {.dt = 0.01, .duration = 1, .real_time = false}};
  std::vector<json> out;
  const std::string status = core::run("r", json::parse(keep.back().graph), nullptr, station,
                                       [&](const json& m) { out.push_back(m); }, nullptr, std::stop_token{});
  if (done) CHECK(status == "done");
  record(what.empty() ? block + "/" + after : what, status, out);
  return out;
}

constexpr const char* kQp = R"({"H": [[2, 0], [0, 2]], "f": [-2, -1], "Aeq": [[1, 1]], "beq": [1], "lb": [0, 0], "ub": [1, 1]})";
constexpr const char* kLp = R"({"f": [-3, -2], "A": [[1, 1], [1, 0]], "b": [5, 3], "lb": [0, 0]})";

void check_close(const json& got, const std::vector<double>& want) {
  INFO(got.dump());
  REQUIRE(got.is_array());
  REQUIRE(got.size() == want.size());
  for (std::size_t i = 0; i < want.size(); ++i) CHECK(std::abs(got[i].get<double>() - want[i]) < 1e-4);
}

}  // namespace

TEST_CASE("a QP solved as one step before Stop: the board shows its solution (QA P8, B3)") {
  const auto out = run_flow("qp", kQp);
  check_close(last_shown(out, "shown"), {0.75, 0.25});
  CHECK(std::abs(last_shown(out, "value").get<double>() - -1.125) < 1e-4);
}

TEST_CASE("a QP whose path ends at the solve: the board shows its solution") {
  const auto out = run_flow("qp", kQp, "end");
  check_close(last_shown(out, "shown"), {0.75, 0.25});
}

TEST_CASE("an LP solved as one step before Stop: the board shows its solution") {
  const auto out = run_flow("lp", kLp);
  check_close(last_shown(out, "shown"), {3.0, 2.0});
  CHECK(std::abs(last_shown(out, "value").get<double>() - -13.0) < 1e-4);
}

TEST_CASE("an NLP solved as one step before Stop: NLopt's solution on the board (#19)") {
  const auto out = run_flow("nlp", R"({"fun": "(x(1) - 1)^2 + (x(2) - 2)^2", "x0": [2, 0], "Aeq": [[1, 1]],
                                       "beq": [2], "lb": [0, 0], "ub": [2, 2], "options": {"display": "off"}})");
  check_close(last_shown(out, "shown"), {0.5, 1.5});
  CHECK(std::abs(last_shown(out, "value").get<double>() - 0.5) < 1e-6);
}

// Every problem the toolkit is checked on (OPTIMIZATION_FIXTURES: the examples' and wasm/problems', as paths), each
// through its block: what CI compares between the compiled-in toolkit and its WebAssembly plugin.
TEST_CASE("every fixture problem through its block") {
  const char* list = std::getenv("OPTIMIZATION_FIXTURES");
  if (!list || !*list) SKIP("no OPTIMIZATION_FIXTURES");
  std::istringstream in(list);
  int ran = 0;
  for (std::string path; in >> path;) {
    const std::string name = fs::path(path).filename().string();
    const std::string block = name.ends_with(".qp.json")    ? "qp"
                              : name.ends_with(".lp.json")  ? "lp"
                              : name.ends_with(".nlp.json") ? "nlp"
                                                            : "";
    if (block.empty()) continue;
    std::ifstream file(path);
    const std::string problem{std::istreambuf_iterator<char>(file), {}};
    (void)run_flow(block, problem, "stop", false, name);  // a malformed one fails its run: recorded, as its status
    ++ran;
  }
  CHECK(ran > 0);
}
