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
text, selection transforms, guides, live filter previews, undo/redo and
project/image workflows. See [interface scope and limitations](docs/INTERFACE.md).
The original engine retains all its capabilities.

## Build and verification

See [build instructions](docs/WORKFLOWS.md) and [adapter design](docs/ADAPTER.md).
Run `bash scripts/prepare-source.sh` and `python3 tests/test_architecture.py`
from a committed checkout. The Windows CI also builds and executes
`rebuild-engine-smoke` and `rebuild-ui-smoke` against the real native libraries,
and compiles the independent `rebuild-studio` executable.

License: GPL-3.0-only for new code; upstream individual licenses remain intact.
