"""Remove faint alpha noise from an RGBA PNG without changing any RGB sample.

The default output is a new sibling ``<input-stem>-alpha-clean.png``. Existing
files are never overwritten. This tool does not erode, dilate, blur or recolor
the artwork; only its alpha channel passes through a monotone lookup table.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import uuid

from PIL import Image


ROOT = Path(__file__).resolve().parents[1]


def alpha_lut(cutoff: int = 31, core: int = 128) -> list[int]:
    if not 0 <= cutoff < core <= 255:
        raise ValueError('Require 0 <= cutoff < core <= 255.')
    return [0 if value <= cutoff else
            round((value - cutoff) * core / (core - cutoff)) if value < core else
            value for value in range(256)]


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def validate_destination(source: Path, destination: Path) -> None:
    if source.resolve() == destination.resolve():
        raise ValueError('Input and output paths must be different.')
    if destination.exists():
        raise FileExistsError(f'Refusing to overwrite existing output: {destination}')
    if not destination.parent.is_dir():
        raise ValueError(f'Output directory must already exist: {destination.parent}')


def clean_file(source: Path, destination: Path | None = None, *, cutoff: int = 31,
               core: int = 128, report_path: Path | None = None) -> dict:
    source = Path(source)
    destination = (source.with_name(source.stem + '-alpha-clean.png')
                   if destination is None else Path(destination))
    lut = alpha_lut(cutoff, core)
    validate_destination(source, destination)
    if destination.suffix.lower() != '.png':
        raise ValueError('Output must use a .png extension.')
    if report_path is not None:
        report_path = Path(report_path)
        validate_destination(source, report_path)
        if report_path.resolve() == destination.resolve():
            raise ValueError('Report and output paths must be different.')

    original_file = source.read_bytes()
    before_hash = sha256(original_file)
    with Image.open(source) as image:
        if image.format != 'PNG' or image.mode != 'RGBA':
            raise ValueError('Input must be an RGBA PNG; conversion is not performed.')
        image.load()
        dimensions = image.size
        original_pixels = image.tobytes()
        original_alpha = original_pixels[3::4]
        updated = image.copy()
        updated.putalpha(image.getchannel('A').point(lut))
        options = {}
        if image.info.get('icc_profile') is not None:
            options['icc_profile'] = image.info['icc_profile']
        if image.info.get('dpi') is not None:
            options['dpi'] = image.info['dpi']

    # Exclusive creation prevents a race from replacing the input or any other
    # existing file after the initial path check.
    with destination.open('xb') as output:
        updated.save(output, format='PNG', **options)
    with Image.open(destination) as saved:
        saved.load()
        output_dimensions = saved.size
        output_pixels = saved.tobytes()
    output_alpha = output_pixels[3::4]

    rgb_identical = all(original_pixels[channel::4] == output_pixels[channel::4]
                        for channel in range(3))
    core_unchanged = all(new == old for old, new in zip(original_alpha, output_alpha)
                         if old >= core)
    input_hash_after = sha256(source.read_bytes())
    dimensions_identical = output_dimensions == dimensions
    assert rgb_identical and core_unchanged and dimensions_identical
    assert input_hash_after == before_hash
    assert all(new == lut[old] for old, new in zip(original_alpha, output_alpha))

    report = {
        'input': str(source.resolve()), 'output': str(destination.resolve()),
        'cutoff': cutoff, 'core': core, 'size': list(dimensions),
        'dimensions_identical': dimensions_identical,
        'all_rgb_samples_identical': rgb_identical,
        'core_alpha_samples_unchanged': core_unchanged,
        'core_alpha_samples': sum(value >= core for value in original_alpha),
        'new_zero_alpha_pixels': sum(old != 0 and new == 0
                                     for old, new in zip(original_alpha, output_alpha)),
        'removed_low_alpha_pixels': sum(0 < value <= cutoff for value in original_alpha),
        'original_low_alpha_pixels_remaining': sum(0 < old <= cutoff and new != 0
                                                   for old, new in zip(original_alpha, output_alpha)),
        'changed_alpha_pixels': sum(old != new for old, new in zip(original_alpha, output_alpha)),
        # The mapped gray fringe can intentionally contain new low-alpha values.
        # This differs from retaining the original faint background samples.
        'remaining_alpha_1_to_cutoff_pixels': sum(0 < value <= cutoff for value in output_alpha),
        'original_zero_alpha_pixels': original_alpha.count(0),
        'output_zero_alpha_pixels': output_alpha.count(0),
        'input_sha256_before': before_hash, 'input_sha256_after': input_hash_after,
        'input_file_unchanged': input_hash_after == before_hash,
        'output_sha256': sha256(destination.read_bytes()),
        'morphology_or_rgb_editing': False,
    }
    if report_path is not None:
        with report_path.open('x', encoding='utf-8', newline='\n') as report_file:
            report_file.write(json.dumps(report, ensure_ascii=False, indent=2) + '\n')
    return report


def self_test(base: Path) -> dict:
    # Local derived artifacts only; each run has its own directory. No cleanup
    # deletes user data or previous verification results.
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    folder = base / f'run-{stamp}-{uuid.uuid4().hex[:8]}'
    folder.mkdir(parents=True, exist_ok=False)
    alphas = [0, 1, 7, 31, 32, 48, 63, 64, 96, 126, 127, 128, 129, 200, 254, 255]
    pixels = bytes(component for y in range(5) for x, alpha in enumerate(alphas)
                   for component in ((x * 17 + y) % 256,
                                     (255 - x * 11 + y * 7) % 256,
                                     (x * 29 + y * 31) % 256, alpha))
    fixture = folder / 'fixture.png'
    Image.frombytes('RGBA', (len(alphas), 5), pixels).save(fixture)
    before = fixture.read_bytes()
    report = clean_file(fixture, report_path=folder / 'clean-report.json')
    with Image.open(report['output']) as image:
        cleaned = image.tobytes()
    lut = alpha_lut()
    checks = {
        'transparent_noise_removed': all(cleaned[index * 4 + 3] == 0
                                         for index in range(80)
                                         if 0 < pixels[index * 4 + 3] <= 31),
        'one_pixel_core_strokes_preserved': all(cleaned[index * 4 + 3] == pixels[index * 4 + 3]
                                               for index in range(80)
                                               if pixels[index * 4 + 3] >= 128),
        'gray_edge_lut_monotone': all(left <= right for left, right in zip(lut, lut[1:])),
        'alpha_never_increases': all(new <= old for old, new in enumerate(lut)),
        'gray_edge_endpoint_values': lut[31] == 0 and lut[32] == 1 and lut[127] == 127 and lut[128] == 128,
        'all_different_rgb_samples_unchanged': all(pixels[channel::4] == cleaned[channel::4]
                                                  for channel in range(3)),
        'input_bytes_unchanged': fixture.read_bytes() == before,
        'dimensions_unchanged': report['dimensions_identical'],
        'original_low_alpha_background_fully_removed': report['original_low_alpha_pixels_remaining'] == 0,
        'valid_extreme_parameters': alpha_lut(0, 1) == list(range(256)) and
                                  alpha_lut(254, 255) == [0] * 255 + [255],
    }
    for name, output in [('same_path_rejected', fixture),
                         ('existing_output_rejected', Path(report['output']))]:
        try:
            clean_file(fixture, output)
        except (ValueError, FileExistsError):
            checks[name] = True
        else:
            checks[name] = False
    checks['rejected_attempts_preserve_input'] = fixture.read_bytes() == before
    for cutoff, core in ((-1, 128), (128, 128), (31, 256), (32, 31)):
        try:
            alpha_lut(cutoff, core)
        except ValueError:
            continue
        raise AssertionError('Invalid LUT parameters accepted.')
    checks['invalid_parameters_rejected'] = True
    assert all(checks.values()), checks
    result = {'passed': True, 'cases': len(checks), 'checks': checks,
              'artifacts': str(folder.resolve()), 'sample_report': report}
    (folder / 'verification.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n',
                                               encoding='utf-8')
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', nargs='?', type=Path, help='Existing RGBA PNG (never modified).')
    parser.add_argument('output', nargs='?', type=Path, help='New PNG path; default is a sibling -alpha-clean.png.')
    parser.add_argument('--cutoff', type=int, default=31, help='Alpha <= cutoff becomes zero (default: 31).')
    parser.add_argument('--core', type=int, default=128, help='Alpha >= core is unchanged (default: 128).')
    parser.add_argument('--report', type=Path, help='Optional new JSON report path (never overwrites).')
    parser.add_argument('--self-test', action='store_true', help='Run synthetic alpha and preservation checks.')
    parser.add_argument('--test-dir', type=Path, default=ROOT / 'build/menu-art/alpha-clean-tests',
                        help='Parent directory for unique self-test artifacts.')
    args = parser.parse_args()
    try:
        if args.self_test:
            if args.input is not None or args.output is not None or args.report is not None:
                raise ValueError('--self-test does not accept input, output or --report.')
            result = self_test(args.test_dir)
        else:
            if args.input is None:
                raise ValueError('Supply an input RGBA PNG or use --self-test.')
            result = clean_file(args.input, args.output, cutoff=args.cutoff, core=args.core,
                                report_path=args.report)
    except (OSError, ValueError) as error:
        parser.exit(1, f'Alpha cleanup failed: {error}\n')
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
