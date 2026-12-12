# Future plans

This page separates proposals from features that can be used today.
The [documentation index](README.md) lists supported workflows and
[product direction](PRODUCT_DIRECTION.md) preserves the broader options
discussed in November. The milestone numbers below belong to the editor.
The historical game readiness audit used its own numbering.

## Editor and authoring

| Area | Available today | Work still to prove |
| --- | --- | --- |
| Project editing | [Scene transactions](EDITOR_ARCHITECTURE.md#scene-transactions), undo, transforms, Landscape plans and portable palettes in supporting adapters | Complete the same workflow in an independent project with different game rules |
| Static assets | [Import glTF](DEVELOPMENT.md#import-a-static-model), check a cooked asset, run the public fixture | General reimport, dependency updates and equivalent packaged playback |
| Character assets | [Model import and pose sampling](GLTF_SCENE_ASSETS.md), skinned detail, animated material inspection and opt-in motion tests | Repeatable skeletal publication and reimport with measured field and battle budgets |
| Automation | [Scene tools](../tools/scene_mcp/README.md) use project-owned validation and revision checks | Agent proposals, review and reproducible generation records |

M0 delivered a viewer and M1 introduced safe scene edits. The following
goals describe the scope of later milestones. Some components already
exist. Use the linked contracts above to check the supported subset.

### M2: Forge and asset registry

Expose import state, dependencies, deterministic cook results, thumbnails,
provenance, validation, hot reload, and visual baselines through reusable
Engine services. Source-specific import recipes remain game or plugin owned.

### M3: Vault packaging

Build `.phv` vaults and prove that loose and vault-mounted resources produce
identical asset hashes and fixed editor/game captures.

### M4: Local agent

Run a local language model out of process. The agent queries editor state and
submits typed transaction proposals through the same command bus used by human
editing. All changes remain inspectable, rejectable, and undoable.

A proposed agent would submit reviewable transactions and record its
inputs, tool calls, model identity, hashes, validation and undo operation.
Provider choices in the product evaluation remain open.

### M5: Local asset studio

Add provider-neutral adapters for local ComfyUI, Blender, audio, and later 3D
generation workflows. Generated candidates retain model, workflow, prompt,
seed, input, license, and output provenance before Forge accepts them.

### M6: Generic-engine proof

Open a second small original project and complete the same import, edit, cook,
package, and play loop without adding a game-specific runtime format or
forking the editor.

## Assets and distribution

The [asset architecture](PHLOSION_ASSET_ARCHITECTURE.md#implemented-subset)
identifies shipped containers and readers. Its proposed format families
and Vault packaging each need a working consumer and validation against
loose assets. The original Route 1 goals are a migration example.

## Character review

Review the [rendered gust](CHARACTER_RENDERING_ROADMAP.md#rendered-gust-and-recovery)
during the existing send-out at normal speed. Compare the silhouette at
the detail switch (tick 1024), peak image difference (1041) and recovery
(1091–1110). The numerical comparison still shows a small difference
after the guide tips settle. Check the hair edges against the moving head
and collar before changing damping or promoting the trial.
The game owns asset selection, costume fit and the approved default model.
