# Ibis-Rebuild-Windows / Rebuild Studio

An independent C++/Qt 6 drawing application using the original Krita image
libraries. Rebuild Studio has its own window, tools and controls. It does not
launch Krita or customize its menus, toolbars or dockers.

## Architecture

- `upstream/krita/`: full, unmodified source of Krita at the revision in
  `UPSTREAM.lock`. The Git tree hash is checked in CI.
- `adapter/`: GUI-independent C++ API. Native image, paint layers, compositing,
  alpha-lock and painting operations are implemented privately with
  `kritaimage`, `kritapigment`, `kritalibbrush`, `kritaflake` and `kritacommand`.
- `interface/`: independent Qt Widgets canvas and layer controls, using only
  the adapter's public API.
- `app/`: application entrypoint and executable targets.
- `legacy/`: previous approach for reference only; not applied or built.

The first independent interface now connects the validated adapter to the
drawing workspace: contextual tools, canvas navigation, tablet pressure for
native presets, color history, layer thumbnails and properties, editable
multi-object editable vector text, selection transforms, guides, live filter previews, undo/redo and
project/image workflows. See [interface scope and limitations](docs/INTERFACE.md).
The original engine retains all its capabilities.

## Build and verification

See [build instructions](docs/WORKFLOWS.md) and [adapter design](docs/ADAPTER.md).
Run `bash scripts/prepare-source.sh` and `python3 tests/test_architecture.py`
from a committed checkout. The Windows CI also builds and executes
`rebuild-engine-smoke` and `rebuild-ui-smoke` against the real native libraries,
and compiles the independent `rebuild-studio` executable.

License: GPL-3.0-only for new code; upstream individual licenses remain intact.

## Windows desktop distribution (development)

The Windows CI can create a relocatable x64 ZIP and a per-user Setup.exe
including the validated native runtime, Qt plugins and Krita resources.
On GitHub Actions, run **Independent Rebuild Studio** with
`desktop_package` enabled, or include `[package]` in a commit message.
The `rebuild-studio-windows-x64` artifact contains the ZIP and installer
after the portable-runtime checks and silent installation test. Extract
the entire ZIP before launching `RebuildStudio/bin/rebuild-studio.exe`.
The unsigned development installer may be flagged by Windows SmartScreen;
verify the artifact comes from this repository. MSYS2 is not needed on
the end-user PC. The optional full source build remains separate.

### Vector text workflow

Create a **Vetorial** layer (or select Text and click a paint layer to create
one automatically). Click an empty point of the vector layer to add another
object, or click an existing text to edit it. The layer's object selector
also permits selection/deletion. Apply/Cancel commit or discard the draft;
the native preview does not modify the document. Select Move to translate,
resize or rotate the selected object, independent of the others. Project
version 3 stores multiple or empty vector layers; old single-text projects
remain readable. The adapter owns native Krita SVG text shapes and
composites their raster cache through the independent paint stack. It does
not load Krita's UI or claim generic SVG shape editing yet.

The tool rail also exposes lasso and magic wand directly, native blender
basic/blur presets, and line, rectangle and ellipse painting (outline/fill).
These are functional workflow improvements, not complete feature parity
with other drawing applications.
