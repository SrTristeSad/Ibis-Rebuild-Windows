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

The new integration is an initial functional slice, not the completed
application. Currently it implements a fixed 1024×768 canvas, a basic round
stroke through KisPainter, erasing, color, brush size/opacity, paint layers,
visibility, layer opacity, selected blend modes, alpha lock and PNG export.
The native projection is rendered in our window. The gesture preview is only
temporary; the committed pixels are native. No preset engine, pressure,
undo, KRA persistence, text, filters or guide integration is wired into the
new interface yet. The independent C++ adapter additionally supports layer
removal/reordering, thumbnails, sampling colors, rectangular selection,
select all, invert, deselect, solid and contiguous fills, native alpha
inheritance, selection translation/scaling/rotation, and an initial native
filter catalog with validated parameters, intensity and composited preview,
plus native pixel brush presets, persistent favorites, sampled pressure and
batch stroke stabilization, straight/infinite/parallel rulers, one- to
three-point perspective snapping, native two-axis stroke mirroring, and
editable SVG text layers with native layout, typography and transformations,
document undo/redo with native tile transactions and navigable history, and
versioned `.rebuild` project save/open with recovery snapshots, plus PNG,
JPEG, WebP and basic layered PSD image interoperability. Those commands
are covered by adapter smoke tests;
their UI integration is intentionally deferred. The original engine retains
all its capabilities.

## Build and verification

See [build instructions](docs/WORKFLOWS.md) and [adapter design](docs/ADAPTER.md).
Run `bash scripts/prepare-source.sh` and `python3 tests/test_architecture.py`
from a committed checkout. The Windows CI also builds and executes
`rebuild-engine-smoke` against the real native libraries.

License: GPL-3.0-only for new code; upstream individual licenses remain intact.
