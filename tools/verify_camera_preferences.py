"""Exercise camera preference transactions using owned files only; no game needed."""
from datetime import datetime, timezone
import json
from pathlib import Path
import subprocess
import uuid
from build_support import ROOT, compiler_environment, find_zig


def main():
    output = ROOT / 'build/camera-feature/preferences'
    output.mkdir(parents=True, exist_ok=True)
    purpose = output / 'PURPOSE.txt'
    if not purpose.exists():
        purpose.write_text(
            'Camera preference verification artifacts only.\n'
            'camera_preferences_verify.exe is built from owned source; run-* directories\n'
            'contain only fresh fixture preferences.ini files and failure-recovery temps.\n'
            'No game, user preference, registry, save, system config or keyboard input is used.\n'
            'Each verification keeps previous runs; there is no cleanup or deletion.\n', encoding='utf-8')
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    run_folder = output / f'run-{stamp}-{uuid.uuid4().hex[:8]}'
    run_folder.mkdir()
    executable = output / 'camera_preferences_verify.exe'
    subprocess.run([str(find_zig()), 'cc', '-target', 'x86_64-windows-gnu', '-municode',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                    str(ROOT / 'native/camera_preferences_verify.c'),
                    str(ROOT / 'native/camera_preferences.c'), '-o', str(executable)],
                   env=compiler_environment(), check=True)
    result = subprocess.run([str(executable), str(run_folder)], capture_output=True,
                            text=True, encoding='utf-8', errors='replace', timeout=30)
    (run_folder / 'verification.log').write_text(result.stdout + result.stderr, encoding='utf-8')
    scenarios = [line.removeprefix('CASE ').removesuffix(' PASS')
                 for line in result.stdout.splitlines() if line.startswith('CASE ') and line.endswith(' PASS')]
    report = {'passed': result.returncode == 0, 'cases': len(scenarios), 'scenarios': scenarios,
              'returncode': result.returncode, 'artifacts': str(run_folder),
              'game_or_user_configuration_modified': False, 'files_deleted': False}
    (run_folder / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    (output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'Camera preferences verification failed:\n{result.stdout}{result.stderr}')
    assert len(scenarios) == 17
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
