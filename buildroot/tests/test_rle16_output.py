import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / 'share/scripts/rle16_compress_cpp_image_data.py'


class Rle16OutputTest(unittest.TestCase):
  def check_output(self, pixels, encoded):
    name = f'marlin_logo_{len(pixels)}x1x16'
    source = f'const uint16_t {name}[{len(pixels)}] = {{\n'
    source += ', '.join(f'0x{pixel:04X}' for pixel in pixels) + '\n};\n'
    with tempfile.TemporaryDirectory() as directory:
      raw = Path(directory) / 'raw.cpp'
      dest = Path(directory) / 'compressed.cpp'
      raw.write_text(source)
      subprocess.run([sys.executable, SCRIPT, raw, dest], check=True, capture_output=True)
      output = dest.read_text()

    rows = [', '.join(f'0x{b:02X}' for b in encoded[i:i + 240]) for i in range(0, len(encoded), 240)]
    header = f'// Saves {len(pixels) * 2 - len(encoded)} bytes\nconst uint8_t {name}_rle16[{len(encoded)}] = {{'
    expected = source + '\n' + header + '\n  ' + ',\n  '.join(rows) + '\n};\n'
    self.assertTrue(output.startswith(expected), output)

  def test_literal_and_repeat_boundaries(self):
    for count in (119, 120, 128):
      with self.subTest(count=count):
        pixels = [0xA000 + i for i in range(count)]
        expected = bytes([0x80 | (count - 1)]) + b''.join(p.to_bytes(2, 'big') for p in pixels)
        self.check_output(pixels + [0x1234] * 129, expected + bytes.fromhex('7F 12 34 80 12 34'))

  def test_exactly_one_output_row(self):
    pixels = [p for p in range(80) for _ in range(2)]
    self.check_output(pixels, b''.join(bytes([1, 0, p]) for p in range(80)))
