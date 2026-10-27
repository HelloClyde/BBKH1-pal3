#!/usr/bin/env python3
"""Prove that licensed PAL3 source content is closed by the runtime manifest.

The report records only names, counts, and hashes.  It never copies commercial
source bytes into the public project tree.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import wave
from collections import Counter, defaultdict
from dataclasses import asdict, dataclass
from pathlib import Path, PurePosixPath
from typing import Iterable, Mapping

from build_assets import (
    ADDITIONAL_ACTOR_CLIPS,
    ADDITIONAL_ACTOR_TEXTURES,
    COMBAT_SFX_NAMES,
    ENTRY_ACTOR,
    ENTRY_AUDIO,
    ENTRY_IMAGE,
    ENTRY_MOVIE,
    ENTRY_SCENE,
    ENTRY_SCRIPT,
    SAILING_ACTOR_ACTION,
    SAILING_ACTOR_ID,
    SCENE_SUBSCENES,
    SKI_ACTOR_SPECS,
    actor_alternate_form_requirement,
    actor_runtime_id,
    apply_script_scene_aliases,
    classify_missing_actor_requirement,
    combat_actor_clip_requirements,
    decode_manifest_actor_entries,
    decode_manifest_file_entries,
    known_retail_actor_noop,
    licensed_sfx_sources,
    portrait_source_path,
    scene_actor_requirements,
    scene_script_actor_requirements,
    script_avatar_names,
    script_string_operands,
)
from pal3_convert import locate_install, locate_lzo
from pal3_formats import (
    CPK_IS_FILE,
    CpkArchive,
    LzoDecoder,
    ScnFile,
    read_sce,
    read_scn,
)
from pal3_gdb import read_combat_database
from pal3_sce import decode_sce


SCHEMA_VERSION = 1
JSON_NAME = "pal3-source-coverage.json"
TEXT_NAME = "pal3-source-coverage.txt"
HARD_ACTOR_REPORT_STATUSES = frozenset({"UNAVAILABLE", "MISSING-PACK"})


@dataclass(frozen=True, order=True)
class Issue:
    category: str
    source: str
    reference: str
    detail: str


@dataclass(frozen=True)
class ScnInventory:
    archive: str
    subscene: str
    declared_archive: str
    scene_name: str
    base_name: str
    role_count: int
    node_count: int

    @property
    def key(self) -> tuple[str, str]:
        return scene_key(self.archive, self.subscene)


def scene_key(scene: str, subscene: str) -> tuple[str, str]:
    return scene.upper(), subscene.casefold()


def registered_scene_keys() -> set[tuple[str, str]]:
    return {
        scene_key(scene, subscene)
        for scene, subscenes in SCENE_SUBSCENES.items()
        for subscene in subscenes
    }


def classify_source_scns(
    records: Mapping[tuple[str, str], ScnInventory],
    registered: set[tuple[str, str]],
    load_targets: set[tuple[str, str]],
) -> tuple[list[dict[str, object]], list[Issue]]:
    """Classify non-runtime SCNs without accepting reachable omissions."""
    issues: list[Issue] = []
    templates: list[dict[str, object]] = []
    actual = set(records)
    for key in sorted(registered - actual):
        issues.append(Issue(
            "missing_registered_scn",
            f"scene/{key[0]}.cpk",
            key[1],
            "SCENE_SUBSCENES registers a source SCN that is not shipped",
        ))
    for key in sorted(load_targets - registered):
        issues.append(Issue(
            "unregistered_load_target",
            "SCE LoadScene",
            f"{key[0]}/{key[1]}",
            "aliased retail script target has no runtime scene pack",
        ))

    for key in sorted(actual - registered):
        record = records[key]
        reference = f"{record.archive}/{record.subscene}"
        consumers = sorted(
            f"{candidate.archive}/{candidate.subscene}"
            for candidate in records.values()
            if candidate.key in registered
            and candidate.declared_archive.casefold()
                == record.declared_archive.casefold()
            and candidate.base_name.casefold() == record.base_name.casefold()
        )
        invalid = False
        if key in load_targets:
            invalid = True
            issues.append(Issue(
                "reachable_unregistered_scn",
                f"scene/{record.archive}.cpk",
                reference,
                "SCN is an aliased LoadScene target but has no runtime pack",
            ))
        if record.role_count:
            invalid = True
            issues.append(Issue(
                "unregistered_scn_has_roles",
                f"scene/{record.archive}.cpk",
                reference,
                f"unregistered SCN contains {record.role_count} role records",
            ))
        if not consumers:
            invalid = True
            issues.append(Issue(
                "orphan_unregistered_scn",
                f"scene/{record.archive}.cpk",
                reference,
                "no registered runtime variant consumes its declared map base",
            ))
        if not invalid:
            templates.append({
                "source": reference,
                "declared_archive": record.declared_archive,
                "scene_name": record.scene_name,
                "base_name": record.base_name,
                "role_count": record.role_count,
                "node_count": record.node_count,
                "runtime_consumers": consumers,
            })
    return templates, issues


def audit_expected_manifest(
    entries: Mapping[str, tuple[int, int, bytes]],
    expected: Mapping[str, int],
    *,
    exact_kinds: Iterable[int] = (),
) -> list[Issue]:
    issues: list[Issue] = []
    by_fold = {path.casefold(): (path, metadata) for path, metadata in entries.items()}
    expected_by_fold = {path.casefold(): (path, kind) for path, kind in expected.items()}
    for folded, (path, kind) in sorted(expected_by_fold.items()):
        observed = by_fold.get(folded)
        if observed is None:
            issues.append(Issue(
                "missing_manifest_resource",
                "manifest.p3m",
                path,
                f"expected kind={kind}",
            ))
            continue
        canonical, metadata = observed
        if metadata[0] != kind:
            issues.append(Issue(
                "manifest_kind_mismatch",
                "manifest.p3m",
                canonical,
                f"expected={kind} actual={metadata[0]}",
            ))
    exact = set(exact_kinds)
    for path, (kind, _size, _digest) in sorted(entries.items()):
        if kind in exact and path.casefold() not in expected_by_fold:
            issues.append(Issue(
                "unexpected_manifest_resource",
                "manifest.p3m",
                path,
                f"kind={kind} is outside the licensed source closure",
            ))
    return issues


def _all_instructions(programs: Mapping[str, object]):
    for scene, program in programs.items():
        for procedure in program.procedures:
            for instruction in procedure.instructions:
                yield scene, procedure.source.proc_id, instruction


def _actor_audit(
    scn_files: Mapping[tuple[str, str], ScnFile],
    programs: Mapping[str, object],
    actor_entries: set[tuple[int, str, str, int, int]],
    base_archive: CpkArchive,
) -> tuple[list[Issue], list[Issue], dict[str, int]]:
    issues: list[Issue] = []
    advisories: list[Issue] = []
    packed = {(actor_id, action.upper()) for actor_id, action, *_ in actor_entries}
    baseline: set[tuple[str, str]] = set()
    required_baseline: set[tuple[str, str]] = set()
    scripted: set[tuple[str, str]] = set()
    for (scene, _subscene), scn in scn_files.items():
        baseline.update(scene_actor_requirements(scn))
        required_baseline.update(
            scene_actor_requirements(scn, include_hidden_actions=False)
        )
        scripted.update(scene_script_actor_requirements(scn, programs[scene]))

    for role_id, action in sorted(baseline | scripted):
        key = (actor_runtime_id(role_id), action.upper())
        reference = f"{role_id}/{action}"
        if key in packed:
            continue
        if known_retail_actor_noop((role_id, action)):
            advisories.append(Issue(
                "retail_actor_noop",
                "licensed basedata",
                reference,
                "retail script names an action with no authored source",
            ))
            continue
        alternate = actor_alternate_form_requirement(
            base_archive.entries, (role_id, action)
        )
        if alternate is not None and alternate in scripted:
            alternate_key = (
                actor_runtime_id(alternate[0]), alternate[1].upper()
            )
            if alternate_key not in packed:
                issues.append(Issue(
                    "missing_alternate_actor_pack",
                    "manifest.p3m",
                    reference,
                    f"licensed alternate {alternate[0]}/{alternate[1]} is absent",
                ))
            else:
                advisories.append(Issue(
                    "alternate_actor_form",
                    "licensed basedata",
                    reference,
                    f"uses authored form {alternate[0]}/{alternate[1]}",
                ))
            continue
        status = classify_missing_actor_requirement(
            (role_id, action), baseline, required_baseline, scripted
        )
        issue = Issue(
            "actor_requirement",
            "licensed scene/SCE",
            reference,
            f"classification={status}; no manifest actor entry",
        )
        if status == "required":
            issues.append(issue)
        else:
            advisories.append(issue)

    expected_fixed = {
        (101, "J01"),
        *(
            (actor_runtime_id(role_id), action.upper())
            for role_id, action in ADDITIONAL_ACTOR_CLIPS
        ),
        *(
            (actor_runtime_id(role_id), texture_action.upper())
            for role_id, _action, _texture, texture_action
            in ADDITIONAL_ACTOR_TEXTURES
        ),
        (SAILING_ACTOR_ID, SAILING_ACTOR_ACTION.upper()),
        *((actor_id, action.upper()) for actor_id, action, *_ in SKI_ACTOR_SPECS),
    }
    combat_database = read_combat_database(
        base_archive.read("cbdata/pal3_softstar.gdb")
    )
    expected_combat = {
        (actor_runtime_id(role_id), action.upper())
        for role_id, action in combat_actor_clip_requirements(
            combat_database, base_archive.entries
        )
    }
    for actor_id, action in sorted((expected_fixed | expected_combat) - packed):
        issues.append(Issue(
            "missing_fixed_actor_pack",
            "manifest.p3m",
            f"{actor_id}/{action}",
            "required exploration/combat actor action is absent",
        ))
    return issues, advisories, {
        "manifest_actor_entries": len(actor_entries),
        "scene_actor_requirements": len(baseline),
        "required_scene_actor_requirements": len(required_baseline),
        "script_actor_requirements": len(scripted),
        "fixed_actor_requirements": len(expected_fixed),
        "combat_actor_requirements": len(expected_combat),
    }


def _actor_report_issues(report_output: Path) -> list[Issue]:
    path = report_output / "scene-legacy-actor-requirements.txt"
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeError) as error:
        return [Issue("missing_actor_report", path.name, path.name, str(error))]
    issues: list[Issue] = []
    for line_number, line in enumerate(lines, start=1):
        fields = line.split()
        statuses = HARD_ACTOR_REPORT_STATUSES.intersection(fields)
        if statuses:
            issues.append(Issue(
                "hard_actor_report_status",
                path.name,
                " ".join(fields[:2]),
                f"line={line_number} status={'+'.join(sorted(statuses))}",
            ))
    return issues


def audit_derived_combo_audio(install: Path, asset_root: Path, report_root: Path,
                             entries):
    """Accept derived audio only with current auxiliary, retail WAV and PCM proof."""
    from audit_completeness import _read_performance_references
    from pal3_combo_audio import performance_sound_reference, mix_cues, pcm_samples, sample_offset
    from pack_audio import AUDIO_SAMPLE_RATE, decode_wave_pcm, encode_audio_pcm
    auxiliary, auxiliary_issues = _read_performance_references(asset_root, entries)
    issues = [Issue('derived_audio_performance', v.source, v.reference, v.detail)
              for v in auxiliary_issues]
    provenance = {'derived_count': 0, 'sources': {}, 'combos': {}}
    if not auxiliary or issues:
        return {}, issues, provenance
    report_path = report_root / 'combo-audio-mix.json'
    try:
        report_raw = report_path.read_bytes()
        report = json.loads(report_raw)
        if (report.get('schema_version'), report.get('sample_rate'), report.get('fps'),
                report.get('per_cue_volume'), report.get('loops'), report.get('explicit_task_stops')) != (1,11025,30,1.0,1,False):
            raise ValueError('unsupported mixed-audio schema/encoding/playback rules')
        if set(report['combos']) != {str(i) for i in range(501,511)}:
            raise ValueError('mixed-audio report must contain exactly combos 501..510')
        references = {}
        for combo in range(501,511):
            name = f'combat/perf{combo}.p3b'
            raw = (asset_root / name).read_bytes()
            identity, frames, cues = performance_sound_reference(raw)
            if identity != combo:
                raise ValueError('performance identity mismatch')
            references[combo] = (raw, frames, cues)
        source_names = {name for _, _, cues in references.values() for _, name in cues}
        if set(report['sources']) != source_names:
            raise ValueError('reported source set differs from actual auxiliary sound references')
        sources = {}
        for name in sorted(source_names):
            path = install / 'snd' / f'{name}.wav'
            raw = path.read_bytes(); pcm = decode_wave_pcm(path)
            detail = report['sources'][name]
            digest = hashlib.sha256(raw).hexdigest()
            if (detail['sha256'], detail['converted_pcm_sha256'], detail['samples']) != (
                    digest, hashlib.sha256(pcm).hexdigest(), len(pcm)//2):
                raise ValueError(f'licensed WAV or conversion differs from mixed-audio source: {name}')
            sources[name] = pcm_samples(pcm)
            provenance['sources'][name] = {'source':f'snd/{name}.wav', 'sha256':digest,
                'converted_pcm_sha256':hashlib.sha256(pcm).hexdigest()}
        expected = {}
        for combo, (aux_raw, frames, cues) in references.items():
            detail = report['combos'][str(combo)]
            relative = f'audio/sfx/cb{combo}.p3w'
            aux_digest = hashlib.sha256(aux_raw).hexdigest()
            if (detail['performance_pack_sha256'], detail['performance_pack_bytes'],
                    detail['performance_frame_count']) != (aux_digest,len(aux_raw),frames):
                raise ValueError(f'mixed-audio report is not bound to the current auxiliary: {combo}')
            cue_path = report_root / 'original-performances' / f'combo-{combo}.json'
            cue_raw = cue_path.read_bytes(); cue = json.loads(cue_raw)
            if (hashlib.sha256(cue_raw).hexdigest() != detail['cue_source_sha256'] or
                    (cue['combo_id'],cue['frame_count'],cue['sounds']) != (combo,frames,cues) or
                    [[v['tick'],v['name']] for v in detail['cues']] != cues):
                raise ValueError(f'original cue report disagrees with the current auxiliary: {combo}')
            # Recreate the PCM, including four-channel arbitration, from the
            # current retail WAVs. Updating only report hashes cannot bless an
            # unrelated output file or stale mixing parameters.
            pcm, mixed = mix_cues(cues,sources,
                minimum_samples=sample_offset(frames,AUDIO_SAMPLE_RATE,30))
            generated = encode_audio_pcm(pcm,loop=False)
            output = (asset_root / relative).read_bytes()
            digest = hashlib.sha256(output).hexdigest()
            if (detail['path'] != relative or detail['bytes'] != len(output) or
                    detail['sha256'] != digest or generated != output or
                    detail['pcm_sha256'] != mixed['pcm_sha256'] or
                    detail['cues'] != mixed['cues'] or
                    entries.get(relative) != (ENTRY_AUDIO,len(output),bytes.fromhex(digest))):
                raise ValueError(f'derived audio/manifest differs from verified retail mix: {combo}')
            expected[relative] = ENTRY_AUDIO
            provenance['combos'][str(combo)] = {'audio_path':relative, 'audio_sha256':digest,
                'performance_path':f'combat/perf{combo}.p3b', 'performance_sha256':aux_digest,
                'frame_count':frames,'cue_count':len(cues),'cue_report_sha256':hashlib.sha256(cue_raw).hexdigest()}
        provenance['derived_count'] = len(expected)
        provenance['mix_report_sha256'] = hashlib.sha256(report_raw).hexdigest()
        return expected, issues, provenance
    except (OSError, UnicodeError, ValueError, KeyError, TypeError, AttributeError, EOFError, wave.Error) as error:
        issues.append(Issue('derived_audio_provenance', report_path.name,
            'audio/sfx/cb501..cb510.p3w', str(error)))
        return {}, issues, provenance


def build_report(
    install: Path,
    decoder: LzoDecoder,
    asset_root: Path,
    report_output: Path,
    *, derived_report_root: Path | None = None,
) -> dict[str, object]:
    issues: list[Issue] = []
    advisories: list[Issue] = []
    manifest_path = asset_root / "manifest.p3m"
    manifest_data = manifest_path.read_bytes()
    entries = decode_manifest_file_entries(manifest_data)
    actor_entries = decode_manifest_actor_entries(manifest_data)
    kind_counts = Counter(kind for kind, _size, _digest in entries.values())

    expected_archives = {name.upper() for name in SCENE_SUBSCENES}
    actual_archives = {
        path.stem.upper() for path in (install / "scene").glob("*.cpk")
        if path.is_file()
    }
    for name in sorted(expected_archives - actual_archives):
        issues.append(Issue(
            "missing_scene_archive", "licensed scene", name,
            "registry archive is not present in the selected installation",
        ))
    for name in sorted(actual_archives - expected_archives):
        issues.append(Issue(
            "unregistered_scene_archive", "licensed scene", name,
            "selected installation contains an unregistered scene CPK",
        ))

    inventory_hash = hashlib.sha256()
    programs: dict[str, object] = {}
    scn_files: dict[tuple[str, str], ScnFile] = {}
    records: dict[tuple[str, str], ScnInventory] = {}
    load_sources: dict[tuple[str, str], list[str]] = defaultdict(list)
    for scene in sorted(expected_archives):
        archive_path = install / "scene" / f"{scene}.cpk"
        archive = CpkArchive(archive_path, decoder)
        sce_name = f"{scene.lower()}.sce"
        sce_data = archive.read(sce_name)
        inventory_hash.update(f"{scene}/{sce_name}\0".encode("ascii"))
        inventory_hash.update(hashlib.sha256(sce_data).digest())
        program = apply_script_scene_aliases(
            scene, decode_sce(read_sce(sce_data))
        )
        programs[scene] = program
        for procedure in program.procedures:
            for instruction in procedure.instructions:
                if instruction.opcode != 63:
                    continue
                target = scene_key(
                    str(instruction.operands[0]),
                    str(instruction.operands[1]),
                )
                load_sources[target].append(
                    f"{scene}/{procedure.source.proc_id}@{instruction.pc}"
                )
        for path, entry in sorted(archive.entries.items()):
            if not path.endswith(".scn") or not entry.flags & CPK_IS_FILE:
                continue
            if "/" in path:
                issues.append(Issue(
                    "nested_scene_source", f"scene/{scene}.cpk", path,
                    "SCN source is outside the supported archive root",
                ))
                continue
            scn_data = archive.read(path)
            inventory_hash.update(f"{scene}/{path}\0".encode("ascii"))
            inventory_hash.update(hashlib.sha256(scn_data).digest())
            scn = read_scn(scn_data)
            key = scene_key(scene, PurePosixPath(path).stem)
            if key in records:
                issues.append(Issue(
                    "duplicate_scene_source", f"scene/{scene}.cpk", path,
                    "case-folded SCN key is duplicated",
                ))
                continue
            records[key] = ScnInventory(
                archive=scene,
                subscene=PurePosixPath(path).stem,
                declared_archive=scn.cpk_name,
                scene_name=scn.scene_name,
                base_name=scn.scene_base_name,
                role_count=len(scn.roles),
                node_count=len(scn.nodes),
            )
            scn_files[key] = scn

    base_archive = CpkArchive(
        install / "basedata" / "basedata.cpk", decoder
    )
    init_data = base_archive.read("init.sce")
    inventory_hash.update(b"INIT/init.sce\0")
    inventory_hash.update(hashlib.sha256(init_data).digest())
    init_program = decode_sce(read_sce(init_data))
    programs["INIT"] = init_program
    init_procedure = next(
        (
            procedure for procedure in init_program.procedures
            if procedure.source.proc_id == 51
        ),
        None,
    )
    init_sequence = [] if init_procedure is None else [
        (instruction.name, tuple(instruction.operands))
        for instruction in init_procedure.instructions
    ]
    required_init = [
        ("Movie", ("pal3op",)),
        ("LoadScene", ("q01", "yn09a")),
        ("Call", (1001,)),
    ]
    required_init_index = 0
    for item in init_sequence:
        if (
            required_init_index < len(required_init)
            and item == required_init[required_init_index]
        ):
            required_init_index += 1
    if required_init_index != len(required_init):
        issues.append(Issue(
            "new_game_entry_changed", "basedata/init.sce", "procedure 51",
            "expected pal3op -> Q01/yn09a -> procedure 1001",
        ))
    bigmap_data = base_archive.read("ui/bigmap/bigmap.sce")
    inventory_hash.update(b"BIGMAP/ui/bigmap/bigmap.sce\0")
    inventory_hash.update(hashlib.sha256(bigmap_data).digest())
    programs["BIGMAP"] = decode_sce(read_sce(bigmap_data))

    registered = registered_scene_keys()
    templates, scn_issues = classify_source_scns(
        records, registered, set(load_sources)
    )
    issues.extend(scn_issues)

    expected: dict[str, int] = {
        **{
            f"scene/{scene}_{subscene}.p3s": ENTRY_SCENE
            for scene, subscenes in SCENE_SUBSCENES.items()
            for subscene in subscenes
        },
        "combat/scene/Z08.p3s": ENTRY_SCENE,
        **{
            f"script/{scene}.p3c": ENTRY_SCRIPT
            for scene in (*SCENE_SUBSCENES, "BIGMAP")
        },
    }

    sfx_names: set[str] = set(COMBAT_SFX_NAMES)
    music_names: set[str] = set()
    movie_names: set[str] = set()
    avatar_names: set[str] = set()
    caption_names: set[str] = set()
    embedded_config_paths: set[str] = set()
    for program in programs.values():
        avatar_names.update(script_avatar_names(program))
        caption_names.update(script_string_operands(program, 86))
        music_names.update(
            name for name in script_string_operands(program, 133)
            if name.casefold() != "none"
        )
        movie_names.update(script_string_operands(program, 115))
        embedded_config_paths.update(script_string_operands(program, 100))
        embedded_config_paths.update(script_string_operands(program, 119))
        for name in script_string_operands(program, 79):
            try:
                sources = licensed_sfx_sources(install, name)
            except (FileNotFoundError, ValueError) as error:
                issues.append(Issue(
                    "missing_sfx_source", "licensed SCE", name, str(error)
                ))
                continue
            sfx_names.update(asset_name for asset_name, _path in sources)

    for name in sorted(sfx_names, key=str.casefold):
        source = install / "snd" / f"{name.casefold()}.wav"
        if not source.is_file():
            issues.append(Issue(
                "missing_sfx_source", "licensed snd", name, str(source)
            ))
        expected[f"audio/sfx/{name.casefold()}.p3w"] = ENTRY_AUDIO

    music_archive = (
        CpkArchive(install / "music" / "music.cpk", decoder)
        if music_names else None
    )
    for name in sorted(music_names, key=str.casefold):
        source = f"music/{name.casefold()}.mp3"
        if music_archive is None or source not in music_archive.entries:
            issues.append(Issue(
                "missing_music_source", "licensed music.cpk", name, source
            ))
        expected[f"audio/music/{name.casefold()}.p3w"] = ENTRY_AUDIO

    movie_archive = (
        CpkArchive(install / "movie" / "movie.cpk", decoder)
        if movie_names else None
    )
    ending_path = install / "movie" / "movie_end.cpk"
    ending_archive = (
        CpkArchive(ending_path, decoder) if ending_path.is_file() else None
    )
    for name in sorted(movie_names, key=str.casefold):
        source = f"movie/{name.casefold()}.bik"
        if not (
            movie_archive is not None and source in movie_archive.entries
        ) and not (
            ending_archive is not None and source in ending_archive.entries
        ):
            issues.append(Issue(
                "missing_movie_source", "licensed movie CPKs", name, source
            ))
        expected[f"movie/{name.casefold()}.p3v"] = ENTRY_MOVIE
        expected[f"audio/movie/{name.casefold()}.p3w"] = ENTRY_AUDIO

    for name in sorted(avatar_names, key=str.casefold):
        try:
            portrait_source_path(base_archive, name)
        except FileNotFoundError as error:
            issues.append(Issue(
                "missing_avatar_source", "licensed basedata.cpk", name,
                str(error),
            ))
        expected[f"ui/portrait/{name}.p3i"] = ENTRY_IMAGE
    for name in sorted(caption_names, key=str.casefold):
        source = f"caption/{name.casefold()}.tga"
        if source not in base_archive.entries:
            issues.append(Issue(
                "missing_caption_source", "licensed basedata.cpk", name,
                source,
            ))
        expected[f"ui/portrait/CAP{name.upper()}.p3i"] = ENTRY_IMAGE
    for source in sorted(embedded_config_paths, key=str.casefold):
        normalized_source = source.replace("\\", "/").strip("/").casefold()
        if normalized_source not in base_archive.entries:
            issues.append(Issue(
                "missing_embedded_config_source", "licensed basedata.cpk",
                source, "SCE Deal/ShowChatRest reference is absent",
            ))

    derived_expected, derived_issues, derived_provenance = audit_derived_combo_audio(
        install, asset_root, derived_report_root or report_output, entries)
    expected.update(derived_expected)
    issues.extend(derived_issues)
    inventory_hash.update(json.dumps(derived_provenance,sort_keys=True).encode('utf-8'))
    issues.extend(audit_expected_manifest(
        entries,
        expected,
        exact_kinds=(ENTRY_SCENE, ENTRY_SCRIPT, ENTRY_AUDIO, ENTRY_MOVIE),
    ))
    actor_issues, actor_advisories, actor_summary = _actor_audit(
        {key: scn_files[key] for key in registered if key in scn_files},
        programs,
        actor_entries,
        base_archive,
    )
    issues.extend(actor_issues)
    advisories.extend(actor_advisories)
    issues.extend(_actor_report_issues(report_output))

    issues = sorted(set(issues))
    advisories = sorted(set(advisories))
    summary: dict[str, int] = {
        "scene_archives": len(actual_archives),
        "source_scn_files": len(records),
        "registered_runtime_scenes": len(registered),
        "shared_base_scn_templates": len(templates),
        "load_scene_targets": len(load_sources),
        "script_modules": len(programs),
        "script_sfx_assets": len(sfx_names),
        "script_music_assets": len(music_names),
        "script_movie_assets": len(movie_names),
        "script_avatar_assets": len(avatar_names),
        "script_caption_assets": len(caption_names),
        "embedded_config_sources": len(embedded_config_paths),
        "manifest_entries": len(entries),
        "manifest_scene_entries": kind_counts[ENTRY_SCENE],
        "manifest_script_entries": kind_counts[ENTRY_SCRIPT],
        "manifest_audio_entries": kind_counts[ENTRY_AUDIO],
        "derived_audio_entries": len(derived_expected),
        "manifest_movie_entries": kind_counts[ENTRY_MOVIE],
        "issue_count": len(issues),
        "advisory_count": len(advisories),
        **actor_summary,
    }
    return {
        "schema_version": SCHEMA_VERSION,
        "status": "clean" if not issues else "issues",
        "manifest_sha256": hashlib.sha256(manifest_data).hexdigest(),
        "source_inventory_sha256": inventory_hash.hexdigest(),
        "summary": summary,
        "derived_audio_provenance": derived_provenance,
        "shared_base_scns": templates,
        "issues": [asdict(issue) for issue in issues],
        "advisories": [asdict(issue) for issue in advisories],
    }


def render_text_report(report: Mapping[str, object]) -> str:
    summary = report["summary"]
    assert isinstance(summary, Mapping)
    lines = [
        "PAL3 LICENSED SOURCE COVERAGE V1",
        f"STATUS={str(report['status']).upper()}",
        f"MANIFEST_SHA256={report['manifest_sha256']}",
        f"SOURCE_INVENTORY_SHA256={report['source_inventory_sha256']}",
    ]
    lines.extend(
        f"{name.upper()}={value}" for name, value in sorted(summary.items())
    )
    lines.append("")
    lines.append("[SHARED_BASE_SCNS]")
    templates = report["shared_base_scns"]
    assert isinstance(templates, list)
    if not templates:
        lines.append("NONE")
    for template in templates:
        assert isinstance(template, Mapping)
        consumers = ",".join(str(value) for value in template["runtime_consumers"])
        lines.append(
            f"{template['source']}\t{template['declared_archive']}/"
            f"{template['base_name']}\t{consumers}"
        )
    for section_name in ("issues", "advisories"):
        lines.append("")
        lines.append(f"[{section_name.upper()}]")
        values = report[section_name]
        assert isinstance(values, list)
        if not values:
            lines.append("NONE")
        for value in values:
            assert isinstance(value, Mapping)
            lines.append(
                f"{value['category']}\t{value['source']}\t"
                f"{value['reference']}\t{value['detail']}"
            )
    return "\n".join(lines) + "\n"


def _write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def write_report(report: Mapping[str, object], output: Path) -> None:
    _write_atomic(
        output / JSON_NAME,
        (json.dumps(
            report, ensure_ascii=False, indent=2, sort_keys=True
        ) + "\n").encode("utf-8"),
    )
    _write_atomic(
        output / TEXT_NAME, render_text_report(report).encode("utf-8")
    )


def verify_existing_report(
    asset_root: Path, report_output: Path
) -> tuple[bool, str]:
    path = report_output / JSON_NAME
    try:
        report = json.loads(path.read_text(encoding="utf-8"))
        manifest_digest = hashlib.sha256(
            (asset_root / "manifest.p3m").read_bytes()
        ).hexdigest()
        if report.get("schema_version") != SCHEMA_VERSION:
            return False, "source coverage schema version is invalid"
        if report.get("status") != "clean":
            return False, "source coverage report is not clean"
        if report.get("manifest_sha256") != manifest_digest:
            return False, "source coverage report does not match manifest.p3m"
        summary = report.get("summary")
        if not isinstance(summary, dict) or summary.get("issue_count") != 0:
            return False, "source coverage summary is invalid"
        derived = report.get('derived_audio_provenance', {})
        if summary.get('derived_audio_entries', 0):
            if derived.get('derived_count') != 10 or set(derived.get('combos', {})) != {str(i) for i in range(501,511)}:
                return False, 'derived audio source proof is incomplete'
            for combo in range(501,511):
                proof = derived['combos'][str(combo)]
                for relative, field in ((f'combat/perf{combo}.p3b','performance_sha256'),
                                        (f'audio/sfx/cb{combo}.p3w','audio_sha256')):
                    if hashlib.sha256((asset_root / relative).read_bytes()).hexdigest() != proof.get(field):
                        return False, f'derived source proof does not match current resource: {relative}'
    except (OSError, UnicodeError, ValueError, AttributeError) as error:
        return False, str(error)
    return True, f"clean manifest_sha256={manifest_digest}"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path)
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--asset-root", type=Path, required=True)
    parser.add_argument("--report-output", type=Path, required=True)
    parser.add_argument("--verify-existing", action="store_true")
    args = parser.parse_args()
    asset_root = args.asset_root.resolve()
    report_output = args.report_output.resolve()
    if args.verify_existing:
        if args.install is not None or args.lzo is not None:
            parser.error("--verify-existing does not accept --install/--lzo")
        valid, detail = verify_existing_report(asset_root, report_output)
        print(f"PAL3 source coverage: status={'clean' if valid else 'issues'}, {detail}")
        return 0 if valid else 2
    if args.install is None:
        parser.error("licensed source audit requires explicit --install")
    install = locate_install(args.install)
    decoder = LzoDecoder(locate_lzo(args.lzo))
    report = build_report(install, decoder, asset_root, report_output)
    write_report(report, report_output)
    summary = report["summary"]
    assert isinstance(summary, dict)
    print(
        "PAL3 source coverage: "
        f"status={report['status']}, archives={summary['scene_archives']}, "
        f"scn={summary['source_scn_files']}, "
        f"runtime={summary['registered_runtime_scenes']}, "
        f"templates={summary['shared_base_scn_templates']}, "
        f"scripts={summary['script_modules']}, "
        f"actors={summary['manifest_actor_entries']}, "
        f"issues={summary['issue_count']}, "
        f"advisories={summary['advisory_count']}, "
        f"json={report_output / JSON_NAME}"
    )
    return 0 if report["status"] == "clean" else 2


if __name__ == "__main__":
    raise SystemExit(main())
