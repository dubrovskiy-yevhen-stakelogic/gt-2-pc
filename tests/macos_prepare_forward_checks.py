"""Check GT2.app forwards a headless setup step to the bundled gt2install.

Usage: python3 tests/macos_prepare_forward_checks.py <gt2maclauncher> <gt2install>
"""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

LAUNCHER = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else None
INSTALLER = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else None
MANIFEST = Path(__file__).resolve().parents[1] / 'recomplauncher.json'


@unittest.skipUnless(LAUNCHER and LAUNCHER.exists() and INSTALLER and INSTALLER.exists(), 'macOS launcher was not built')
class PrepareForwardChecks(unittest.TestCase):
    def run_prepare(self, *args):
        # A broken forward opens the game window instead of running the setup,
        # so the timeout is part of the check.
        return subprocess.run([str(LAUNCHER), 'prepare', *args], capture_output=True, text=True, timeout=30)

    def test_forwards_the_missing_copy_to_gt2install(self):
        with tempfile.TemporaryDirectory() as temp:
            result = self.run_prepare(f'--data-root={temp}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn('wrong-input game', result.stdout)

    def test_forwards_the_game_argument_to_gt2install(self):
        with tempfile.TemporaryDirectory() as temp:
            missing = Path(temp) / 'missing.cue'
            result = self.run_prepare(f'--game={missing}', f'--data-root={temp}')
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn(str(missing), result.stdout)

    def test_manifest_uses_an_app_as_the_macos_setup_program(self):
        programs = json.loads(MANIFEST.read_text())['prepare']['program']
        self.assertIn('GT2.app', programs)
        self.assertNotIn('GT2.app/Contents/MacOS/gt2install', programs)


if __name__ == '__main__':
    unittest.main()
