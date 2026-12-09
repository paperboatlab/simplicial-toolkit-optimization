// optimization.plugin.wasm's entry (simplicial#412): the toolkit's register function, as a native plugin has it.
// paperboat_add_toolkit_plugin links it with the plugin ABI's module side, so the engine loads the toolkit's blocks
// on Wasmtime without a compiler on the user's machine.
#include <paperboat/toolkit/optimization.hpp>
#include <paperboat/toolkit/plugin.hpp>

PAPERBOAT_TOOLKIT_PLUGIN(paperboat::toolkit::optimization::register_optimization)
