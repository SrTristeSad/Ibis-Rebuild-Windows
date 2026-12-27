# Native engine boundary

The application dependency direction is:

`app → interface → adapter → kritaimage / kritapigment`.

The public API is `adapter/include/rebuild/Document.h`. The PIMPL owns the
native KisImage, paint-layer pointers and selected layer; the Qt interface
never receives native handles or interacts with native Krita UI actions.
Image changes run on the owning thread, synchronize pending native updates,
and expose a read-only projected QImage. This is a correctness-oriented
initial integration, not the final asynchronous tablet/rendering architecture.

The first round brush generates stroke geometry, then calls KisPainter to
rasterize, apply native opacity/composite operations and honor channel locks.
This is not a substitute for the full native preset stroke engine; that is a
next integration milestone. No modifications to upstream sources are needed.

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
These APIs do not yet implement freehand, vector or transformed selections.
Engine smoke tests cover composition ordering, layer removal and pixel
coverage before and after inversion.
