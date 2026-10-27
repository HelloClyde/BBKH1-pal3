"""Bake retail combo sound cues into one H1 stream with original 4-voice arbitration.

Cues come from the original scheduler, not rounded authored task starts. Audio
sources are the user's installed snd/*.wav, converted by the existing PCM path.
No executable or licensed samples are embedded in this script.
"""
from __future__ import annotations

import argparse
import array
import hashlib
import json
import re
import sys
import struct
from pathlib import Path

from pack_audio import AUDIO_SAMPLE_RATE, decode_wave_pcm, encode_audio_pcm
from pal3_pack import MAGIC_COMBAT, parse_pack


def performance_sound_reference(raw: bytes):
    """Read the actual streamed auxiliary's frame count and ordered cues."""
    pack = parse_pack(raw, MAGIC_COMBAT)
    info = pack.section(0x70012)
    sounds = pack.section(0x70018)
    if (info.count, info.stride, info.size) != (1, 32, 32) or sounds.stride != 16:
        raise ValueError('invalid performance audio reference layout')
    values = struct.unpack('<8I', info.data)
    if values[1] != 30 or not 1 <= values[2] <= 3600:
        raise ValueError('invalid performance audio fps/frame count')
    cues = []
    for tick, name in struct.iter_unpack('<I12s', sounds.data):
        if name[-1] or not name[0] or tick >= values[2]:
            raise ValueError('invalid performance cue bounds/name')
        name = name.split(b'\0', 1)[0].decode('ascii')
        if not re.fullmatch(r'[a-z0-9]+', name) or (cues and tick < cues[-1][0]):
            raise ValueError('invalid performance cue name/order')
        cues.append([tick, name])
    return values[0], values[2], cues


def pcm_samples(pcm: bytes) -> array.array:
    if len(pcm) % 2:
        raise ValueError('unaligned signed 16-bit PCM')
    result = array.array('h')
    result.frombytes(pcm)
    if sys.byteorder != 'little':
        result.byteswap()
    return result


