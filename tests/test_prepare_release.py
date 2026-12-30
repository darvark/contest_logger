import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "tools" / "prepare_release.py"


class PrepareReleaseTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.invalid")
        self.git("config", "user.name", "Test")
        (self.repo / "CMakeLists.txt").write_text(
            "project(ContestLogger\n    VERSION 0.2.0\n    LANGUAGES CXX\n)\n",
            encoding="utf-8",
        )
        (self.repo / "CHANGELOG.md").write_text("# Changelog\n\nExisting history.\n")
        self.git("add", ".")
        self.git("commit", "-qm", "Initial")
        self.git("tag", "0.2.1")
        (self.repo / "change").write_text("change")
        self.git("add", "change")
        self.git("commit", "-qm", "Fix radio")

    def git(self, *args):
        return subprocess.run(
            ["git", *args], cwd=self.repo, check=True, capture_output=True, text=True
        )

    def prepare(self, version):
        return subprocess.run(
            [sys.executable, str(SCRIPT), version, "--notes", "notes.md"],
            cwd=self.repo, capture_output=True, text=True,
        )

    def test_prepares_version_and_changelog_from_previous_tag(self):
        result = self.prepare("0.2.2")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("VERSION 0.2.2", (self.repo / "CMakeLists.txt").read_text())
        notes = (self.repo / "notes.md").read_text()
        changelog = (self.repo / "CHANGELOG.md").read_text()
        self.assertIn("## 0.2.2 - ", notes)
        self.assertIn("- Fix radio (", notes)
        self.assertNotIn("- Initial (", notes)
        self.assertIn(notes, changelog)
        self.assertIn("Existing history.", changelog)

    def test_rejects_old_or_invalid_versions_without_changes(self):
        original = (self.repo / "CMakeLists.txt").read_text()
        for version in ("0.2.1", "0.2.01", "v0.2.2", "0.2.٢"):
            with self.subTest(version=version):
                result = self.prepare(version)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((self.repo / "CMakeLists.txt").read_text(), original)
                self.assertFalse((self.repo / "notes.md").exists())

    def test_moves_unreleased_summary_to_release_and_keeps_history(self):
        (self.repo / "CHANGELOG.md").write_text(
            "# Changelog\n\nIntroduction.\n\n## [Unreleased]\n\n"
            "### Added\n\n- New feature.\n\n"
            "## 0.2.1 - 2026-12-15\n\n- Previous feature.\n",
            encoding="utf-8",
        )
        result = self.prepare("0.2.2")
        self.assertEqual(result.returncode, 0, result.stderr)
        notes = (self.repo / "notes.md").read_text()
        changelog = (self.repo / "CHANGELOG.md").read_text()
        self.assertIn("### Added\n\n- New feature.", notes)
        self.assertIn("### Commits\n\n- Fix radio (", notes)
        self.assertIn(notes, changelog)
        self.assertIn("## [Unreleased]\n\n## 0.2.2", changelog)
        self.assertEqual(changelog.count("- New feature."), 1)
        self.assertIn("## 0.2.1 - 2026-12-15\n\n- Previous feature.", changelog)
        self.assertIn("Introduction.", changelog)

    def test_rejects_duplicate_unreleased_sections(self):
        (self.repo / "CHANGELOG.md").write_text(
            "# Changelog\n\n## [Unreleased]\n\n- One.\n\n"
            "## [Unreleased]\n\n- Two.\n",
            encoding="utf-8",
        )
        result = self.prepare("0.2.2")
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.repo / "notes.md").exists())

    def test_rejects_latest_version_on_another_branch(self):
        self.git("checkout", "-qb", "other")
        (self.repo / "other").write_text("other")
        self.git("add", "other")
        self.git("commit", "-qm", "Other branch")
        self.git("tag", "0.3.0")
        self.git("checkout", "-q", "-")
        result = self.prepare("0.3.1")
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.repo / "notes.md").exists())

    def test_prepared_commit_can_be_restored_from_bundle(self):
        source = self.git("rev-parse", "HEAD").stdout.strip()
        with tempfile.TemporaryDirectory() as clone_dir:
            subprocess.run(
                ["git", "clone", "-q", "--shared", str(self.repo), clone_dir],
                check=True,
            )
            result = self.prepare("0.2.2")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.git("add", "CMakeLists.txt", "CHANGELOG.md")
            self.git("commit", "-qm", "Prepare release")
            prepared = self.git("rev-parse", "HEAD").stdout.strip()
            bundle = self.repo / "source.bundle"
            self.git("bundle", "create", str(bundle), "HEAD", f"^{source}")
            subprocess.run(
                ["git", "fetch", str(bundle), "HEAD"], cwd=clone_dir,
                check=True, capture_output=True,
            )
            fetched = subprocess.check_output(
                ["git", "rev-parse", "FETCH_HEAD"], cwd=clone_dir, text=True
            ).strip()
            self.assertEqual(fetched, prepared)


if __name__ == "__main__":
    unittest.main()
