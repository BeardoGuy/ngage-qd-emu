#!/usr/bin/env python3
"""CLI smoke tests for the N-GAGE-QD-emu executable (no firmware required)."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import unittest

EXE_PATH: Path | None = None


def resolve_exe(cli_exe: str | None) -> Path:
    if cli_exe:
        return Path(cli_exe)
    env_exe = os.environ.get("NGAGE_QD_EMU_EXE")
    if env_exe:
        return Path(env_exe)
    repo_root = Path(__file__).resolve().parent.parent
    for candidate in (
        repo_root / "build" / "N-GAGE-QD-emu.exe",
        repo_root / "build" / "N-GAGE-QD-emu",
    ):
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(
        "N-GAGE-QD-emu executable not found. Pass --exe <path> or set NGAGE_QD_EMU_EXE."
    )


class CliSmokeTests(unittest.TestCase):
    def run_cli(self, *args: str) -> subprocess.CompletedProcess[str]:
        assert EXE_PATH is not None
        return subprocess.run(
            [str(EXE_PATH), *args],
            capture_output=True,
            text=True,
            timeout=15,
            check=False,
        )

    def test_no_args_prints_usage(self) -> None:
        res = self.run_cli()
        self.assertEqual(res.returncode, 1)
        self.assertIn("usage:", res.stderr)

    def test_unknown_command_prints_usage(self) -> None:
        res = self.run_cli("unknown-command")
        self.assertEqual(res.returncode, 1)
        self.assertIn("usage:", res.stderr)

    def test_keys_command(self) -> None:
        res = self.run_cli("keys")
        self.assertEqual(res.returncode, 0)
        self.assertTrue(res.stdout.strip())

    def test_invalid_imei_rejected(self) -> None:
        res = self.run_cli("imei", "not-an-imei")
        self.assertEqual(res.returncode, 1)
        self.assertTrue(res.stderr.strip())

    def test_invalid_cid_rejected(self) -> None:
        res = self.run_cli("cid", "not-a-cid")
        self.assertEqual(res.returncode, 1)
        self.assertTrue(res.stderr.strip())


def main() -> int:
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--exe", default=None)
    args, remaining = parser.parse_known_args()

    global EXE_PATH
    EXE_PATH = resolve_exe(args.exe)
    if not EXE_PATH.is_file():
        print(f"Executable not found: {EXE_PATH}", file=sys.stderr)
        return 1

    suite = unittest.defaultTestLoader.loadTestsFromTestCase(CliSmokeTests)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