def sample_offset(tick: int, rate: int, fps: int) -> int:
    if type(tick) is not int or tick < 0 or rate <= 0 or fps <= 0:
        raise ValueError('invalid scheduler tick/rate')
    return (tick * rate + fps // 2) // fps


def mix_cues(cues, sources, *, sample_rate=AUDIO_SAMPLE_RATE, fps=30,
             minimum_samples=0):
    """Return saturated mono PCM and auditable original playback decisions.

    SoundMgr 0x53dfb0 keeps 32 resource nodes. It reuses the first matching node
    only when that node is not playing; a still playing same-name cue gets a
    distinct node. gbAudioManager 0x10001a10 owns four 2D channels: empty slot,
    first completed slot, then oldest attachment. Replaying an attached node
    does not update its attachment age (0x1000297d..298a).
    """
    if type(minimum_samples) is not int or minimum_samples < 0:
        raise ValueError('invalid minimum length')
    nodes, channels, voices = [], [None] * 4, []
    cache_cursor = attachment_sequence = cache_replacements = 0
    previous_tick = -1
    for cue_index, cue in enumerate(cues):
        if not isinstance(cue, (list, tuple)) or len(cue) != 2:
            raise ValueError('cue must be [real_tick, sound_name]')
        tick, name = cue
        start = sample_offset(tick, sample_rate, fps)
        if tick < previous_tick:
            raise ValueError('sound cues must retain original scheduler order')
        previous_tick = tick
        if not isinstance(name, str) or not re.fullmatch(r'[a-z0-9_]+', name):
            raise ValueError('unsafe sound name')
        if name not in sources or not len(sources[name]):
            raise ValueError(f'missing/empty PCM source: {name}')
        node = next((n for n in nodes if n['name'] == name), None)
        if node is None or (node['voice'] is not None and node['voice']['end'] > start):
            node = dict(name=name, channel=None, voice=None)
            if len(nodes) < 32:
                nodes.append(node)
            else:
                old = nodes[cache_cursor]
                if old['channel'] is not None:
                    channel = old['channel']
                    if old['voice'] is not None and old['voice']['end'] > start:
                        old['voice']['end'] = start
                        old['voice']['stop_reason'] = 'resource-cache-replacement'
                    channels[channel] = None
                nodes[cache_cursor] = node
                cache_cursor = (cache_cursor + 1) % 32
                cache_replacements += 1
        if node['channel'] is None:
            channel = next((i for i, value in enumerate(channels) if value is None), None)
            if channel is None:
                channel = next((i for i, value in enumerate(channels)
                                if value['voice']['end'] <= start), None)
            if channel is None:
                channel = min(range(4), key=lambda i: channels[i]['attachment'])
            old = channels[channel]
            if old is not None:
                if old['voice']['end'] > start:
                    old['voice']['end'] = start
                    old['voice']['stop_reason'] = 'four-voice-oldest-attachment'
                old['channel'] = None
            attachment_sequence += 1
            node['channel'] = channel
            node['attachment'] = attachment_sequence
            channels[channel] = node
        voice = dict(cue_index=cue_index, tick=tick, name=name, start=start,
                     end=start + len(sources[name]), source_samples=len(sources[name]),
                     channel=node['channel'], attachment=node['attachment'],
                     volume=1.0, loops=1, stop_reason='source-end')
        node['voice'] = voice
        voices.append(voice)
    length = max([minimum_samples] + [v['end'] for v in voices])
    mix = array.array('q', [0]) * length
    activity = array.array('i', [0]) * (length + 1)
    for voice in voices:
        start, end = voice['start'], voice['end']
        if end <= start:
            continue
        activity[start] += 1
        activity[end] -= 1
        for at, sample in enumerate(sources[voice['name']][:end-start], start):
            mix[at] += int(sample)
    output = array.array('h')
    clipped = peak = current = maximum = 0
    for at, sample in enumerate(mix):
        current += activity[at]
        maximum = max(maximum, current)
        peak = max(peak, abs(sample))
        clipped += sample < -32768 or sample > 32767
        output.append(max(-32768, min(32767, sample)))
    if sys.byteorder != 'little':
        output.byteswap()
    return output.tobytes(), dict(cues=voices, samples=length,
        maximum_simultaneous_voices=maximum, peak_before_saturation=peak,
        resource_nodes=len(nodes), resource_cache_replacements=cache_replacements,
        clipped_samples=clipped, pcm_sha256=hashlib.sha256(output.tobytes()).hexdigest())


def build(install: Path, performances: Path, output: Path, report_path: Path):
    import build_assets as assets
    inputs = []
    for combo_id in range(501, 511):
        path = performances / f'combo-{combo_id}.json'
        raw = path.read_bytes()
        report = json.loads(raw)
        if report['combo_id'] != combo_id or not report['sounds']:
            raise ValueError(f'bad original performance report {path}')
        inputs.append((path, raw, report))
    names = sorted({name for _, _, report in inputs for _, name in report['sounds']})
    sources, source_report = {}, {}
    for name in names:
        if not re.fullmatch(r'[a-z0-9_]+', name):
            raise ValueError(f'unsafe source name {name!r}')
        path = install / 'snd' / f'{name}.wav'
        raw = path.read_bytes()
        pcm = decode_wave_pcm(path)
        sources[name] = pcm_samples(pcm)
        source_report[name] = dict(path=str(path), sha256=hashlib.sha256(raw).hexdigest(),
            converted_pcm_sha256=hashlib.sha256(pcm).hexdigest(), samples=len(pcm)//2)
    pending, combo_reports = [], {}
    for path, raw, report in inputs:
        combo_id = report['combo_id']
        performance_path = output / f'combat/perf{combo_id}.p3b'
        performance_raw = performance_path.read_bytes()
        reference = performance_sound_reference(performance_raw)
        if reference != (combo_id, report['frame_count'], report['sounds']):
            raise ValueError(f'cue report differs from current performance auxiliary: {combo_id}')
        pcm, details = mix_cues(report['sounds'], sources,
            minimum_samples=sample_offset(report['frame_count'], AUDIO_SAMPLE_RATE, 30))
        packed = encode_audio_pcm(pcm, loop=False)
        relative = f'audio/sfx/cb{combo_id}.p3w'
        pending.append(assets.ManifestInput(assets.ENTRY_AUDIO, relative, packed))
        details.update(path=relative, cue_source=str(path),
            performance_pack_sha256=hashlib.sha256(performance_raw).hexdigest(),
            performance_pack_bytes=len(performance_raw),
            performance_frame_count=report['frame_count'],
            cue_source_sha256=hashlib.sha256(raw).hexdigest(),
            sha256=hashlib.sha256(packed).hexdigest(), bytes=len(packed),
            performance_samples=sample_offset(report['frame_count'], AUDIO_SAMPLE_RATE, 30))
        last_frame = sample_offset(report['frame_count'] - 1, AUDIO_SAMPLE_RATE, 30)
        source_end = max(voice['end'] for voice in details['cues'])
        details.update(last_performance_frame_sample=last_frame,
            source_end_sample=source_end,
            tail_after_last_frame_samples=max(0, source_end-last_frame),
            tail_after_runtime_duration_samples=max(0, source_end-details['performance_samples']))
        combo_reports[str(combo_id)] = details
        print(f'cb{combo_id}: {len(details["cues"])} cues, '
              f'{len(pcm)//2} samples, {details["maximum_simultaneous_voices"]} voices',flush=True)
    # Reports are produced by another worker. Never publish a mixture of their
    # old and new scheduler results; source changes require a clean rerun.
    for path, raw, _ in inputs:
        if path.read_bytes() != raw:
            raise RuntimeError(f'performance changed during audio conversion: {path}')
    for combo, detail in combo_reports.items():
        current = (output / f'combat/perf{combo}.p3b').read_bytes()
        if hashlib.sha256(current).hexdigest() != detail['performance_pack_sha256']:
            raise RuntimeError(f'performance auxiliary changed during audio conversion: {combo}')
    for entry in pending:
        assets.write_atomic(output / entry.relative_path, entry.data)
    latest = (output / 'manifest.p3m').read_bytes()
    updated = assets.upsert_manifest_entries(latest, pending)
    assets.write_atomic(output / 'manifest.p3m', updated)
    result = dict(schema_version=1, sample_rate=AUDIO_SAMPLE_RATE, fps=30,
        arbitration='retail four 2D channels and 32 SoundMgr nodes',
        per_cue_volume=1.0, loops=1, explicit_task_stops=False,
        saturation='signed PCM16; no normalization or invented gain',
        sources=source_report, combos=combo_reports)
    report_path.parent.mkdir(parents=True, exist_ok=True)
    assets.write_atomic(report_path, (json.dumps(result, ensure_ascii=False, indent=2)+'\n').encode('utf-8'))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install', type=Path,
        default=Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3'))
    parser.add_argument('--performances', type=Path, default=Path('build/reports/original-performances'))
    parser.add_argument('--output', type=Path, default=Path('build/resources/PAL3'))
    parser.add_argument('--report', type=Path, default=Path('build/reports/combo-audio-mix.json'))
    args = parser.parse_args()
    build(args.install, args.performances, args.output, args.report)


if __name__ == '__main__':
    main()
