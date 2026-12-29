# Native engine boundary

The application dependency direction is:

`app → interface → adapter → kritaimage / kritapigment / kritalibbrush / kritaflake / kritacommand`.

The public API is `adapter/include/rebuild/Document.h`. The PIMPL owns the
native KisImage, paint-layer pointers and selected layer; the Qt interface
never receives native handles or interacts with native Krita UI actions.
Image changes run on the owning thread, synchronize pending native updates,
and expose a read-only projected QImage. This is a correctness-oriented
initial integration, not the final asynchronous tablet/rendering architecture.

The first round brush generates stroke geometry, then calls KisPainter to
rasterize, apply native opacity/composite operations and honor channel locks.
This basic brush remains available independently of the native preset
path described below. No modifications to upstream sources are needed.

Future tools must be implemented behind the public adapter boundary, with
specific native integration tests. The previous Studio patches and checks
are retained in legacy and Git history as reference, not as build steps.

## Layer and selection operations

The adapter supports native add, rename, remove and reorder, with the
active layer tracked by identity across reordering and a minimum of one
paint layer. Thumbnails are returned by KisPaintDevice. Color sampling
reads either the merged projection or the active paint device.

A pixel-only KisSelection belongs to the document. Select rectangle
(clipped to the canvas), select all, invert and deselect use native masks.
All basic brush and eraser operations receive that mask via KisPainter.
No-selection and an active but empty mask are distinct states.
The public `setSelectionMask` bridge accepts a canvas-sized
`QImage::Format_Alpha8` coverage image (0–255), replacing the native selection
without re-thresholding its soft edges. A null image deselects; an all-zero
image remains an active selection. Invalid sizes and formats leave the
previous selection unchanged. The import is undoable and preserves row
strides and selection history.
The reciprocal `selectionMask()` returns the full canvas in Alpha8,
preserving exact coverage (including an active empty mask), for the
independent interface. Native polygon/contiguous/similar-color selectors
can now return masks to Paint without exposing Krita objects.
These APIs do not yet implement freehand, vector or transformed selections.
Engine smoke tests cover composition ordering, layer removal and pixel
coverage before and after inversion.

## Fill, clipping, and transformation

- Solid fill and contiguous bucket use KisFillPainter with native selection,
  opacity, alpha lock and composite operations. Bucket preview/reference is
  either the active device or the merged image, with threshold 0–255.
  `paintRegion` additionally exposes erase and behind compositing for
  caller-provided coverage; these two modes reject alpha-locked layers.
  `compositePixels` blends a raster into the active layer (without inserting a
  layer), including placement, opacity, selection, channel locks and undo.
  The original `pastePixels` still creates a separate layer.
- Clipping uses Krita's native alpha inheritance against the composite of
  layers below, not an exclusive immediate-neighbor mask. The bottom layer
  cannot enable clipping. The layer's original pixels remain intact.
- The selected raster pixels and a bounded native pixel mask are copied to
  temporary paint devices, transformed by KisTransformWorker, then cut and
  composited back only after both transforms succeed. Translation, scale
  and rotation use the selection center; the destination is clipped to the
  canvas. The initial interpolation uses nearest neighbor; no perspective
  or warp is implemented here. Alpha-locked layers reject transforms.
  Pixel and selection changes are recorded as one undo operation.

## Native filters

`Document::filters()` returns installed plugins from the initial curated
catalog (invert, desaturate, Gaussian blur, sharpen, unsharp mask, pixelize,
posterize and threshold), with parameter keys, defaults, numeric limits and
integer flags. Unknown filters/keys, invalid values and intensity outside
0–100 are rejected before processing. Filter configuration uses native
defaults, resource snapshots and channel flags. Filters with additional
resource requirements will need a separate integration.

`previewFilter(request)` synchronously filters a temporary native device,
blends the result using native COPY and the current selection/channel
locks, and composites a native copy of the document. It never modifies
the active document. `applyFilter(request)` uses the same pixel pipeline and
commits only the affected canvas region. Zero intensity is a no-op and
100 uses the full native effect. No GUI, cancellation/background processing,
persistent non-destructive filter masks are implemented here.


## Native brush presets

Initialize the resource catalog with `initializeBrushPresets()`, then query
`brushPresets()` or `brushPresets(true)` for actual installed presets,
their names, native thumbnails and favorites. Favorites persist in the
application QSettings, keyed by preset content hash. Native resource types
and the Krita resource locator initialize without Krita's main window.

