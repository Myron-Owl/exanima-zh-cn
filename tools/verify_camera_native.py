"""Verify camera-only body following with owned inert data, not game execution."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from build_support import ROOT,compiler_environment,find_zig


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--game-exe',type=Path,help='Optional reviewed g EXE, read and privately mapped only; never executed.')
    args=parser.parse_args()
    output=ROOT/'build/camera-feature/native'
    output.mkdir(parents=True,exist_ok=True)
    purpose=output/'PURPOSE.txt'
    if not purpose.exists():
        purpose.write_text('Owned camera-native verifier, logs and JSON only. No game process, input, user config or save writes.\n'
                           'Optional --game-exe reads the original file and maps a private copy without executing it.\n',encoding='utf-8')
    program=output/'camera_native_verify.exe'
    subprocess.run([str(find_zig()),'cc','-target','x86_64-windows-gnu','-municode','-O2','-Wall','-Wextra','-Werror',
                    str(ROOT/'native/camera_native_verify.c'),'-lbcrypt','-luser32','-o',str(program)],
                   env=compiler_environment(),check=True)
    result=subprocess.run([str(program)],capture_output=True,text=True,encoding='utf-8',timeout=30)
    (output/'verification.log').write_text(result.stdout+result.stderr,encoding='utf-8')
    if result.returncode: raise RuntimeError(f'Native camera verification failed:\n{result.stdout}{result.stderr}')
    cases=[line[5:-5] for line in result.stdout.splitlines() if line.startswith('CASE ') and line.endswith(' PASS')]
    assert len(cases)==63
    report={'passed':True,'owned_cases':len(cases),'cases':cases,'game_executed':False,'game_configuration_or_input_modified':False,
            'owned_vmt_f0_detour_dispatch_verified':True,'full_update_normal_early_return_covered':True,
            'original_yaw_priority_uses_exact_bytes':True}
    if args.game_exe:
        before=hashlib.sha256(args.game_exe.read_bytes()).hexdigest()
        actual=subprocess.run([str(program),'--game-exe',str(args.game_exe)],capture_output=True,text=True,encoding='utf-8',timeout=30)
        (output/'actual-g-detection.log').write_text(actual.stdout+actual.stderr,encoding='utf-8')
        assert actual.returncode==0,(actual.returncode,actual.stdout,actual.stderr)
        assert hashlib.sha256(args.game_exe.read_bytes()).hexdigest()==before
        report['actual_g_readonly_detection']={'file':str(args.game_exe),'sha256':before,'passed':True,'original_file_unchanged':True}
    (output/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2))


if __name__=='__main__':main()
