"""Existing Make and Zero Ninja layouts reuse the matching LVGL header flags."""
import json
from pathlib import Path
import shlex
import tempfile
import unittest
import run_text_events as events


class TextBuildInterfaceTests(unittest.TestCase):
    def archive(self, root, relative):
        library = root / relative / 'lib/liblvgl.a'
        library.parent.mkdir(parents=True)
        library.write_bytes(b'fixture library')
        library.with_name('liblvgl_thorvg.a').write_bytes(b'fixture dependency')
        return library

    def command(self, root, *, as_arguments=True):
        tokens = ['cc', '-DLV_CONF_INCLUDE_SIMPLE', '-Irelative/include', '-isystem', 'system/include',
                  '-O2', '-std=c11', '-o', 'managed_components/lvgl__lvgl/CMakeFiles/lvgl.dir/source.c.o',
                  '-c', str(root / 'source.c')]
        entry = {'directory': str(root), 'file': str(root / 'source.c')}
        entry['arguments' if as_arguments else 'command'] = tokens if as_arguments else shlex.join(tokens)
        return entry

    def test_existing_make_layout_retains_actual_defines_and_includes(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            library = self.archive(root, 'lvgl')
            flags = root / 'lvgl/CMakeFiles/lvgl.dir/flags.make'
            flags.parent.mkdir(parents=True)
            flags.write_text('CXX_DEFINES = -DLV_CONF_INCLUDE_SIMPLE\nCXX_INCLUDES = -Irelative/include\nCXX_FLAGS = -g\n')
            actual, _, options, source, metadata = events.lvgl_build_interface(root)
            self.assertEqual(library, actual)
            self.assertEqual(flags, source)
            self.assertEqual('make', metadata['format'])
            self.assertEqual(['-DLV_CONF_INCLUDE_SIMPLE', '-I' + str(root / 'relative/include')], options)

    def test_ninja_managed_component_layout_uses_matching_target_not_first_entry(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            library = self.archive(root, 'managed_components/lvgl__lvgl')
            database = root / 'compile_commands.json'
            database.write_text(json.dumps([{'directory': str(root), 'file': 'other.c', 'arguments': ['cc', '-DWRONG']},
                                            self.command(root)]))
            actual, _, options, source, metadata = events.lvgl_build_interface(root)
            self.assertEqual(library, actual)
            self.assertEqual(database, source)
            self.assertEqual('compile_commands', metadata['format'])
            self.assertIn('-I' + str(root / 'relative/include'), options)
            self.assertIn(str(root / 'system/include'), options)
            self.assertNotIn('-O2', options)
            self.assertNotIn('-DWRONG', options)

    def test_command_string_and_explicit_database_override_are_supported(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            self.archive(root, 'lvgl')
            database = root / 'explicit.json'
            database.write_text(json.dumps([self.command(root, as_arguments=False)]))
            _, _, options, source, _ = events.lvgl_build_interface(root, database)
            self.assertEqual(database, source)
            self.assertIn('-DLV_CONF_INCLUDE_SIMPLE', options)

    def test_absent_target_does_not_fall_back_to_unrelated_compile_flags(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            self.archive(root, 'managed_components/lvgl__lvgl')
            (root / 'compile_commands.json').write_text(json.dumps([{'file': 'other.c', 'directory': str(root),
                                                                   'arguments': ['cc', '-DWRONG']}]))
            with self.assertRaisesRegex(RuntimeError, 'No LVGL target'):
                events.lvgl_build_interface(root)

    def test_ambiguous_old_and_new_archives_fail_closed(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            self.archive(root, 'lvgl')
            self.archive(root, 'managed_components/lvgl__lvgl')
            with self.assertRaisesRegex(RuntimeError, 'Expected one'):
                events.lvgl_build_interface(root)


if __name__ == '__main__':
    unittest.main()
