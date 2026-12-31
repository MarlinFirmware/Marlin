import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image


SCRIPT = Path(__file__).resolve().parents[1] / 'share/scripts/image_to_tft.py'


class ImageToTftTest(unittest.TestCase):
  def test_palette_transparency(self):
    with tempfile.TemporaryDirectory() as directory:
      source = Path(directory) / 'palette.png'
      target = Path(directory) / 'image.bin'
      image = Image.frombytes('P', (3, 1), bytes([0, 1, 0]))
      image.putpalette([255, 0, 0, 0, 255, 0])
      image.save(source)
      subprocess.run([sys.executable, SCRIPT, source, target, '--transparency'], check=True)
      self.assertEqual(target.read_bytes(), b'\x01\x00\xe0\x07\x01\x00')

  def test_grayscale_cpp(self):
    with tempfile.TemporaryDirectory() as directory:
      source = Path(directory) / 'gray.png'
      target = Path(directory) / 'image.cpp'
      Image.frombytes('L', (3, 1), bytes([0, 128, 255])).save(source)
      subprocess.run([sys.executable, SCRIPT, source, target], check=True)
      self.assertIn('0x0000, 0x8410, 0xFFFF,', target.read_text())
