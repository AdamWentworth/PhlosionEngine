# Testing skinned mesh optimizations

Run [simplify_skinned_glb.py](simplify_skinned_glb.py) offline on a copy
of an exported model. This is a way to compare alternative geometry at an
existing detail level. It leaves the source alone and requires a new output
path. Keep the output separate from published content until the replay and
fit checks pass.

## Setup

Use Python 3 with NumPy and a trusted meshoptimizer 1.0 shared library.
On Windows, start at the engine root with `VCPKG_ROOT` set. To build the
library separately with the engine's baseline, use a fresh directory.

```powershell
$work = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid()))
$baseline = (Get-Content -Raw vcpkg.json | ConvertFrom-Json).'builtin-baseline'
@{ name = 'character-mesh-dev'
   version = '0.1.0'
   'builtin-baseline' = $baseline
   dependencies = @('meshoptimizer')
} | ConvertTo-Json | Set-Content -Encoding Ascii "$work/vcpkg.json"
& "$env:VCPKG_ROOT/vcpkg.exe" install "--x-manifest-root=$work" "--x-install-root=$work/vcpkg_installed" --triplet x64-windows
$env:PHLOSION_MESHOPTIMIZER_LIBRARY = "$work/vcpkg_installed/x64-windows/bin/meshoptimizer.dll"
python -m unittest discover -s tools/character_fidelity -v
```

The environment variable enables the native round trip in the tests.
The tool itself takes the library path explicitly. The December 2026
Windows checks used meshoptimizer 1.0.1. Game builds need no new dependency.

## Plan and run

Use exact, unique node names. Every primitive in each named mesh is
processed. For example, save this array as `plan.json` alongside a model
with a node named `Gameplay fringe`.

```json
[
  { "nodes": ["Gameplay fringe"], "ratio": 0.55, "max_error": 0.01 }
]
```

```powershell
python tools/character_fidelity/simplify_skinned_glb.py source.glb trial.glb --plan plan.json --meshoptimizer $env:PHLOSION_MESHOPTIMIZER_LIBRARY > trial-report.json
```

`ratio` is the target fraction of triangles to **keep** per primitive.
`max_error` limits meshoptimizer's relative error in the attribute-aware
simplification. Neither number bounds animated pixel error. Locked vertices
and the error limit can stop reduction early. The command fails if the plan
would leave every index unchanged. The JSON report records actual counts, error and SHA-256
hashes of the input, output and library.

To try better vertex cache reuse at full detail, use this group instead.

```json
[
  { "nodes": ["Gameplay fringe"], "reorder_triangles": true }
]
```

This mode keeps all vertices in their original order. It verifies the
same oriented triangles including duplicate faces. It changes the order
in which triangles reach the GPU. Check depth ties where faces overlap
and avoid meshes with references to specific triangle numbers. Use
separate groups to reorder one mesh and reduce another.

## Limits

- Use a single embedded GLB 2.0 buffer, embedded images, dense tightly
  packed accessors, core glTF with optional `KHR_materials_ior` and no
  morph targets. Select indexed opaque or masked triangles with one skin
  weight set and up to one UV and one color set. Each selected node needs
  its own mesh and accessors. All its vertices must be indexed.
- After reduction, retained vertices keep their original attributes, including skin slots
  and weights. The reduction considers normal, tangent, UV, color and
  per-joint weight changes. Pieces with too many joint channels for
  the remaining attribute budget are locked. Coincident positions count
  as connected. A face per connected piece and a face at each joint's
  peak influence are protected. These checks cannot guarantee the shape
  of a moving lock of hair or preserve all seams.
- Node, material and skin indices survive. Mesh and accessor numbers,
  triangle order and binary layout can change. Reduction renumbers vertices. Keep cloth sections,
  collision targets and any topology-dependent bindings out of the plan.
  Review references that rely on numeric indices before using a trial.

## Decide with a replay

Reimport the result and confirm the same skeleton, clips, materials,
animated controls and LOD membership. Run the [character checks](../../docs/CHARACTER_RENDERING_ROADMAP.md#pass-1-capture-protocol)
on both models with matched cameras and poses. Compare mask coverage,
silhouette, motion at the switch, shadows and contact. Inspect the worst
differences. Measure ordinary frame times separately with readback disabled.
A smaller file or lower triangle count alone cannot decide the result.
