# Exploration preview ownership

Phlosion supplies [character movement](CHARACTER_CONTROLLER.md),
[collision queries](COLLISION_WORLD.md), [input](INPUT_ACTIONS.md),
[camera rigs](EXPLORATION_CAMERA.md), [audio](AUDIO_MIXER.md) and
[editor extensions](EDITOR_PROJECT_EXTENSIONS.md). A game chooses the
bindings, movement rules, story, artwork and interaction policy.

## What runs here

Use the [Public Asset Fixture](SAMPLE_WALKTHROUGH.md) to exercise a project
plugin, editable scene, game preview and cooked package without a second
checkout. The sample contains geometric shapes. The former exploration
course and the furnished station live in the separate, private
PokemonCyberpunk project.

The engine tests use standalone SDL plugins to check the extension boundary.
After building all targets in the Windows contracts configuration, run the
following command from the engine root.

```powershell
ctest --test-dir build-qt-contracts -C RelWithDebInfo -R "^Phlosion(EngineContracts|SdlExtensionValid|SdlExtensionMalformed|SdlExtensionAbsent|EngineSemanticBoundary)$" --output-on-failure --no-tests=error
```

## What requires a game checkout

PokemonCyberpunk builds `CyberpunkRuntime`, `CyberpunkEditorPlugin`, its
game-specific tests and capture tools. The preview uses the game’s own
content packages. Its `docs/TEST_PLAN.md` describes integration checks on the
[enrolled renderers](RENDERER_POLICY.md). The [placement study](engineering/placement.md)
includes the results of one such test and the public geometry code behind it.
