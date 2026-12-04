from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def run(log, command, cwd, env=None, expected=0):
    print(log.name, flush=True)
    with log.open('w', encoding='utf-8') as output:
        completed = subprocess.run(command, cwd=cwd, env=env, stdout=output, stderr=subprocess.STDOUT, timeout=240)
    if completed.returncode != expected:
        print('\n'.join(log.read_text(errors='replace').splitlines()[-30:]), flush=True)
        raise RuntimeError(f'{command[0]} exited {completed.returncode}; expected {expected}. See {log}')


def event_script():
    changes = ((1, None, 'Right'), (41, 'Right', 'Up'), (61, 'Up', 'Left'), (71, 'Left', 'Up'),
               (131, 'Up', 'Left'), (191, 'Left', 'Right'), (221, 'Right', 'Up'), (261, 'Up', None))
    events = []
    for frame, released, pressed in changes:
        for key, down in ((released, False), (pressed, True)):
            if key:
                events.append(dict(frame=frame, type='key', key=key, down=down))
    return {'schema': 'phlosion-sdl-replay-v1', 'events': events}


def edit_script():
    original = [2.1, 0, 2.6]
    destination = [2.8, 0, 2.6]
    target = 'relay/beacon-one'
    return {'schema': 'phlosion-scene-transform-script-v1', 'project_id': 'phlosion-beacon-relay', 'scene_id': 'relay/arena',
            'steps': [
                {'frame': 0, 'op': 'expect', 'object': target, 'translation': original},
                {'frame': 1, 'op': 'preview', 'object': target, 'translation': destination},
                {'frame': 2, 'op': 'expect', 'object': target, 'translation': destination},
                {'frame': 3, 'op': 'cancel'},
                {'frame': 4, 'op': 'expect', 'object': target, 'translation': original},
                {'frame': 5, 'op': 'apply', 'object': target, 'translation': destination},
                {'frame': 6, 'op': 'undo'},
                {'frame': 7, 'op': 'expect', 'object': target, 'translation': original},
                {'frame': 8, 'op': 'redo'},
                {'frame': 9, 'op': 'expect', 'object': target, 'translation': destination},
            ]}


