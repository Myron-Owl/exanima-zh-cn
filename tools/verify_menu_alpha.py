"""Verify alpha-cleaned production assets preserve all RGB samples and solid glyphs."""
from pathlib import Path
import hashlib
import json
from PIL import Image
from clean_menu_alpha import self_test

ROOT = Path(__file__).resolve().parents[1]


def main():
    folder = ROOT / 'assets/menu'
    provenance = json.loads((folder / 'ALPHA-CLEANUP.json').read_text(encoding='utf-8'))
    meta = json.loads((folder / 'menu-art.json').read_text(encoding='utf-8'))
    assert provenance['schema'] == 1
    assert provenance['cutoff'] == 31 and provenance['core'] == 128
    assert {row['output'] for row in provenance['images']} == {row['image'] for row in meta['pages']}
    checks = []
    for record in provenance['images']:
        source, target = folder / record['input'], folder / record['output']
        assert source.parent.resolve() == folder.resolve() and target.parent.resolve() == folder.resolve()
        assert hashlib.sha256(source.read_bytes()).hexdigest() == record['input_sha256']
        assert hashlib.sha256(target.read_bytes()).hexdigest() == record['output_sha256']
        with Image.open(source) as original, Image.open(target) as cleaned:
            assert original.mode == cleaned.mode == 'RGBA' and original.size == cleaned.size
            old, new = original.tobytes(), cleaned.tobytes()
        assert all(old[channel::4] == new[channel::4] for channel in range(3))
        old_alpha, new_alpha = old[3::4], new[3::4]
        assert all(a == b for a, b in zip(old_alpha, new_alpha) if a >= 128)
        assert all(b == 0 for a, b in zip(old_alpha, new_alpha) if a <= 31)
        assert all(b <= a for a, b in zip(old_alpha, new_alpha))
        checks.append({'input': record['input'], 'output': record['output'], 'passed': True,
                       'rgb_and_core_alpha_identical': True,
                       'removed_original_low_alpha_pixels': sum(0 < a <= 31 for a in old_alpha)})
    synthetic = self_test(ROOT / 'build/menu-art/alpha-clean-tests')
    report = {'passed': True, 'production_assets': checks,
              'synthetic_cases': synthetic['cases'], 'synthetic_report': synthetic['artifacts']}
    destination = ROOT / 'build/menu-art/alpha-clean-verification.json'
    destination.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
