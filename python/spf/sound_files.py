"""Which file a sound of the game comes from. The engine keeps only hashes of the names, so all
names of the installed sounds, loose and in archives, are hashed the same way and compared."""

from __future__ import annotations

import struct
import zlib
from collections.abc import Iterable, Iterator
from pathlib import Path
from typing import BinaryIO

from spf._backend import get_backend
from spf.observe import SoundSnapshot
from spf.tasks import sleep

__all__ = ["find_sound_files"]

_ENDINGS = (".wav", ".xwm", ".fuz")
_files: dict[tuple[int, int], str] = {}
_ready = False


def _hash(text: str) -> int:
    """CRC-32 that begins with zero and is not turned over at the end."""
    data = text.encode("cp1252", "replace")
    return zlib.crc32(data, 0xFFFFFFFF) ^ 0xFFFFFFFF


def _key(folder: str, stem: str) -> tuple[int, int]:
    return _hash(stem), _hash(folder)


def _names(archive: BinaryIO) -> Iterator[tuple[str, str]]:
    """Folder and name of every sound in an archive of Skyrim (versions 104 and 105)."""
    head = archive.read(36)
    if len(head) < 36 or head[:4] != b"BSA\0":
        return
    version, start, flags, folders, files, _, names_size = struct.unpack_from("<7I", head, 4)
    if version not in (104, 105) or flags & 3 != 3:  # without names of folders or files
        return
    size = 24 if version == 105 else 16
    archive.seek(start)
    table = archive.read(folders * size)
    counts = [struct.unpack_from("<I", table, i * size + 8)[0] for i in range(folders)]
    where: list[tuple[str, int]] = []
    for count in counts:
        length = archive.read(1)
        if not length:
            return
        name = archive.read(length[0]).rstrip(b"\0").decode("cp1252", "replace")
        where.append((name.lower(), count))
        archive.seek(count * 16, 1)
    if sum(counts) != files or not any(name.startswith("sound") for name, _ in where):
        return
    names = archive.read(names_size).split(b"\0")
    first = 0
    for folder, count in where:
        if folder.startswith("sound"):
            for raw in names[first : first + count]:
                yield folder, raw.decode("cp1252", "replace").lower()
        first += count


def _add(folder: str, name: str) -> None:
    stem, dot, ending = name.rpartition(".")
    if f"{dot}{ending}" not in _ENDINGS:
        return
    path = f"{folder}\\{name}"
    # Some are asked for without the folder "sound", depending on who made the descriptor.
    for one in {folder, folder.removeprefix("sound").lstrip("\\")}:
        _files.setdefault(_key(one, stem), path)


async def _read_all(data: Path) -> None:
    global _ready
    if _ready:
        return
    loose = data / "Sound"
    if loose.is_dir():  # loose files win over archives
        for number, path in enumerate(loose.rglob("*.*")):
            _add(str(path.parent.relative_to(data)).lower().replace("/", "\\"), path.name.lower())
            if number % 500 == 499:
                await sleep(0, pause_in_menus=False)
    for path in sorted(data.glob("*.bsa")):
        try:
            with path.open("rb") as archive:
                for folder, name in _names(archive):
                    _add(folder, name)
        except (OSError, struct.error) as exc:
            get_backend().log_warn(f"[sounds] {path.name} was not read: {exc}")
        await sleep(0, pause_in_menus=False)
    _ready = True


async def find_sound_files(
    sounds: Iterable[SoundSnapshot], *, data: str | Path = "Data"
) -> list[str]:
    """The file of each sound from `get_recent_sounds`, as `sound\\fx\\...`; "" when not known.

    The first call reads the names of all sounds of the game, which takes some seconds.
    """
    asked = list(sounds)
    await _read_all(Path(data))
    return [_files.get(one.file_hash, "") for one in asked]
