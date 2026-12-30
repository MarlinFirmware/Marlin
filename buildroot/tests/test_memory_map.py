import csv
import tempfile
import unittest
from pathlib import Path

from visualize_memory_map import generate_symbol_changes


class SymbolChangesTest(unittest.TestCase):
  def compare(self, before, after):
    with tempfile.TemporaryDirectory() as directory:
      path = Path(directory) / 'map.changes.csv'
      generate_symbol_changes(before, after, path)
      with path.open(encoding='utf-8', newline='') as report:
        return list(csv.reader(report))

  def test_growth_removal_and_relocation(self):
    before = [
      dict(section='.text', name='moved', size=15, addr=0),
      dict(section='.text', name='gone', size=8),
      dict(section='.bss', name='buffer', size=12),
      dict(section='.bss', name='buffer', size=4),
    ]
    after = [
      dict(section='.text', name='moved', size=15, addr=100),
      dict(section='.bss', name='buffer', size=32),
      dict(section='.rodata', name='lookup<int, char>', size=6),
    ]
    self.assertEqual(self.compare(before, after), [
      ['Memory', 'Before', 'After', 'Delta', 'Name'],
      ['ram', '16', '32', '16', 'buffer'],
      ['flash', '8', '0', '-8', 'gone'],
      ['flash', '0', '6', '6', 'lookup<int, char>'],
    ])

  def test_moving_between_flash_and_ram(self):
    before = [dict(section='.rodata', name='table', size=40)]
    after = [dict(section='.data', name='table', size=40)]
    self.assertEqual(self.compare(before, after)[1:], [
      ['flash', '40', '0', '-40', 'table'],
      ['ram', '0', '40', '40', 'table'],
    ])
    self.assertEqual(len(self.compare(before, before)), 1)
