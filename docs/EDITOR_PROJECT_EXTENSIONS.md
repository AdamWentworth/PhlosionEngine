# Editor Project Extension Boundary

Status: Active
Last updated: 2026-12-11

The editor accepts `--scene=SCENE_ID` to override the initial catalog location
for the first project opened. The selected ID is provided in the runtime's
open-context descriptor; subsequent project opens use their own defaults.
`--open-scene-at=FRAME:SCENE_ID` exercises the normal location selector later in
the same process, including runtime `openScene`, prewarm and preview routing.

## Rule

Phlosion Editor is one reusable host. Opening a project may add tools, but the
host must never branch on a game's title, asset IDs, object kinds, or rules.

## PhlosionEngine owns

- the native window, docking shell, renderer selection, and offscreen Scene,
  Game, and asset-preview surfaces;
- project loading and the versioned editor-plugin ABI;
- generic Scenes, Hierarchy, Assets, Console, Inspector, and Game Preview
  panels;
- generic object selection, multi-selection, transform gizmos, live preview,
  commit/cancel, and undo/redo routing;
- a versioned optional editor-package loader with toolbar, Scene-overlay, and
  Inspector extension points plus exclusive viewport-input capture;
- a declarative project-command renderer with typed boolean/float options and
  confirmation for destructive operations.

These facilities do not know what a Pokemon, Autochess board, Route, lawn,
dirt path, bench, or encounter-grass record is.

## Optional package boundary

Reusable feature widgets do not belong to the Engine or a game. The
`phlosion.tile-tools` package in the sibling `PhlosionPackages` monorepo owns
projected cell selection, coordinate/elevation overlays, copy/paste stamps,
prefab cards, ramps, and platform-footprint controls. Phlosion supplies only
the data/action protocol and loads the package named by `editor_packages`.

The generated package DLL is project-local under `.phlosion/packages/`; its
source and Git history remain in `PhlosionPackages`. A project that omits the
declaration gets no tile toolbar, panel, or viewport interception.

## Optional SDL Game input

An SDL-based Game preview can export the separate version-1
[`EditorSdlGameInput`](../src/engine/editor/EditorSdlGameInput.h) callback table.
The host validates its size, layout and required callbacks after the main
plugin contract, then supplies borrowed begin/event/end context for each input
frame. The extension has its own ABI separate from the runtime vtable and
`InputEvent`.
An absent export preserves legacy delivery, while a malformed present export
fails loading. Opted-in previews receive the new route once, without duplicate
legacy delivery.

Context includes window and viewport focus, hover, text editing, Play/Pause and
the actual image rectangle. Games retain action names, bindings, fixed-tick
publication and controller selection. `--game-aspect=16:9` or `21:9` optionally
fits that image to an exact ratio; other layouts keep their existing behavior.
The [game?s exploration course](../../../Games/PokemonCyberpunk/docs/PREVIEW_QUALIFICATION.md#sdl-editor-extension-and-scheduling)
demonstrates gate/rearm policy and once-per-tick input delivery.

Qt translates keyboard and pointer events to the extension's SDL event format
and polls the SDL controller subsystem. The window ID is a logical input
identifier in that host. Pointer coordinates and the viewport rectangle use
physical pixels relative to the embedded Game surface. Plugins can use the
borrowed context to gate input during pause, focus loss, and text editing.

## Optional Scene camera

A project can expose the version-1 [Scene view extension](../src/engine/editor/EditorSceneView.h)
to supply its starting camera and world-space selection bounds. The Qt editor
calls `beginSceneView` after opening each scene. A project that opts in uses the
host's Scene view-projection matrix for drawing and picking. The optional bounds
callback returns the selected object's current world bounds, including authored
placement. Game Preview and asset preview keep their own cameras.

## A game project owns

- scene and game-preview catalogs and all runtime-state transition semantics;
- game-specific hierarchy categories and layout-object `targetKind` values;
- each layout object's transform capabilities, Scene/Game viewport visibility,
  snapping, Inspector copy, and reset language;
- terrain surfaces, prefab combinations, swatches, variants, and the meaning
  of terrain edit operation IDs;
- specialized project commands and their execution, persistence, and status;
- decoding and rendering project-specific prefab and VFX previews;
- project-authored scene files, runtime preview overrides, and their history.

`targetKind` is opaque metadata. Phlosion may display or return it, but the
shell must not compare it to a game-defined string to decide behavior.

## Capability model

`EditorProjectLayoutObject` declares allowed translate, rotate, scale, rename,
reparent, duplicate, delete, suppress, and reset actions. It also declares
which viewport may edit it and optional per-axis translation snapping. This
keeps generic transform code in Phlosion while policy remains with the game.
Terrain-following metadata and the optional grid-coordinate translation editor
are separate declarations: grounding an object never changes its Inspector UI.

Use `EditorProjectLayoutLockTranslationX`, `EditorProjectLayoutLockTranslationY`,
or `EditorProjectLayoutLockTranslationZ` for fixed axes on an otherwise movable
object. The Inspector and gizmo expose the writable axes. A group offset uses
the axes shared by all selected objects. The terminal reports them in
`editable.translation_axes` in X, Y, Z order.

Set `EditorProjectLayoutBatchDelete` alongside `EditorProjectLayoutDelete` on
objects that can participate in an atomic `deleteLayoutObjects` transaction.
The Qt editor enables deletion for a multi-selection when every selected
object publishes both capabilities.

`EditorProjectCommand` describes a project-owned action. Phlosion renders its
name, explanation, fields, confirmation, and button; the plugin interprets the
command ID and performs the transaction. No command-specific request or result
type belongs in the Engine ABI.

## Review gate

An Engine editor change fails the repository boundary review if it adds:

- a game title or title-specific source-format name;
- a comparison against a game-defined `targetKind`;
- a game-specific asset ID, terrain surface, command, or save path;
- game rules encoded in a generic widget.

Game-specific examples may appear in documentation and tests, but executable
Engine code must remain project-neutral.
