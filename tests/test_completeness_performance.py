"""Strict manifest -> primary combat -> streamed performance closure."""
from pathlib import Path
import hashlib
import struct
import sys
import tempfile
import unittest
import zlib
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/legacy_assets'))
import audit_completeness as audit
from build_assets import ManifestInput, encode_manifest, ENTRY_COMBAT, ENTRY_SCENE
from pack_asset_bundle import write_asset_bundle, parse_asset_bundle, bundle_path_hash
from pal3_pack import build_pack, parse_pack, SectionPayload, MAGIC_COMBAT, MAGIC_SCENE
from pal3_storage import encode_storage_blob


def performance(combo, frames=2, peak=1, fps=30):
    data=[bytes(frames*16),b'',struct.pack('<6I',1,1,0,0,0,0),b'\xff\xff',b'\xff',b'']
    crc=0
    for i in (0,2,3,4,5):crc=zlib.crc32(data[i],crc)
    info=struct.pack('<8I',combo,fps,frames,peak,1,64,1,crc&0xffffffff)
    sections=[SectionPayload(0x70012,info,1,32)]
    for i,(content,stride) in enumerate(zip(data,(16,1,24,2,1,16)),start=0x70013):
        sections.append(SectionPayload(i,content,len(content)//stride,stride))
    return build_pack(MAGIC_COMBAT,sections,bytes(32))


class PerformanceClosureTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='pal3-closure-')
        self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name);(self.root/'combat').mkdir();(self.root/'scene').mkdir()
        self.rows=[]
        for combo in range(501,511):
            raw=performance(combo);(self.root/f'combat/perf{combo}.p3b').write_bytes(raw)
            self.rows.append((combo,2,1,len(raw)))
        self.scene=build_pack(MAGIC_SCENE,[SectionPayload(0x20001,b'abc'*2048,6144,1)],bytes(32))
        (self.root/'scene/test.p3s').write_bytes(encode_storage_blob(self.scene))
        self.primary()
        write_asset_bundle(self.root,expand_storage=True)

    def primary(self, rows=None, stride=16, count=None):
        rows=self.rows if rows is None else rows
        payload=b''.join(struct.pack('<4I',*row) for row in rows)
        raw=build_pack(MAGIC_COMBAT,[SectionPayload(0x70001,b'base',1,4),
            SectionPayload(0x70011,payload,len(rows) if count is None else count,stride)],bytes(32))
        (self.root/'combat/PAL3.p3b').write_bytes(raw)
        (self.root/'manifest.p3m').write_bytes(encode_manifest([
            ManifestInput(ENTRY_COMBAT,'combat/PAL3.p3b',raw),
            ManifestInput(ENTRY_SCENE,'scene/test.p3s',self.scene)]))

    def report(self):return audit.build_report(self.root,self.root/'reports')
    def categories(self):return {v['category'] for v in self.report()['format_issues']}

    def test_explicit_ten_auxiliary_closure_and_expanded_storage(self):
        report=self.report();self.assertEqual(report['status'],'clean',report)
        self.assertEqual(report['summary']['manifest_entries'],2)
        self.assertEqual(report['summary']['manifest_kind_counts']['combat'],1)
        self.assertEqual(report['summary']['referenced_auxiliary_entries'],10)
        self.assertIn('REFERENCED_AUXILIARY_ENTRIES=10',audit.render_text_report(report))

    def test_index_duplicate_out_of_range_count_and_limits_rejected(self):
        mutations=[]
        for row in ((500,2,1,self.rows[0][3]),(511,2,1,self.rows[0][3]),
                    (502,2,1,self.rows[0][3]),(501,0,1,self.rows[0][3]),
                    (501,3601,1,self.rows[0][3]),(501,2,0,self.rows[0][3]),
                    (501,2,8193,self.rows[0][3]),(501,2,1,2**32-1)):
            mutations.append([row]+self.rows[1:])
        mutations.append(self.rows[:-1])
        for rows in mutations:
            with self.subTest(rows=rows[0]):
                self.primary(rows);self.assertIn('performance_index',self.categories())
                self.assertEqual(self.report()['summary']['referenced_auxiliary_entries'],0)
        self.primary(stride=0);self.assertIn('performance_index',self.categories())

    def test_wrong_info_fields_are_not_whitelisted(self):
        path=self.root/'combat/perf501.p3b'
        for args in ((502,2,1,30),(501,3,1,30),(501,2,2,30),(501,2,1,29)):
            with self.subTest(args=args):
                raw=performance(*args);path.write_bytes(raw)
                rows=list(self.rows);rows[0]=(501,2,1,len(raw));self.primary(rows)
                categories=self.categories();self.assertIn('performance_auxiliary',categories)
                self.assertIn('unmanifested_asset',categories)

    def test_raw_only_crc_and_section_layout(self):
        path=self.root/'combat/perf501.p3b';original=path.read_bytes()
        candidates=[encode_storage_blob(original),original[:-1],original[:-1]+bytes([original[-1]^1])]
        pack=parse_pack(original);bad=build_pack(MAGIC_COMBAT,[SectionPayload(s.type+1 if s.type==0x70018 else s.type,
            bytes(s.data),s.count,s.stride) for s in pack.sections],bytes(32));candidates.append(bad)
        for raw in candidates:
            with self.subTest(length=len(raw)):
                path.write_bytes(raw);rows=list(self.rows);rows[0]=(501,2,1,len(raw));self.primary(rows)
                self.assertTrue({'performance_index','performance_auxiliary'} & self.categories())

    def test_unreferenced_file_rejected_and_fingerprint_changes(self):
        before=audit.input_fingerprint(self.root,self.root/'reports')
        (self.root/'combat/perf999.p3b').write_bytes(performance(999))
        after=audit.input_fingerprint(self.root,self.root/'reports');self.assertNotEqual(before,after)
        write_asset_bundle(self.root,expand_storage=True)
        categories=self.categories();self.assertIn('unmanifested_asset',categories);self.assertIn('bundle_extra_member',categories)

    def test_missing_and_modified_aux_invalidates_cache(self):
        before=audit.input_fingerprint(self.root,self.root/'reports')
        path=self.root/'combat/perf501.p3b';path.write_bytes(path.read_bytes()+b'x')
        self.assertNotEqual(before,audit.input_fingerprint(self.root,self.root/'reports'))
        self.assertIn('performance_auxiliary',self.categories());path.unlink()
        self.assertIn('performance_auxiliary',self.categories())

    def test_bundle_list_and_payload_still_match_exact_bytes(self):
        path=self.root/'PAL3.PAK';data=bytearray(path.read_bytes())
        record=next(r for r in parse_asset_bundle(data) if r[0]==bundle_path_hash('scene/test.p3s'))
        data[record[1]+record[2]-1]^=1;path.write_bytes(data)
        self.assertIn('bundle_payload_mismatch',self.categories())
        self.assertIn('bundle_list_metadata',self.categories())
        write_asset_bundle(self.root,expand_storage=True)
        path=self.root/'PAL3.PAK.LST';lines=path.read_text().splitlines()
        lines[0]=lines[0].rsplit('\t',1)[0]+'\t'+'00'*32;path.write_text('\n'.join(lines)+'\n')
        self.assertIn('bundle_payload_mismatch',self.categories())

    def test_self_consistent_bundle_cannot_override_manifest(self):
        # A new valid pack and a matching LST are still wrong if logical content changed.
        other=build_pack(MAGIC_SCENE,[SectionPayload(0x20001,b'xyz'*2048,6144,1)],bytes(32))
        (self.root/'scene/test.p3s').write_bytes(encode_storage_blob(other))
        write_asset_bundle(self.root,expand_storage=True)
        self.assertIn('sha256_mismatch',self.categories());self.assertIn('bundle_list_metadata',self.categories())

    def test_streamed_auxiliary_cannot_be_wrapped_in_bundle(self):
        path=self.root/'combat/perf501.p3b';raw=path.read_bytes()
        path.write_bytes(encode_storage_blob(raw));write_asset_bundle(self.root)
        path.write_bytes(raw)
        self.assertIn('bundle_auxiliary_storage',self.categories())

    def test_no_fake_manifest_combat_entry(self):
        entries=audit._read_manifest(self.root)[0]
        manifest=[]
        for p,(kind,_,_) in entries.items():
            raw=(self.root/p).read_bytes();raw=audit.decode_storage_blob(raw)
            manifest.append(ManifestInput(kind,p,raw))
        path='combat/perf501.p3b';manifest.append(ManifestInput(ENTRY_COMBAT,path,(self.root/path).read_bytes()))
        (self.root/'manifest.p3m').write_bytes(encode_manifest(manifest))
        self.assertIn('performance_index',self.categories())

if __name__=='__main__':unittest.main()
