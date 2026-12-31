# Rebuild project format v1–v8

Recommended extension: `.rebuild`. This is an independent format, not KRA,
PSD or ibisPaint's project format. All multibyte envelope integers are
unsigned 32-bit big-endian.

1. Eight magic bytes: ASCII `RBLDPRJ` followed by NUL.
2. Version integer: 1–9; the writer selects the minimum version needed.
3. Manifest chunk: length, 32-byte SHA-256 of payload, UTF-8 JSON payload.
4. One pixel chunk per manifest layer in bottom-to-top order: length,
   32-byte SHA-256 of payload, zlib-compressed payload. Empty rectangles
   are represented by a zero-length payload and the SHA-256 of empty data.
5. If the manifest selection flag is true, one similarly encoded chunk of
   full-canvas selection coverage, one byte per pixel (0–255).
6. End of file, with no trailing data.

The manifest keys are width, height, active (zero-based layer index),
pixels (BGRA8), layers, guide, symmetry and selection. Each layer has name,
visible, opacity (native 0–255 byte), blend (native composite-op ID),
alphaLocked, alphaInherited, rect (x,y,width,height), and optionally text.
Text stores Unicode content, fontFamily, fontSize, color/outlineColor
(#AARRGGBB), outlineWidth, fontWeight, italic, alignment (0–2),
letterSpacing, lineSpacing, position (x,y), rotation, scaleX and scaleY.
Version 2 additionally stores shearX (local horizontal shear coefficient,
-16 to 16), mirrorX and mirrorY (booleans) when text uses any of these
components. Readers accept old v1 files; files needing these components
are written as v2 so older readers cannot silently discard them. Files
without the extension remain v1. Guide stores type (0–4), handles (coordinate pairs), visible and snap.
Symmetry stores center, mirrorX, mirrorY and visible.

Pixel blocks contain raw native BGRA8 bytes, row-major, tightly packed, no
row padding, for the specified rectangle. All rectangles are inside the
canvas. Pixels outside the canvas, custom color spaces, font files, undo
history and external resources are not serialized by v1/v2. Blank layers can
use rectangle [0,0,0,0]. Transparent pixels in allocated in-canvas tiles are
retained. No external file references or archive extraction are used.

Limits: canvas up to 16384 pixels per axis and 64 million pixels, retaining
support for all prior sizes up to 8192 × 8192. 1–256 layers, manifest 4 MiB,
decoded pixel blocks combined 512 MiB, file 600 MiB. The decoder validates
chunk lengths and hashes, metadata, geometry, supported native blend modes
and exact decompressed byte counts. These hashes detect accidental damage;
they are not signatures or proof of authorship. Future versions must use a
new version field if they change the envelope or incompatible semantics.

## Version 4: mixed vector objects

Layers containing native path objects use the ordered `vectorObjects`
array. Each entry has one property, `text` (the existing text schema) or
`geometry` (shape enum 0–6, endpoints, ARGB fill/stroke, stroke width,
and six affine matrix coefficients in Qt order). The same native raster
projection cache remains in the pixel block. Text-only projects continue
using versions 1–3 as appropriate. Older readers reject version 4 explicitly.

## Version 5: custom polygon vertices

A geometry object with shape enum 7 is a polygon. Its `vertices` array
contains 3–128 ordered local points (finite, nondegenerate, non-self-crossing).
The existing affine transformation maps them into document coordinates.
The saved geometry and projection cache preserve split comic panels and
vertex edits. Version 5 is only required when a custom polygon exists;
versions 1–4 remain readable.

## Version 6: editable cubic paths

Geometry enum 8 stores `curveNodes`: each node is an ordered triple of
local positions (anchor, incoming control point, outgoing control point),
and `curveClosed` is a boolean. Open curves require 2–128 anchors; closed
curves require 3–128. The affine transform retains all anchors and
tangents through moves, rotations and scaling. Older versions remain
readable; files containing curves require version 6.

## Version 7: text background and margins

Text objects may carry optional `backgroundColor` (#AARRGGBB), `marginX`
and `marginY` (finite local text-space units, 0–512). Missing fields
default to transparent and zero. The background is a native rectangular
path enclosing the text outline and margins; it shares the text affine
transform and is rendered immediately before its text. Object order is
stored by the existing ordered collection. Version 7 is required when
any text uses non-default background or margins, including in mixed
layers containing curves. Versions 1–6 remain readable.

## Version 8: writing mode and partial typography

Non-default text typography uses `writingMode` (0 horizontal, 1 vertical
right-to-left columns, 2 vertical left-to-right columns) and `spans`
(an ordered array of zero-based UTF-16 source ranges). Each span contains
`start`, `length` (>0), `weight` (0 inherits, 100–900 overrides),
`italic` (-1 inherits, 0 normal, 1 italic) and optional `color`
(#AARRGGBB). Ranges cannot overlap, exceed the text, or split a surrogate
pair. Styled source must use LF rather than CR/CRLF. Missing typography
defaults to horizontal and no overrides. Older versions remain readable;
projects with new typography require v8. A version downgrade is rejected.

## Version 9 — font and outline overrides

Text spans can override `fontFamily` (up to 256 UTF-16 units), `fontSize`
(1–512 integer pixels), `outlineWidth` (0–64 integer pixels) and
`outlineColor` (#AARRGGBB). Omitted fields inherit from the text object.
An explicit zero width disables the outline. Font data is not embedded.
The writer uses version 9 only for spans containing extended properties.
The reader accepts previous versions and rejects a downgraded header on
a document with extended span data.

## Paint workspace (.paintproj)

The Paint workspace reads the earlier JSON projects and animations.
Small works continue to use that representation. When decoded images
exceed 128 MiB, the writer uses a single file with the following layout.

1. Eight ASCII bytes PAINTA01.
2. PNG blocks. Image fields in the manifest use
   `png:<absolute byte offset>:<length>:<SHA-256 hex>` or the empty string.
3. Compact UTF-8 JSON with the same layer, frame and animation metadata.
4. The JSON length as an unsigned 64-bit little-endian integer, then
   32 raw bytes of the SHA-256 digest of the JSON.

The reader bounds PNG ranges to the body and checks their digests before
decoding. The container limit is 1 GiB, the PNG limit is 320 MiB per
block and the JSON limit remains 256 MiB. Older releases can only open
the original inline JSON format. The gallery uses a digest of the complete
file as its object key and keeps the previous distinct key on each entry.

Each Paint cel may contain an `editorGuides` object. This applies equally
to single images and drawing tracks in both animation formats. It stores
the normal and symmetry modes, up to 32 guides per normal type, selected
indices, symmetry geometry, array and perspective settings, grid and manga
layout. Colors use #AARRGGBB. An absent object selects the legacy defaults.
Invalid indices, ranges or incomplete four-corner warps fail validation.

Animation content has a combined decoded image budget of 512 MiB across
all drawing tracks. The budget includes selections, adjustment masks and
material images. Repeated frames are counted separately. Thumbnails are
regenerable and excluded from this budget. Only the selected frame of
each track can carry a preview on write. Previews over 256 px on either
axis are ignored on read.
