# WAMR

[WebAssembly Micro Runtime](https://github.com/bytecodealliance/wasm-micro-runtime) 2.4.6 (commit `0fa4211`),
which runs the apps on the board and in the simulator. Only its fast interpreter, loader and what those need are
here, unchanged but for `CHARGE_BULK_MEMORY` in `wasm_interp_fast.c`: it makes copying memory count towards the
instruction limit by how much is copied. `LICENSE` is WAMR's.

`src/core/shared/platform/matrix/` is ours: the platform layer, and in `platform_internal.h` the runtime's options.

`src/core/iwasm/aot/aot_runtime.h` is an empty stand-in, as precompiled apps are left out.

To update, copy the same files from a newer release. `src/apps/WasmApp.cpp` is the only user.