`strokePreset(id, samples, brush, stabilization)` clones the selected
preset with its native resources and submits position, normalized pressure
(0–1), and elapsed milliseconds to KisPaintInformation and KisPainter.
Color, size, opacity and eraser are per-stroke overrides. The native
pixel-paintop dab jobs complete synchronously on a temporary device before
the result is committed, honoring the active pixel selection and alpha lock.

This first native preset path supports the pixel (paintbrush) engine,
without masking presets or required canvas resources, in incremental mode.
Other paint engines, airbrush timing, tilt, sensor calibration, import,
live tablet capture remain future work. Stabilization is an
adapter-side weighted smoothing of a completed sample batch (0–100,
zero passes input through); it preserves endpoints, pressure, and timing.
It is not Krita's interactive stabilization timer. No interface changes are
required by these APIs.


## Drawing guides and symmetry

`setGuide` configures one document-local ruler: a bounded straight segment,
an infinite straight line, a family of parallel lines, or perspective with
one to three vanishing points (including off-canvas points). `snapStroke`
projects input onto the active guide. Parallel strokes retain their starting
point; perspective chooses the closest vanishing direction from the first
nonzero movement and locks it for the remainder of that batch. Stroke
positions are clipped along the guide to the document boundary. The preset
path applies stabilization first, then guide snapping, preserving pressure
and time. The fallback round brush also snaps.

`setSymmetry` chooses an axis center and independent X/Y reflections (both
produces four copies). Both brush paths use native
`KisPainter::setMirrorInformation`; selection, opacity, eraser and channel
locks are handled by the same native painting operations. The round brush
uses a temporary device when mirroring to avoid committing outside the canvas.

`guideLines` and `symmetryAxes` provide canvas-coordinate overlay geometry
for a future interface. The perspective overlay is a bounded fan, not a
full perspective grid. Visibility is independent of snapping/mirroring.
Changing drawing aids does not modify image pixels. Invalid settings are
rejected atomically. The geometry is intentionally implemented in C++/Qt
here because the upstream assistant classes depend on Krita's UI libraries;
no upstream UI code is linked or modified. No curved rulers, radial
symmetry, document serialization, interactive handles or live input
integration are included in this initial implementation.

## Editable text

Each adapter-owned vector layer holds an ordered collection of independently
editable objects, each represented by `TextSettings` and a native `KoSvgTextShape`.
The raster paint device is only the composite projection of those shapes. The adapter converts controlled, XML-escaped
SVG text markup through `KoSvgTextShapeMarkupConverter`, lays it out
with Krita's native flake text engine and renders it through
`KoShapeManager::renderSingleShape`. Native font families come from
`KoFontRegistry`. Font size, outline and spacing are in canvas pixels
(72 DPI in the independent text coordinate space); weight, italic,
fill and outline color/alpha, alignment, explicit multiline baselines,
and position/rotation/nonuniform scale are supported.

`addTextLayer`, `isTextLayer`, `textLayer`, `setTextLayer`,
`textBounds` and the layer's `text` flag let a future interface identify
and directly edit the selected object. `addVectorLayer`, `addTextObject`,
`removeTextObject`, `textObjectAt` and `selectTextObject` manage the collection;
`previewTextObject` renders temporary native previews without changing history.
`TextSettings` supports an optional native path background and local X/Y
margins. The background shares the text transform and object identity.
`moveVectorObject` reorders any object within its vector layer, preserving
selection identity and recording a history transaction. The v7 format
retains these settings while reading earlier versions. Text metadata follows the native
layer identity during reordering and is discarded on deletion.
A bounded, freshly rendered projection cache is stored in a native
KisPaintLayer (not a Krita UI-dependent KisShapeLayer). It therefore works
with existing layer thumbnail, visibility, opacity, blend and clipping.
Selection does not constrain text edits. Brush, fill, destructive filters,
pixel-selection transforms and alpha lock are rejected on text layers to
prevent accidental source/projection divergence. Explicit
`rasterizeTextLayer` discards the editable source and preserves the pixels.

The base style applies to text unless overridden by a sorted, disjoint
`TextSpan` range of UTF-16 source units (weight, italic, fill color/alpha).
Spans render as nested native SVG tspans. `TextWritingMode` selects horizontal
or upright vertical layout in either column direction using native SVG
writing-mode properties. Newlines start new lines/columns; positions are
explicit. Spans and writing mode are persisted in v8. KRA interoperability,
font family/size/outline per range, text-on-path and automatic wrapping
remain unimplemented.
There is no interface dependency or change to the upstream tree.

