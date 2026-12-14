# Experiment archive

Each directory records a project or milestone at the revision under test.
For today's commands use [Development](../DEVELOPMENT.md) and
[Verification](../VERIFICATION.md). The [history](../VERIFICATION_HISTORY.md)
summarizes the original results.

| Investigation | Where to start |
| --- | --- |
| Original game requirements | [Readiness](cyberpunk-readiness/CHECKPOINT.md) · [Audit](../CYBERPUNK_ENGINE_READINESS.md) |
| Resource and animation foundation | [M1 closure](cyberpunk-m1-closure/ACCEPTANCE.md) · [Scene integration](cyberpunk-m1-integration/ACCEPTANCE.md) |
| Movement and interaction | [Collision](cyberpunk-m2-collision/ACCEPTANCE.md) · [Character](cyberpunk-m2-character/ACCEPTANCE.md) · [Input](cyberpunk-m2-input/ACCEPTANCE.md) · [Exploration](cyberpunk-m2-exploration/ACCEPTANCE.md) |
| Battle and runtime work | [M3 design](m3-completion/DESIGN.md) · [VFX integration](vfx-integration/CHECKPOINT.md) |
| Character frame time | [Surface reuse, 4K coverage and offline mesh trials](character-rendering/2026-12-12-frame-time.md) |
| Furnished interior | [Frame intervals and depth order](lighting-foundation/2026-12-14-frame-pacing.md) · [Props, residents and character preparation](lighting-foundation/2026-12-14-scene-scaling.md) |
| Station rendering | [Visibility, opaque shadow coverage and moving frame times](lighting-foundation/2026-12-12-station-costs.md) |
| Lighting and performance | [Lighting reports](lighting-foundation/) · [Depth reuse measurements](lighting-foundation/DEPTH_REUSE_PERFORMANCE.md) |
| Resource ownership | [Materials](material-ownership/CHECKPOINT.md) · [Model separation](model-separation/CHECKPOINT.md) · [Model preview](model-preview/PLAN.md) |

Start with an acceptance report where available. A plan records intent.
A checkpoint can describe unfinished work that a later result supersedes.
Local artifact paths may require the original machine and private inputs.
Past three-renderer runs include OpenGL, which is now an optional legacy backend.

## Recording results

Record lasting design decisions, qualification summaries, and reproducible
commands here. Keep raw logs, captures, handoff receipts, and one-off job
scripts in the ignored local task artifacts. Reusable verification tools live
in the engine's `tools/` directory.

The [lighting and reflection records](lighting-foundation/COMPLETE_TECHNIQUE.md)
cover renderer integration, tests, and performance measurements. Historical
examples use placeholders for workstation names, device identifiers, and
local evidence directories. Substitute paths and identifiers for your own
environment when adapting those examples.
