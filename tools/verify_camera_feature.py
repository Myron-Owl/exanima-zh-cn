"""Test native camera settings using owned GUI mocks; optional EXE input is read-only."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import subprocess
import uuid
from build_support import ROOT, find_zig, compiler_environment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game-exe', type=Path)
    args = parser.parse_args()
    output = ROOT / 'build/camera-feature/settings-tests'
    output.mkdir(parents=True, exist_ok=True)
    purpose = output / 'PURPOSE.txt'
    if not purpose.exists():
        purpose.write_text('Owned native GUI mock executable and fresh preference fixtures only.\n'
                           'No game execution, UI input, real preference, EXE mutation or deletion.\n'
                           '--game-exe explicitly enables read-only mapping/detection of that file.\n', encoding='utf-8')
    run = output / ('run-' + datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ') + '-' + uuid.uuid4().hex[:8])
    run.mkdir()
    executable = output / 'camera_feature_verify.exe'
    subprocess.run([str(find_zig()), 'cc', '-target', 'x86_64-windows-gnu', '-municode',
                    '-O2', '-Wall', '-Wextra', '-Werror', str(ROOT / 'native/camera_feature_verify.c'),
                    str(ROOT / 'native/camera_preferences.c'), '-lbcrypt', '-o', str(executable)],
                   env=compiler_environment(), check=True)
    command = [str(executable), str(run)]
    if args.game_exe:
        command += ['--detect-exe', str(args.game_exe.resolve())]
    result = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=30)
    (run / 'verification.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    scenarios = [line.removeprefix('CASE ').removesuffix(' PASS') for line in result.stdout.splitlines()
                 if line.startswith('CASE ') and line.endswith(' PASS')]
    report = {'passed': result.returncode == 0, 'cases': len(scenarios), 'scenarios': scenarios,
              'returncode': result.returncode, 'artifacts': str(run),
              'explicit_readonly_exe': str(args.game_exe.resolve()) if args.game_exe else None,
              'game_executed_or_modified': False, 'windows_input_sent': False}
    (run / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    (output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'Camera native GUI verification failed:\n{result.stdout}{result.stderr}')
    assert len(scenarios) == (16 if args.game_exe else 15)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
