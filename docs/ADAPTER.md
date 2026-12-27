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