## Native undo, redo and history

The standalone adapter owns one native `KUndo2Stack` per document. Native
`KisTransaction` tile mementos record paint-device mutations for both brush
paths, eraser, fill, bucket, filter application, selection transformation
and text projection updates. Redo restores saved pixels rather than
replaying random brushes or rerunning filters. A lightweight KUndo2Command
wrapper associates the same transaction with adapter-only metadata when
needed (text source or transformed selection).

Layer structure commands retain shared references to the original native
nodes, not flattened images, so restoring a removed layer preserves the
identity of its device and earlier transactions. Layer name, visibility,
opacity, blend, alpha lock and clipping, text creation/edit/rasterization,
selection changes, guides and symmetry are recorded as document edits.
Creation of the initial blank layer, active-layer navigation, brush favorites,
sampling, filter previews and exports are not history entries. Invalid
requests and known no-op property/zero-intensity edits do not create entries.
Pixel operations that touch tiles but produce identical pixels may still
record an entry; no full-canvas image comparisons are performed.

`history()` exposes ordered labels and applied status, `historyIndex()`
is the number of applied entries, and `goToHistory(index)` navigates through
the retained history. The native stack invalidates the redo branch after
a new edit. There is a fixed 64-command limit, not a byte limit; old commands
are discarded according to the native stack policy. `clearHistory()` retains
the current document as the new baseline. History is in memory only.
The image's internal dumb store remains isolated from this explicit
synchronous stack to avoid double-recording adapter mutations. No interface
or upstream changes are required. Future work includes a configurable
memory budget, persistence, and coalescing continuous slider gestures.


## Project persistence and recovery

The independent version-1 `.rebuild` format captures the current document,
not a flattened PNG. It includes canvas dimensions, layer order and exact
native RGB8 pixels within the canvas, name/visibility/opacity/blend,
alpha lock and clipping, active layer, editable text settings and the saved
text projection, selection coverage, rulers and symmetry. All text objects are rebuilt
as native KoSvgTextShape instances on opening. Version 3 retains empty and
multi-object vector layers; legacy version 1/2 single-text projects are readable. If fonts differ, the saved pixel cache
still displays the saved image; a subsequent edit uses the fonts installed
on the current machine. Undo history is intentionally not serialized.

`saveProject(path, error)` writes a temporary file and atomically replaces
the target using QSaveFile with direct-write fallback disabled. Failure
leaves the previous complete file intact. `openProject` returns a new
document or null rather than altering an existing document. An optional
error string reports the cause. The loaded document starts with empty
history and can be edited immediately.

`saveRecovery(projectPath)` atomically writes `projectPath.recovery`.
`hasRecovery` checks presence (not validity); `openRecovery` validates and
opens it without touching the main project. `discardRecovery` explicitly
removes the sidecar. There is no timer or shutdown handler in this layer;
the future interface will schedule recovery snapshots and decide when to
offer/discard them.

See [project format](PROJECT_FORMAT.md) for the binary specification.


## External image formats

`openImage` creates a new standalone document, `importImageLayer` places
a flat image (or an explicitly merged PSD composite) at a canvas coordinate
as a single undoable layer. `exportImage` renders the native projection
for PNG, JPEG or WebP; JPEG requires an opaque matte and supports quality,
WebP supports lossy and lossless encoding. Save uses QSaveFile atomically.
PNG and JPEG use Qt's image codecs, WebP uses the same libwebp as Krita.
Native KisPaintDevice handles conversion into the document and compositing.
Metadata, animated images and original color profiles are not retained;
PNG/JPEG profiles are converted to sRGB when present.

The independent PSD path uses the native kritapsdutils blend mapping and
PackBits decoder, without linking the full Krita import/export plugins
(which require kritaui). It supports PSD v1 RGB8, flat raster layers,
layer names including Unicode, visibility, opacity, alpha lock, supported
blend modes and transparency. PSD layers can use raw, RLE or ZIP
compression (including 8-bit prediction); merged composite import supports
raw/RLE. Export writes planar raw PSD layer and merged composite data.
Layer masks, groups, adjustments, advanced effects, PSB and other color
depths are not supported. The explicit merged PSD option can import
compatible composites instead; clipping is approximated by native alpha
inheritance. PSD text is rasterized; use .rebuild to retain editable text.
The API can return warnings for lossy structural conversions. All formats
are limited to 8192 pixels per axis, PSD to 256 layers and bounded pixel
and file sizes. No UI is wired in yet.
