"""Derived cb audio must stay within the exact licensed-source closure."""
from pathlib import Path
import contextlib
import hashlib
import io
import json
import struct
import sys
import tempfile
import unittest
import wave
import zlib
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/legacy_assets'))
from tests.test_completeness_performance import performance
from build_assets import ManifestInput, encode_manifest, decode_manifest_file_entries, upsert_manifest_entries, ENTRY_COMBAT, ENTRY_AUDIO
from pal3_pack import build_pack,parse_pack,SectionPayload,MAGIC_COMBAT
from pal3_combo_audio import build as build_audio
from audit_source_coverage import audit_derived_combo_audio, audit_expected_manifest, verify_existing_report

def with_cues(combo,cues):
    pack=parse_pack(performance(combo));sections=[]
    for s in pack.sections:
        data=bytes(s.data)
        if s.type==0x70018:data=b''.join(struct.pack('<I12s',tick,name.encode()) for tick,name in cues)
        sections.append(SectionPayload(s.type,data,len(data)//s.stride,s.stride))
    crc=0
    for i in (1,3,4,5,6):crc=zlib.crc32(sections[i].data,crc)
    info=sections[0].data[:-4]+struct.pack('<I',crc&0xffffffff)
    sections[0]=SectionPayload(0x70012,info,1,32)
    return build_pack(MAGIC_COMBAT,sections,bytes(32))

class SourceComboAudioTests(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory(prefix='pal3-source-audio-');self.addCleanup(temp.cleanup)
        base=Path(temp.name);self.root=base/'assets';self.install=base/'retail';self.reports=base/'reports'
        (self.root/'combat').mkdir(parents=True);(self.install/'snd').mkdir(parents=True)
        (self.reports/'original-performances').mkdir(parents=True)
        self.write_wave(100)
        rows=[]
        for combo in range(501,511):
            cues=[[0,'wd001'],[1,'wd001']];raw=with_cues(combo,cues)
            (self.root/f'combat/perf{combo}.p3b').write_bytes(raw);rows.append((combo,2,1,len(raw)))
            (self.reports/f'original-performances/combo-{combo}.json').write_text(json.dumps(
                {'combo_id':combo,'frame_count':2,'sounds':cues}))
        raw=build_pack(MAGIC_COMBAT,[SectionPayload(0x70011,b''.join(struct.pack('<4I',*r) for r in rows),10,16)],bytes(32))
        (self.root/'combat/PAL3.p3b').write_bytes(raw)
        (self.root/'manifest.p3m').write_bytes(encode_manifest([ManifestInput(ENTRY_COMBAT,'combat/PAL3.p3b',raw)]))
        with contextlib.redirect_stdout(io.StringIO()):
            build_audio(self.install,self.reports/'original-performances',self.root,self.reports/'combo-audio-mix.json')

    def write_wave(self,value):
        with wave.open(str(self.install/'snd/wd001.wav'),'wb') as f:
            f.setnchannels(1);f.setsampwidth(2);f.setframerate(22050);f.writeframes(struct.pack('<800h',*([value]*800)))

    def read_report(self):return json.loads((self.reports/'combo-audio-mix.json').read_text())
    def save_report(self,r):(self.reports/'combo-audio-mix.json').write_text(json.dumps(r))
    def audit(self):
        entries=decode_manifest_file_entries((self.root/'manifest.p3m').read_bytes())
        return audit_derived_combo_audio(self.install,self.root,self.reports,entries)
    def assert_rejected(self):
        expected,issues,_=self.audit();self.assertEqual(expected,{});self.assertTrue(issues)

    def test_verified_current_sources_allow_exactly_ten(self):
        expected,issues,proof=self.audit();self.assertFalse(issues,issues);self.assertEqual(len(expected),10)
        self.assertEqual(proof['derived_count'],10);self.assertEqual(set(proof['sources']),{'wd001'})
        entries=decode_manifest_file_entries((self.root/'manifest.p3m').read_bytes())
        self.assertFalse(audit_expected_manifest(entries,expected,exact_kinds=(ENTRY_AUDIO,)))

    def test_unknown_cb_and_other_audio_still_rejected(self):
        expected,issues,_=self.audit();self.assertFalse(issues)
        entries=decode_manifest_file_entries((self.root/'manifest.p3m').read_bytes())
        for path in ('audio/sfx/cb511.p3w','audio/sfx/unrelated.p3w'):
            extra=dict(entries);extra[path]=entries['audio/sfx/cb501.p3w']
            errors=audit_expected_manifest(extra,expected,exact_kinds=(ENTRY_AUDIO,))
            self.assertEqual([v.category for v in errors],['unexpected_manifest_resource'])

    def test_changed_wav_rejected(self):self.write_wave(200);self.assert_rejected()

    def test_stale_cue_report_rejected(self):
        p=self.reports/'original-performances/combo-501.json';r=json.loads(p.read_text());r['sounds'][0][0]=1;p.write_text(json.dumps(r));self.assert_rejected()

    def test_auxiliary_cues_bound_even_if_report_hash_is_updated(self):
        p=self.root/'combat/perf501.p3b';raw=with_cues(501,[[1,'wd001'],[1,'wd001']]);p.write_bytes(raw)
        r=self.read_report();r['combos']['501']['performance_pack_sha256']=hashlib.sha256(raw).hexdigest();self.save_report(r)
        self.assert_rejected()

    def test_output_cannot_be_blessed_by_changing_report_and_manifest(self):
        p=self.root/'audio/sfx/cb501.p3w';data=bytearray(p.read_bytes());data[-1]^=1;p.write_bytes(data)
        r=self.read_report();r['combos']['501']['sha256']=hashlib.sha256(data).hexdigest();self.save_report(r)
        m=self.root/'manifest.p3m';m.write_bytes(upsert_manifest_entries(m.read_bytes(),[ManifestInput(ENTRY_AUDIO,'audio/sfx/cb501.p3w',bytes(data))]))
        self.assert_rejected()

    def test_missing_provenance_or_bad_auxiliary_rejected(self):
        r=self.read_report();del r['combos']['501']['performance_pack_sha256'];self.save_report(r);self.assert_rejected()
        p=self.root/'combat/perf501.p3b';p.write_bytes(p.read_bytes()[:-1]);self.assert_rejected()

    def test_changed_report_voice_rules_rejected(self):
        r=self.read_report();r['per_cue_volume']=0.5;self.save_report(r);self.assert_rejected()

    def test_cached_source_proof_is_bound_to_aux_and_output(self):
        _,issues,proof=self.audit();self.assertFalse(issues)
        report={'schema_version':1,'status':'clean','manifest_sha256':hashlib.sha256(
            (self.root/'manifest.p3m').read_bytes()).hexdigest(),
            'summary':{'issue_count':0,'derived_audio_entries':10},'derived_audio_provenance':proof}
        (self.reports/'pal3-source-coverage.json').write_text(json.dumps(report))
        self.assertTrue(verify_existing_report(self.root,self.reports)[0])
        for relative in ('combat/perf501.p3b','audio/sfx/cb501.p3w'):
            p=self.root/relative;original=p.read_bytes();changed=bytearray(original);changed[-1]^=1;p.write_bytes(changed)
            self.assertFalse(verify_existing_report(self.root,self.reports)[0]);p.write_bytes(original)

if __name__=='__main__':unittest.main()
