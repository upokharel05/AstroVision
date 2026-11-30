"""Operator CLI: import, status and backup against a real SQLite file."""

from __future__ import annotations

import sqlite3
from pathlib import Path

import pytest
from astrovision_api import cli

from .conftest import FIXTURE_JSON


@pytest.fixture
def db_url(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> str:
    url = f"sqlite:///{(tmp_path / 'db' / 'astrovision.sqlite3').as_posix()}"
    monkeypatch.setenv("ASTROVISION_DATABASE_URL", url)
    monkeypatch.setenv("ASTROVISION_LOG_JSON", "true")
    return url


def element_sets(path: Path) -> int:
    with sqlite3.connect(path) as conn:
        (n,) = conn.execute("SELECT count(*) FROM element_sets").fetchone()
    return int(n)


def test_import_loads_the_fixture_with_file_provenance(
    db_url: str, capsys: pytest.CaptureFixture[str]
) -> None:
    assert cli.main(["import", str(FIXTURE_JSON), "--group", "stations"]) == 0
    out = capsys.readouterr().out
    assert '"provider": "file"' in out
    assert '"accepted": 18' in out
    db = cli.sqlite_path(db_url)
    assert element_sets(db) == 18
    with sqlite3.connect(db) as conn:
        assert conn.execute(
            "SELECT DISTINCT provider, source_group FROM element_sets"
        ).fetchall() == [("file", "stations")]

    # Imports are not rate limited; the same file again is all duplicates.
    assert cli.main(["import", str(FIXTURE_JSON), "--group", "stations"]) == 0
    assert '"duplicates": 18' in capsys.readouterr().out
    assert element_sets(db) == 18

    assert cli.main(["status"]) == 0
    status = capsys.readouterr().out
    assert "satellites with elements: 18" in status
    assert "file/stations: success" in status


def test_import_of_a_non_omm_file_fails_and_is_logged(
    db_url: str, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    bad = tmp_path / "bad.json"
    bad.write_text("No GP data found")
    assert cli.main(["import", str(bad), "--group", "x"]) == 1
    assert "not an OMM JSON array" in capsys.readouterr().out
    assert cli.main(["import", str(tmp_path / "missing.json"), "--group", "x"]) == 1
    assert "cannot read" in capsys.readouterr().out


def test_backup_is_a_verified_copy_and_never_overwrites(
    db_url: str, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    assert cli.main(["import", str(FIXTURE_JSON), "--group", "stations"]) == 0
    dest = tmp_path / "backup.sqlite3"
    assert cli.main(["backup", str(dest)]) == 0
    assert "18 element sets, integrity ok" in capsys.readouterr().out
    assert element_sets(dest) == 18
    assert not dest.with_name(dest.name + ".partial").exists()

    assert cli.main(["backup", str(dest)]) == 1
    assert "refusing to overwrite" in capsys.readouterr().err


def test_backup_refuses_databases_it_cannot_copy(
    monkeypatch: pytest.MonkeyPatch, tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    monkeypatch.setenv("ASTROVISION_DATABASE_URL", "sqlite://")
    assert cli.main(["backup", str(tmp_path / "b.sqlite3")]) == 1
    assert "SQLite database files only" in capsys.readouterr().err
    with pytest.raises(ValueError, match="SQLite database files only"):
        cli.sqlite_path("postgresql://host/db")
    with pytest.raises(FileNotFoundError):
        cli.backup_database(f"sqlite:///{(tmp_path / 'none.sqlite3').as_posix()}", tmp_path / "b")
