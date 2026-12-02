"""Check the RecompLauncher setup step's no-copy and wrong-input paths.

Usage: python3 tests/prepare_checks.py <path to gt2install>
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

BIN = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else None


@unittest.skipUnless(BIN and BIN.exists(), 'gt2install was not built')
class PrepareChecks(unittest.TestCase):
    def run_prepare(self, *args):
        return subprocess.run([str(BIN), 'prepare', *args], capture_output=True, text=True, timeout=60)

    def test_missing_copy_and_no_build_reports_the_game_input(self):
        with tempfile.TemporaryDirectory() as temp:
            result = self.run_prepare(f'--data-root={temp}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('wrong-input game', result.stdout)

    def test_bad_copy_reports_the_game_input(self):
        with tempfile.TemporaryDirectory() as temp:
            result = self.run_prepare(f'--game={Path(temp) / "missing.cue"}', f'--data-root={temp}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('wrong-input game', result.stdout)

    def test_cue_resolves_its_bin(self):
        with tempfile.TemporaryDirectory() as temp:
            cue = Path(temp) / 'game.cue'
            cue.write_text('FILE "game.bin" BINARY\n  TRACK 01 MODE2/2352\n')
            result = self.run_prepare(f'--game={cue}', f'--data-root={temp}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('game.bin', result.stdout)

    def test_incomplete_build_does_not_finish_without_copy(self):
        with tempfile.TemporaryDirectory() as temp:
            data = Path(temp)
            (data / 'simulation').mkdir()
            (data / 'simulation' / 'disc.raw2352').write_bytes(b'')
            (data / 'simulation' / 'disc.json').write_text('{}')
            (data / '.recomplauncher-prepare-tmp' / 'junk').mkdir(parents=True)
            (data / '.recomplauncher-prepared').write_text('format=1\n')
            result = self.run_prepare(f'--data-root={data}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('wrong-input game', result.stdout)
            self.assertFalse((data / '.recomplauncher-prepared').exists())
            self.assertFalse((data / '.recomplauncher-prepare-tmp').exists())


if __name__ == '__main__':
    unittest.main()
