# Beacon Relay

Beacon Relay is a small original 3D game built on the public engine and editor
contracts. Move with WASD or the arrow keys. Walk to the cyan, amber and violet
beacons in order, then reach the extraction gate. R restarts the run.

## Build and edit

Enable `PHLOSION_BUILD_BEACON_RELAY` in a Qt-enabled engine build, then build
`BeaconRelayProject`, `PhlosionQtEditor` and `PhlosionSceneEdit`. On Windows with
the standard engine preset, run the following commands.

    cmake --preset vs2026 -DPHLOSION_BUILD_BEACON_RELAY=ON
    cmake --build build --config RelWithDebInfo --target BeaconRelayProject PhlosionQtEditor PhlosionSceneEdit

Open `build/beacon-relay/RelWithDebInfo/phlosion.project.json` from the Qt project
picker or pass it to the editor as `--project=<descriptor>`. The prepared project
holds its own editable scene under `scenes/`. Move a beacon along the arena floor.
The edit saves to the layout and supports undo and redo. **Game** runs the same
rules as the standalone player. **Cook & Play** uses the saved route.

The original beacon source is `source/beacon.gltf`. The sample cooker imports one
opaque, static primitive with vertex colors into a standard `.phlo` archive with
a `.phmesh`. The Content Browser can inspect the package and its import metadata.
To replace the beacon in the prepared project, use the following command, then
reopen the project to load the new asset.

    BeaconRelayCook import <beacon.gltf> <project-directory>/content/beacon.phlo

## Package and verify

Rebuild the `BeaconRelayProject` target after editing. It cooks the current scene
into `content/relay.phscene`, including the compiled mesh. Install the package with this command.

    cmake --install build --config RelWithDebInfo --prefix <release-folder> --component BeaconRelayRuntime

Open `BeaconRelay` from that folder. The executable resolves the cooked arena
relative to its installation. Windows uses D3D12 by default. `--api=vulkan`
selects Vulkan. The package needs a suitable graphics driver. Linux also needs
the runtime libraries provided by its distribution or dependency installation.

The qualifier imports the asset again, makes an edit through Qt, checks cancel,
undo and redo, and runs the route in Qt Game. It verifies the Qt export, compares
a second cook, exercises Cook & Play, and completes the edited route using SDL
input in the relocated runtime. It uses a disposable project copy and checks
that a damaged scene archive is rejected.

    python examples/beacon_relay/verify.py --build build --renderer d3d12 --evidence <local-evidence-folder>
    python examples/beacon_relay/verify.py --build build --renderer vulkan --evidence <local-evidence-folder>
