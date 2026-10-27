"""Exercise the production native UI blitter and retail TLI coordinate rules."""
from pathlib import Path
import io
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from extract_title_resources import RetailLibrary, native_rect, pack_image
from pal3_pack import parse_pack, SectionType as S
from PIL import Image


class FrontendArtworkTests(unittest.TestCase):
    def test_native_alpha_blitter(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-title-alpha-') as directory:
            exe=Path(directory)/'test.exe'
            result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections',
                '-fdata-sections','-DH1PAL3_NATIVE=1','-DPAL3_INDEXED_MAP=1','-Wall','-Wextra','-Werror',
                '-Wno-attributes','-Wno-pointer-to-int-cast','-I',str(ROOT/'platform'),
                '-I',str(ROOT/'include'),str(ROOT/'tests/frontend_image_test.c'),
                '-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)

    def test_tli_bottom_origin_dds_and_top_origin_tga(self):
        original=Image.new('RGBA',(4,4),(255,0,0,255))
        for y in (2,3):
            for x in range(4):original.putpixel((x,y),(0,255,0,128))
        stream=io.BytesIO();original.save(stream,format='TGA');raw=stream.getvalue()
        # Pillow identifies by contents, while the virtual library suffix
        # determines the original engine's coordinate convention.
        class Archive:
            entries={'ui/uilib/9.tga':None,'ui/uilib/10.dds':None}
            def read(self,name):
                if name=='ui/uilib/ui_opt.tli':
                    return b't_name ui/menu/top.tga\nt_lib 9.tga\nt_orix 0\nt_oriy 0\nt_w 2\nt_h 2\nt_m 0\n#End\nt_name ui/menu/bottom.tga\nt_lib 10.tga\nt_orix 0\nt_oriy 0\nt_w 2\nt_h 2\nt_m 0\n#End'
                return raw
        lib=RetailLibrary(Archive())
        self.assertEqual(lib.read('ui/menu/top.tga').getpixel((0,0)),(255,0,0,255))
        self.assertEqual(lib.read('ui/menu/bottom.tga').getpixel((0,0)),(0,255,0,128))
        self.assertTrue(lib.used['ui/uilib/10.dds']['dds_y_flip'])

    def test_original_proportions_and_alpha8_pack(self):
        self.assertEqual(native_rect((152,0,236,156)),(128,0,107,71))
        image=Image.new('RGBA',(512,432),(240,20,10,127))
        pack=parse_pack(pack_image(image,bytes(32)))
        self.assertEqual(struct.unpack('<6I',pack.section(S.IMAGE_INFO).data),(512,432,1024,512,1,3))
        self.assertEqual(bytes(pack.section(S.IMAGE_ALPHA).data),bytes([127])*(512*432))

if __name__=='__main__':unittest.main()
