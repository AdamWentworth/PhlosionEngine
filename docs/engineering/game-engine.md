# From Game to Game Engine

[Phlosion Engine](../../README.md#engineering-case-studies) · [Try the public sample](../SAMPLE_WALKTHROUGH.md) · [Original extraction](../EXTRACTION_STATUS.md)

**What does a game engine need to know about a chessboard?** Early versions of Phlosion knew how to draw the board, show a battle feed and time the shop between rounds. All of that made sense inside Pokémon Autochess. It made opening an unrelated scene a surprisingly good test of the design.

Today the same Qt editor can pause a board battle or inspect a door in a 3D environment. A third project, small enough to ship with the engine, lets anyone test that separation without installing either game.

<table>
  <tr>
    <td width="50%" valign="top">
      <a href="../assets/readme/qt-autochess-board.png"><img src="../assets/readme/qt-autochess-board.png" alt="A paused six-on-six Autochess battle viewed from above in the Qt editor." width="100%"></a><br>
      <strong>Inspect a battle</strong><br>The editor controls time. The game decides what happens on the next tick.
    </td>
    <td width="50%" valign="top">
      <a href="../assets/readme/qt-outskirt-stand.png"><img src="../assets/readme/qt-outskirt-stand.png" alt="The front door of a roadside building selected in the same editor, with its source mesh visible." width="100%"></a><br>
      <strong>Edit a scene</strong><br>The editor handles selection. The project decides which properties the designer can change.
    </td>
  </tr>
</table>

## Choose what to share

Copying the first game's tools into a second project would have been quick. Every improvement to selection, undo or playback would then need to find its way into both copies. Putting every game's rules inside one editor would create the opposite problem. A new game would require changes to the editor itself.

Phlosion [moved the board, battle feed and shop counters into Autochess](https://github.com/AdamWentworth/PhlosionEngine/commit/e8c9f7b). It kept the underlying drawing tools, frame measurements and playback controls. Each project now supplies a **plugin**, a software module that tells the editor what that project can do.

Consider moving several objects at once. One can slide along the floor. Another can move in all three directions. The [plugin describes the allowed directions](../EDITOR_PROJECT_EXTENSIONS.md#capability-model) for each object. The editor offers the directions they have in common. That one rule works for a board piece, a light or a prop without adding a special case for any of them.

## Give the design a test anyone can run

The [public sample](../SAMPLE_WALKTHROUGH.md#run-a-guarded-edit-without-opening-a-window) has a movable marker. A six-step script checks where it starts, moves it, undoes the move, inspects it, redoes it and inspects it again. The same edit can then be checked outside the editor.

| Check | Observed result |
| --- | --- |
| Undo the move | The marker returned to its starting position. |
| Redo, save and reopen in a new process | The marker kept its new position. |
| Run the original script again | The engine detected the changed position and left the scene file untouched. |
| Build the playable content twice | All eight files matched byte for byte. |

The rejected edit matters when a designer and an automated tool work on the same scene. If the designer moves an object after the tool reads it, the tool must inspect the new position before trying again.

## What does a shared improvement buy?

Opening a scene requires smaller copies of textures for objects seen at a distance. Both graphics APIs needed that work. A [shared image filter](../../src/engine/render/WorldTextureQuality.h) avoids recalculating the same color conversions. Across 108 test cases, all **240,910,840 output bytes** matched the previous implementation.

The practical measure was how long a designer waited for the first scene image. These are the two recorded launches per version on Windows with an RTX 2060 SUPER at 1280 × 720, Medium settings. Each used a fresh editor process with previously compiled graphics programs available.

| [Time to first scene image](../agent-work/lighting-foundation/2026-12-14-editor-startup.md#time-to-first-presentation) | Before | After |
| --- | ---: | ---: |
| Direct3D 12 | 13.62 s, 13.59 s | **8.80 s, 8.94 s** |
| Vulkan | 9.84 s, 10.13 s | **7.26 s, 7.24 s** |

That saved roughly five seconds on Direct3D 12 and three on Vulkan in this scene. Opening the full game also prepares gameplay, so it has a different startup cost. A first install or another project's assets can change both timings.

## The cost of sharing

A change to a shared interface can break both games. Each project records the engine revision it expects. [Compatibility checks](../VERIFICATION.md#checking-both-games) pair the same engine revision with each game, then exercise its own workflows. The public sample catches problems in the common tools. Only a game can tell whether its battle or scene still behaves correctly.

**Explore the implementation** · [Sample plugin](../../examples/public_asset_fixture/FixtureEditorPlugin.cpp) · [Six-step edit](../../examples/public_asset_fixture/marker-edit.json) · [Scene tests](../../tests/CheckSceneEdit.cmake) · [Checks that keep game code separate](../../tests/CheckEngineSemanticBoundary.cmake)
