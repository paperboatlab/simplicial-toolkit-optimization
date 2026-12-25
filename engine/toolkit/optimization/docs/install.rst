Install
=======

.. code-block:: sh

   paperboat package install optimization   # from the index: the toolkit, JulixOptim.jl and the examples

Built from source, it finds a system OSQP (``find_package(osqp)``) or fetches OSQP v1.0.0, and the same
for NLopt 2.11.0. With Ipopt installed, a problem can ask for it with ``"algorithm": "ipopt"``. A C++
station registers it next to the builtins:

.. code-block:: cpp

   tk::Registry r = tk::builtins();
   tk::optimization::register_optimization(r);

and imports ``"optimization"`` in its ``descriptor.toml``. A station that lists the toolkit in its
``station.toml`` (``toolkits = ["optimization"]``) is checked for it by ``paperboat check``.

To work on the toolkit itself, overlay it onto a Paperboat checkout so it sits at
``engine/toolkit/optimization/`` and build the engine as usual:

.. code-block:: sh

   cp -r engine/toolkit/optimization ../paperboat/engine/toolkit/optimization
   cmake -S ../paperboat/engine -B ../paperboat/engine/build -G Ninja -DPAPERBOAT_BUILD_TESTS=ON
   cmake --build ../paperboat/engine/build
