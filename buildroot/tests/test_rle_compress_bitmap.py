import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / 'share/scripts/rle_compress_bitmap.py'


class BitmapRleTest(unittest.TestCase):
  def compress(self, data):
    with tempfile.TemporaryDirectory() as directory:
      source = Path(directory) / 'input.h'
      target = Path(directory) / 'output.h'
      source.write_text('const uint8_t custom_start_bmp[] PROGMEM = {\n'
                        + ', '.join(f'0x{b:02X}' for b in data) + '\n};\n')
      target.write_text('unchanged')
      result = subprocess.run([sys.executable, SCRIPT, source, target],
                              capture_output=True, text=True)
      return result, target.read_text()

  def test_extended_run_followed_by_256_bits(self):
    result, output = self.compress([0] * 34 + [255] * 32 + [0])
    self.assertEqual(result.returncode, 0, result.stderr)
    self.assertIn('#define COMPACT_CUSTOM_BOOTSCREEN_EXT', output)
    # Starting bit 0, runs of 272 (FF10), 256 (FF00), and 8 (7).
    self.assertIn('0x0F, 0xF1, 0x0F, 0xF0, 0x07', output)

  def test_unrepresentable_run_keeps_existing_output(self):
    result, output = self.compress([0] * 64)
    self.assertNotEqual(result.returncode, 0)
    self.assertIn('511', result.stderr)
    self.assertEqual(output, 'unchanged')
