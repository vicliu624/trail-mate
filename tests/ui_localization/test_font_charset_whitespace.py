"""Nonbreaking spaces are visible text layout glyphs, not file separators."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import build_locale_pack_charset as charset


class FontCharsetWhitespace(unittest.TestCase):
    def collect(self, root, seeds=None, excludes=None):
        return charset.collect_charset(root, False, True, [], seeds or [], excludes or [], None, 0)

    def test_locale_nonbreaking_spaces_are_retained(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'strings.tsv').write_text('Mode\tMode\u00a0:\u202fAuto Â\n', encoding='utf-8')
            self.assertEqual(self.collect(root), ['\u00a0', 'Â', '\u202f'])

    def test_seed_and_exclusion_share_nonbreaking_space_semantics(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            seed = root / 'seed.txt'
            seed.write_text('\u00a0\u202fÂ\n', encoding='utf-8')
            self.assertEqual(self.collect(root, [seed]), ['\u00a0', 'Â', '\u202f'])
            (root / 'strings.tsv').write_text('Mode\tMode\u00a0:\u202fAuto Â\n', encoding='utf-8')
            self.assertEqual(self.collect(root, [], [seed]), [])

    def test_ascii_spaces_and_file_separators_are_not_font_payload(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'strings.tsv').write_text('Key\tText with spaces\r\n', encoding='utf-8')
            self.assertEqual(self.collect(root), [])


if __name__ == '__main__':
    unittest.main()
