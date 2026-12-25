import tempfile
import unittest
from pathlib import Path

from languageImport import read_source


class LanguageImportTest(unittest.TestCase):
  def test_optional_utf8_signature(self):
    inputs = {
      'language_fr.csv': '"name","fr French"\n"MSG_BACK","Retour"\n',
      'language_fr.json': '{"narrow":{"MSG_BACK":"Retour"}}',
      'todo_fr.json': '{"language":"fr","strings":[{"section":"narrow","name":"MSG_BACK","text":"Retour"}]}',
    }
    with tempfile.TemporaryDirectory() as directory:
      for name, text in inputs.items():
        for encoding in ('utf-8', 'utf-8-sig'):
          with self.subTest(name=name, encoding=encoding):
            path = Path(directory) / name
            path.write_text(text, encoding=encoding)
            self.assertEqual(read_source(path), {'fr': [('narrow', 'MSG_BACK', 'Retour')]})