def qualify(args):
    build = args.build.resolve()
    evidence = Path(tempfile.mkdtemp(prefix='Beacon Relay ', dir=args.evidence.resolve()))
    print(evidence, flush=True)
    binaries = build / args.configuration if os.name == 'nt' else build
    exemplar = build / 'beacon-relay' / args.configuration
    suffix = '.exe' if os.name == 'nt' else ''
    editor = binaries / 'qt-editor' / ('PhlosionQtEditor' + suffix)
    if not editor.is_file() and os.name != 'nt':
        editor = build / 'qt-editor' / ('PhlosionQtEditor' + suffix)
    scene_edit = binaries / ('PhlosionSceneEdit' + suffix)
    project_root = evidence / 'Work Project'
    shutil.copytree(exemplar, project_root)
    descriptor = project_root / 'phlosion.project.json'
    layout = project_root / 'scenes' / 'relay.scene.json'
    seed_root = Path(__file__).resolve().parent
    shutil.copyfile(seed_root / 'scenes' / 'relay.scene.json', layout)
    baseline = digest(layout)

    build_cooker = project_root / ('BeaconRelayCook' + suffix)
    second_beacon = evidence / 'second-import.phlo'
    source = seed_root / 'source' / 'beacon.gltf'
    prefab = project_root / 'content' / 'beacon.phlo'
    run(evidence / 'import.log', [build_cooker, 'import', source, prefab], evidence)
    run(evidence / 'second-import.log', [build_cooker, 'import', source, second_beacon], evidence)
    assert digest(second_beacon) == digest(prefab)
    run(evidence / 'initial-cook.log', [build_cooker, descriptor, project_root / 'content'], evidence)
    run(evidence / 'validate.log', [scene_edit, f'--project={descriptor}', '--validate-cooked-assets'], evidence)
    run(evidence / 'inspect.log', [scene_edit, f'--project={descriptor}', '--cooked-asset=content/beacon.phlo'], evidence)

    script = evidence / 'edit.json'
    write_json(script, edit_script())
    poses = evidence / 'scene-metrics.json'
    state = evidence / 'qt-state'
    common = [editor, f'--project={descriptor}', '--hidden', f'--renderer={args.renderer}',
              '--viewport-size=640x360', f'--state-directory={state}']
    run(evidence / 'edit.log', [*common, '--frames=12', f'--scene-transform-script={script}',
                               f'--metrics-output={poses}'], evidence)
    assert digest(layout) != baseline
    changed = json.loads(layout.read_text(encoding='utf-8'))
    assert abs(changed['nodes'][1]['components']['transform']['translation'][0] - 2.8) < 0.0001

    cooked = evidence / 'Exported Cook'
    run(evidence / 'qt-cook.log', [*common, '--frames=3', f'--cook-scene-to={cooked}'], evidence)
    run(evidence / 'verify-cook.log', [editor, f'--verify-cook={cooked}'], evidence)
    repeat = evidence / 'Independent Cook'
    run(evidence / 'second-cook.log', [build_cooker, descriptor, repeat], evidence)
    cooker_asset = 'relay.phscene'
    assert digest(cooked / cooker_asset) == digest(repeat / cooker_asset)
    replay = evidence / 'inputs.json'
    write_json(replay, event_script())
    game_frame = evidence / 'qt-game.png'
    game_metrics = evidence / 'qt-game.json'
    game_env = dict(os.environ, PHLOSION_BACKEND_SCREENSHOT_PATH=str(game_frame),
                    PHLOSION_BACKEND_SCREENSHOT_FRAME='270', PHLOSION_BACKEND_SCREENSHOT_DEFER='0')
    run(evidence / 'qt-game.log', [*common, '--frames=274', '--game-preview=arena', '--play-game-preview',
                                   '--game-aspect=16:9', '--fixed-delta=0.016666667', f'--input-replay={replay}',
                                   f'--metrics-output={game_metrics}'], evidence, game_env)
    game_capture = json.loads(game_metrics.read_text(encoding='utf-8'))['capture']
    assert game_capture['game_preview'] == 'arena' and game_capture['game_ticks'] >= 260
    assert game_frame.read_bytes()[:8] == bytes.fromhex('89504e470d0a1a0a')

    capture = evidence / 'qt-standalone'
    run(evidence / 'qt-cook-and-play.log', [*common, '--frames=3', f'--cook-and-capture={capture}', '--cook-manifest'], evidence)
    captured = json.loads(capture.with_suffix('.json').read_text(encoding='utf-8'))
    assert captured['renderer'] == args.renderer and captured['beacon_triangles'] > 0
    assert abs(captured['nodes'][1]['position'][0] - 2.8) < 0.0001
    assert capture.with_suffix('.png').read_bytes()[:8] == bytes.fromhex('89504e470d0a1a0a')

    # Install the executable and its runtime dependencies into a separate tree.
    # Use the actual reviewed Qt cook for the packaged scene.
    stage = evidence / 'Runtime Staging'
    run(evidence / 'install.log', [args.cmake, '--install', build, '--config', args.configuration,
                                   '--prefix', stage, '--component', 'BeaconRelayRuntime'], evidence)
    shutil.copyfile(cooked / cooker_asset, stage / 'content' / cooker_asset)
    release = evidence / 'Relocated Package'
    stage.rename(release)
    assert not any(path.suffix.lower() in {'.gltf', '.glb', '.phlo', '.pdb'} or 'qt6' in path.name.lower()
                   or 'editor' in path.name.lower() or 'cook' in path.name.lower() for path in release.rglob('*'))
    (evidence / 'package-hashes.txt').write_text(''.join(
        f'{digest(path)}  {path.relative_to(release).as_posix()}\n' for path in sorted(release.rglob('*')) if path.is_file()),
        encoding='utf-8')

    working = evidence / 'Empty Working Directory'
    working.mkdir()
    assert not any(working.iterdir())
    if os.name == 'nt':
        assert (release / 'msvcp140.dll').is_file() and (release / 'vcruntime140.dll').is_file()
    runtime = release / ('BeaconRelay' + suffix)
    package_env = {key: value for key, value in os.environ.items()
                   if not key.upper().startswith(('PHLOSION_', 'QT_', 'VCPKG_')) and key.upper() != 'LD_LIBRARY_PATH'}
    if os.name == 'nt':
        windows = Path(os.environ['SystemRoot'])
        package_env['PATH'] = os.pathsep.join(map(str, (windows / 'System32', windows)))
    package_env['PHLOSION_DISABLE_VULKAN_PIPELINE_CACHE'] = '1'
    package_env['PHLOSION_VULKAN_SHADER_DIR'] = str(release / 'shaders' / 'vulkan')
    validation = evidence / 'runtime-validation.json'
    run(evidence / 'runtime-validation.log', [runtime, '--validate-cooked', f'--handshake={validation}'], working, package_env)
    assert abs(json.loads(validation.read_text(encoding='utf-8'))['nodes'][1]['position'][0] - 2.8) < 0.0001

    frame = evidence / 'completed.png'
    played = evidence / 'completed.json'
    package_env.update(PHLOSION_BACKEND_SCREENSHOT_PATH=str(frame), PHLOSION_BACKEND_SCREENSHOT_FRAME='270',
                       PHLOSION_BACKEND_SCREENSHOT_DEFER='0')
    run(evidence / 'play.log', [runtime, '--hidden', f'--api={args.renderer}', '--frames=274', '--width=640', '--height=360',
                               f'--input-replay={replay}', f'--handshake={played}'], working, package_env)
    result = json.loads(played.read_text(encoding='utf-8'))
    assert result['renderer'] == args.renderer and result['complete'] and result['linked'] == 3 and result['gpu']
    assert frame.read_bytes()[:8] == bytes.fromhex('89504e470d0a1a0a')
    assert not any(path.suffix in {'.phscene', '.phlo', '.gltf', '.glb'} for path in working.rglob('*'))

    corrupt = evidence / 'Damaged Content'
    corrupt.mkdir()
    broken = bytearray((release / 'content' / cooker_asset).read_bytes())
    broken[broken.index(b"PHMS", 32)] ^= 255
    (corrupt / cooker_asset).write_bytes(broken)
    run(evidence / 'reject-damage.log', [runtime, '--validate-cooked', f'--cooked-root={corrupt}'], working, package_env, expected=1)
    print(f'PASS {args.renderer} on {result["gpu"]}. Complete relay after {result["seconds"]:.2f} simulation seconds. {evidence}', flush=True)


def main():
    parser = argparse.ArgumentParser(description='Verify the Beacon Relay import/edit/cook/package/play workflow.')
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--evidence', type=Path, required=True)
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--renderer', choices=('d3d12', 'vulkan'), required=True)
    parser.add_argument('--configuration', default='RelWithDebInfo')
    args = parser.parse_args()
    args.evidence.mkdir(parents=True, exist_ok=True)
    qualify(args)


if __name__ == '__main__':
    main()
