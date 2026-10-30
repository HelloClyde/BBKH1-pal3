"""Nested POL textures must resolve beside their model, including spaces."""
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import hashlib
import io
import sys
import unittest
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/legacy_assets'))
from pal3_convert import build_world_map


class Archive:
    def __init__(self, files):
        self.files = files

    def read(self, path):
        if path not in self.files:
            raise FileNotFoundError(path)
        return self.files[path]


class ModelTexturePaths(unittest.TestCase):
    def convert(self, include_texture):
        stream = io.BytesIO()
        Image.new('RGB', (2, 2), (255, 0, 0)).save(stream, format='PNG')
        files = {'effectscn/candle/candle.pol': b'synthetic model'}
        if include_texture:
            files['effectscn/candle/lazhu .dds'] = stream.getvalue()
        archive = Archive(files)
        node = SimpleNamespace(index=0, node_type=16, name='candle/candle.pol',
                               position=(0, 0, 0), rotation_degrees=0)
        material = SimpleNamespace(texture_names=['lazhu .tga'],
                                   use_alpha=False, triangles=[(0, 1, 2)])
        mesh = SimpleNamespace(materials=[material],
            vertices=[(0, 0, 0, 0, 0), (16, 0, 0, 1, 0), (0, 16, 0, 0, 1)])
        with patch('pal3_convert.read_pol', return_value=[mesh]):
            return build_world_map(archive, hashlib.sha256(), [node], archive,
                map_directory='room', map_name='room', include_base=False,
                base_object_directory='effectscn', strict_textures=True)

    def test_nested_texture_keeps_space_and_uses_dds(self):
        triangles, pixels, *_ = self.convert(True)
        self.assertEqual(len(triangles), 1)
        self.assertEqual(set(pixels), {0xf800})

    def test_missing_texture_rejects_instead_of_shipping_checkerboard(self):
        with self.assertRaisesRegex(FileNotFoundError, 'candle/lazhu '):
            self.convert(False)


if __name__ == '__main__':
    unittest.main()
