# One Play button, two games and a five-second load

[Phlosion Engine](../../README.md) · [Qt playback code](../../src/engine/editor/qt/QtGamePreview.cpp) · [Project interface](../../src/engine/editor/EditorProjectPlugin.h)

Imagine starting an Autochess battle in the editor. It takes five seconds to load and present the first frame. If the next update treats those seconds as gameplay, the battle owes **300 simulation ticks**. By the time you can press Pause, you may have missed the move you came to inspect.

Now imagine the same delay in a battle that is already running. Dropping those seconds would put the simulation behind. How can one editor tell the two cases apart?

## Where the game ends

Phlosion [started inside Pokémon Autochess](../EXTRACTION_STATUS.md). The engine once contained the board renderer, battle feed and even timing counters for the shop and combat. Those systems [moved into the game](https://github.com/AdamWentworth/PhlosionEngine/commit/e8c9f7b). How much does the editor still need to know to advance a battle by one tick?

For a paused live preview, **Step** calls `fixedUpdateGamePreview` once with 1/60 of a second. The [Autochess plugin](https://github.com/AdamWentworth/PokemonAutochess/blob/36c8fb563c1b62d16e80d75e6aa3f58b4c92c101/tools/PokemonAutochessEditorProject.cpp#L779-L793) passes that time to its runtime during a match. Pokémon Cyberpunk can use the same call to advance weather, move the player or start an encounter. The editor never has to ask whose turn it is.

## Which seconds count?

The [clock test](../../tests/TestEditorGamePreviewClock.cpp) supplies timestamps directly. It can simulate a long load without making the test wait.

| Time on the test clock | What happens | Time added to gameplay |
| ---: | --- | ---: |
| 30.000 s | Press Play after editing | 0 |
| 35.000 s | First frame reaches the screen | 0 |
| 35.004 s | Begin the next frame | 4 ms |
| 37.504 s | An ordinary frame runs slowly | 2.5 s |

The [preview clock](../../src/engine/editor/EditorGamePreviewClock.h) waits for the first successful presentation. Once play is underway, it keeps elapsed time even if a frame takes seconds.

That last interval produces 150 ticks at 60 Hz. The Qt update loop runs at most **120 ticks per update**. With no pause or reset, the remaining 30 ticks carry over. This gives the editor a chance to draw again during catch-up. Pausing and resuming starts a fresh interval, so time spent studying the board stays out of the battle.

## What if the world changes on tick one?

At Outskirt Stand, a player can trigger a battle while the editor is advancing the field. Suppose the first tick of a catch-up loop starts the encounter. Spending the remaining field time in the new battle could skip its opening.

The Cyberpunk plugin raises a one-time reset when it enters or leaves the encounter. After each tick, Qt asks the plugin to `consumeGamePreviewTimeReset()`. On a reset, Qt clears the accumulated time, exits the loop and waits for the first presentation of the new view. The plugin makes the decision. The same clock handles both transitions.

## A replay has a different kind of Step

In a recorded input review, Step consumes one recorded frame. A frame can itself contain a pause. The [Qt replay test](../../tests/TestQtSdlGameInput.cpp) presses a movement key, pauses and releases it, then resumes. **Three recorded frames produce two simulation ticks.** The test also checks that the next live session accepts fresh keyboard input.

## Run the checks

After [building the sample](../../README.md#run-the-public-sample), run this command from the repository root. It needs neither game's assets.

```powershell
ctest --test-dir build-qt-contracts -C RelWithDebInfo -R "^Phlosion(EngineContracts|QtGameInputContracts|EngineSemanticBoundary)$" --output-on-failure --no-tests=error
```

The tests cover clock transitions, replay input and the [boundary between engine and game code](../../tests/CheckEngineSemanticBoundary.cmake). The [sample plugin](../../examples/public_asset_fixture/FixtureEditorPlugin.cpp) lets you try Play, Pause and Step with a movable marker. Checking the outcome of a battle belongs to [each game’s own tests](../VERIFICATION.md#checking-both-games).
