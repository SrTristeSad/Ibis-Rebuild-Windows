# Ibis-Rebuild-Windows / Rebuild Studio

An independent C++/Qt 6 drawing application using the original Krita image
libraries. Rebuild Studio has its own window, tools and controls. It does not
launch Krita or customize its menus, toolbars or dockers.

## Objetivo principal do projeto (PT-BR)

**Este projeto não é um editor de desenho genérico.** A referência de
experiência é o ibisPaint: queremos um fluxo de ilustração reconhecível para
quem já utiliza esse aplicativo, com máxima paridade funcional e uma
organização visual igualmente simples, familiar e orientada à tela de desenho.

A interface própria deve preservar a facilidade de encontrar e usar cada
ferramenta, a hierarquia dos controles e a edição no contexto da ferramenta.
Não basta expor operações do Krita em uma coleção de botões ou diálogos.
Nesta primeira fase, a aparência é provisória: priorizar a familiaridade
da organização, dos controles e das interações, sem investir na identidade
artística definitiva. A interface provisória deve permanecer visualmente
distinta, sem uma reprodução exata da interface proprietária de referência.
Somente após a validação da experiência será aplicada a identidade visual
definida pelo criador do projeto.

O Krita é exclusivamente o núcleo original; a camada de simplificação e a
interface pertencem ao projeto, em C++. A referência de uso é o ibisPaint,
não a interface desktop do Krita.

**Critérios obrigatórios:** [escopo e paridade de experiência](docs/PRODUCT_SCOPE.md).
Os testes de compilação e do motor não comprovam, por si sós, a paridade de
uso ou a conclusão da interface.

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

The independent interface is now being reorganized around the artwork,
with a floating grouped tool rail, centered contextual controls, a stable
document viewport and a full-width local gallery. Existing capabilities remain connected to the validated adapter: contextual tools, canvas navigation, tablet pressure for
native presets, color history, layer thumbnails and properties,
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
not load Krita's UI or claim arbitrary SVG/node editing yet.

The tool rail also exposes lasso and magic wand directly, native blender
basic/blur presets, and line, rectangle and ellipse painting (outline/fill).
These are functional workflow improvements, not complete feature parity
with other drawing applications.

### Editable vector shapes and comic panels

In **Formas**, enable **Vetorial** to insert a native editable path.
The **Quadros** tool creates an adjustable rectangular panel grid in one
drag. The object selector and Move tool operate on individual shapes and
text in the same vector layer. Project version 4 preserves mixed objects
while versions 1–3 remain readable. Version 5 adds custom polygon vertices:
split convex panels by dragging a cut, edit vertices in the drawing area,
and select a closed shape's interior as a native raster selection.
Version 6 adds editable cubic Bézier paths with independent tangent handles.
Version 7 adds optional text backgrounds and margins with native vector
rendering. Text and shapes can be reordered within a vector layer, with
undo/redo. Version 8 adds native upright vertical writing and selected
text-range weight, italic and color overrides. Version 9 adds font family,
size and outline overrides on individual text ranges. Projects using only older
features retain their earlier format.
The Paint workspace supports editable panel masks for raster layers in
.paintproj files. Arbitrary SVG import and editing remain open.
