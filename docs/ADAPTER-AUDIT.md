# C++ adapter audit and Windows verification

Scope: the public adapter, native integration, project and image codecs,
smoke suite, and build pipeline. No authoring interface or vendored core changes.

## Findings and changes

- The layer-creation APIs accepted names and counts outside the project reader's
  bounds (1,024 UTF-16 units and 256 layers). Creation, rename and imported
  names now share the storage format's bounds; the suite rejects oversized names.
- Krita's color space returns normal blending for an unknown operation.
  A non-null pointer alone was insufficient to establish supported blend modes.
  The adapter now checks the returned native operation ID.
- The previous CI cancelled in-flight native builds on every new commit.
  Earlier builds failed on an upstream assistant UI-generated header or a
  transient HTTP recipe download, before adapter compilation was verified.
- The pinned packaging recipe and patches are now locally verified inputs.
  The default Windows job compiles and links the adapter/test against the
  matching MSYS2 Krita release and runs the functional smoke suite with the
  native plugin/resource installation. It rejects package version drift.
  The rolling repository advanced to 6.0.5.1-1 on 27 December 2026, so CI
  retrieves 6.0.4.1-2 and its signature from the official package archive.
  The Windows runner refused the standalone pacman-key verification due to
  keyring permission checks; the local installation now enforces
  Required TrustedOnly directly through pacman, without altering the system
  keyring or disabling signature checks.
  The signed package installation then passed. Windows tar failed to create
  an unrelated Linux AppImage test-fixture symlink. The disposable build
  source now excludes precisely that symlink and the architecture job tests
  extraction and patch application before dispatching the Windows job.
  The original Git tree retains the symlink.
  Full source packaging remains opt-in and uses the same checked recipe.

## Validation scope and limitations

The architecture check verifies the locked vendor tree and the separation of
public headers, adapter and independent application. The Windows job must
pass both compilation and the executable smoke test before claiming runtime
validation. A successful release-DLL test is not a full source distribution or
an installer test. The optional full packaging job remains separate. The
existing adapter supports a subset of native presets and filters, flat paint
layers, editable text via native SVG text plus a raster composition cache, and
a versioned independent project format rather than full KRA compatibility.
PSD import/export is intentionally limited to supported raster layer data;
PSD text is rasterized. Guide snapping and sample stabilization are adapter
implementations, not a complete replacement for every Krita tool mode.

Follow the Windows job and its adapter-build/engine-smoke artifacts for actual
compiler/runtime status. No passing Windows job is inferred from static checks.

The next Windows run compiled every adapter translation unit and linked
the smoke executable successfully, but execution exited without diagnostics.
The runner now records the actual Windows process exit code and unbuffered
assertions. If the archived binary cannot enter main, the same job rebuilds
the pinned source libraries and required native plugin targets with the
installed toolchain. No editor executable or unrelated assistant plugins
are compiled by this fallback. The final smoke test must actually pass.
