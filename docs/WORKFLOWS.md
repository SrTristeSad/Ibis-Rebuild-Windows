# Building the independent application

Use Qt 6 and Krita's native version-matched KDE/C++ dependencies. The
top-level superbuild keeps Krita as its own CMake source root (its build relies
on that), attaching the independent targets with the external project's
CMake project hook. It does not patch the vendor checkout.

For an environment with all of Krita's native dependencies installed:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/path/to/install
cmake --build build --parallel 2
```

Pass additional Krita CMake options with `REBUILD_KRITA_CMAKE_ARGS` as a
semicolon-separated list. Run the installed `rebuild-studio` executable and
`rebuild-engine-smoke` with the appropriate Qt and Krita runtime paths.

Windows: in a disposable MSYS2 CLANG64 environment with git, curl, Python and
CMake, run `bash scripts/build-msys2.sh`. This uses the pinned MSYS2 recipe
and applies its version-matched portability fixes to the extracted build
copy only. The tracked original Krita tree never changes. The development
package contains the native runtime (including upstream executables where
installed by the recipe) plus our separate `rebuild-studio.exe`. This is a
development package, not a standalone consumer installer.

GitHub Actions verifies the exact original vendor tree, the architecture
boundary and configuration, then builds on Windows and executes the native
pixel-compositing smoke test. A successful source contract does not imply
Windows compilation or visual testing passed.
