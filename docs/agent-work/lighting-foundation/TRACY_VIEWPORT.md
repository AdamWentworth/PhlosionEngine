# Tracy viewport pilot

The December 2, 2026 Windows pilot built a separate Qt editor with the Tracy
0.15.0 client. The client listened on localhost with discovery broadcasts,
source transfer, context-switch tracing, and CPU sampling disabled. The
collector and CSV exporter came from the same release. The trial used scoped
CPU events and the renderer's existing GPU timestamp samples.
[Tracy 0.15.0](https://github.com/wolfpld/tracy/releases/tag/v0.15.0)

## Public asset fixture

Each build rendered 240 hidden 640×360 frames from the same project. The
instrumented D3D12 and Vulkan captures reproduced the ordinary build's frame
30 PNG byte for byte. Both traces held 240 viewport frame marks and 238
valid GPU samples.

| Renderer | Renderer initialization (ms) | Viewport frame median (ms) | Viewport frame p99 (ms) | GPU median (ms) |
| --- | ---: | ---: | ---: | ---: |
| D3D12 | 544.253 | 0.295 | 1.932 | 0.080 |
| Vulkan | 392.439 | 0.393 | 1.020 | 0.090 |

The viewport frame series measures time between presentation marks in a
hidden, unpaced run. Startup scopes measure elapsed CPU time. The reported GPU
series uses native backend timestamps and records frame totals.

## Cyberpunk encounter replay

The hidden Qt viewport ran the same 832×468 field-to-battle replay through
late in the first turn on a GeForce GTX 1070. Rendering stayed active
throughout the replay. At frame 1241, each profiled backend reproduced its
own ordinary build's PNG byte for byte. Each trace recorded 1,242 viewport
frame marks and 1,240 GPU samples.

| Renderer | Renderer initialization (ms) | CPU game update p95 (ms) | CPU game draw p95 (ms) | GPU median (ms) | GPU p95 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| D3D12 | 847.683 | 0.198 | 11.491 | 3.798 | 4.321 |
| Vulkan | 496.104 | 0.246 | 12.140 | 3.185 | 3.635 |

The game draw scope includes the preview plugin's rendering work. CPU and GPU
samples overlap. The scene used one machine, resolution, settings profile, and
replay. Repeated runs at shipping resolutions are needed to set budgets.

## Reproduce

Use a separate profiling build, start the collector before launching the
editor, and compare a fixed simulation replay against the ordinary build.
Export CPU zones, frame marks, and plots with `tracy-csvexport`. The baseline
compiler options, raw traces, and capture hashes are in the local
`build/qt-ci-evidence/tracy-pilot` directory.
