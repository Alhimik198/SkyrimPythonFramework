"""Whisper for talking to the AI, set up without the game: `server.py --voice-setup`.

The same files and folders as the button on the AI Assistant tab (`src/Runtime/Whisper.cpp`).
curl.exe and tar.exe are parts of Windows 10 and 11: this small Python has no SSL.
"""

from __future__ import annotations

import hashlib
import os
import shutil
import subprocess
import time
import wave
from collections.abc import Callable
from pathlib import Path

PROGRAMS = "https://github.com/ggml-org/whisper.cpp/releases/download/v1.9.2/"
MODELS = (
    "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/"
)
# kind -> (address, SHA-256, size) of the program and of the model
PACKAGES = {
    "quick": (
        (
            PROGRAMS + "whisper-bin-x64.zip",
            "49dcc16de826f20bd53d44f947a1ae49dfa81f86cad67a64d80820cb192d674a",
            8194445,
        ),
        (
            MODELS + "ggml-base-q5_1.bin",
            "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898",
            59707625,
        ),
    ),
    "best": (
        (
            PROGRAMS + "whisper-cublas-12.4.0-bin-x64.zip",
            "443110ddaad70d4290ab2e77179e31cf712035bbc4fad56bb4519a90c917b39c",
            670611449,
        ),
        (
            MODELS + "ggml-large-v3-turbo-q5_0.bin",
            "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2",
            574041195,
        ),
    ),
}
_DISPLAYS = r"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"
_MICROPHONES = r"SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Capture"
_CONSENT = r"Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore"
_HIDDEN = getattr(subprocess, "CREATE_NO_WINDOW", 0)

Answer = tuple[bool, str]


def folder(kind: str = "") -> Path:
    base = Path(os.environ.get("LOCALAPPDATA", "")) / "TheElderPythonScrolls" / "whisper"
    return base / kind if kind else base


def installed() -> list[str]:
    return [kind for kind in PACKAGES if (folder(kind) / "ready").is_file()]


def _values(root: str, path: str, name: str) -> list[object]:
    """A value of every key right under a path of the registry."""
    import winreg

    out: list[object] = []
    try:
        with winreg.OpenKey(getattr(winreg, root), path) as top:
            for i in range(winreg.QueryInfoKey(top)[0]):
                try:
                    with winreg.OpenKey(top, winreg.EnumKey(top, i)) as key:
                        out.append(winreg.QueryValueEx(key, name)[0])
                except OSError:
                    continue
    except OSError:
        pass
    return out


def has_nvidia() -> bool:
    found = _values("HKEY_LOCAL_MACHINE", _DISPLAYS, "MatchingDeviceId")
    return any("ven_10de" in str(value).lower() for value in found)


def microphone() -> Answer:
    """Whether Windows has one and lets desktop programs use it. Nothing is recorded."""
    import winreg

    if 1 not in _values("HKEY_LOCAL_MACHINE", _MICROPHONES, "DeviceState"):
        return False, "No microphone is connected or enabled in Windows."
    for path in (_CONSENT + r"\microphone", _CONSENT + r"\microphone\NonPackaged"):
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
                if winreg.QueryValueEx(key, "Value")[0] == "Deny":
                    return False, (
                        "Windows does not let programs use the microphone: Settings, Privacy, "
                        "Microphone, allow access, also for desktop apps."
                    )
        except OSError:
            continue
    return True, "A microphone is connected and allowed."


def _system(name: str) -> str:
    return str(Path(os.environ.get("SYSTEMROOT", r"C:\Windows")) / "System32" / name)


def _run(*command: str, cwd: Path, longest: float) -> tuple[int, str]:
    try:
        done = subprocess.run(
            command,
            cwd=cwd,
            timeout=longest,
            capture_output=True,
            creationflags=_HIDDEN,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return -1, str(exc)
    return done.returncode, done.stderr.decode("utf-8", "replace").strip()


def _fetch(file: tuple[str, str, int], to: Path) -> None:
    address, sha256, size = file
    curl = [_system("curl.exe"), "-sSfL", "--proto", "=https", "--retry", "2"]
    command = [*curl, "--max-filesize", str(size), "-o", to.name, address]
    code, error = _run(*command, cwd=to.parent, longest=7200)
    if code != 0:
        raise OSError(f"{to.name} was not downloaded: {error or f'curl ended with {code}'}")
    with to.open("rb") as got:
        digest = hashlib.file_digest(got, "sha256").hexdigest()
    if to.stat().st_size != size or digest != sha256:
        raise OSError(f"{to.name} is damaged or not the expected file")


def setup(kind: str = "", tell: Callable[[str], None] = print) -> Answer:
    kind = kind or ("best" if has_nvidia() else "quick")
    if kind not in PACKAGES:
        return False, f"Unknown kind {kind!r}: quick or best."
    if kind == "best" and not has_nvidia():
        return False, "The best kind needs an NVIDIA card: take quick."
    if kind in installed():
        return True, f"Whisper ({kind}) is installed already."
    program, model = PACKAGES[kind]
    size = program[2] + model[2]
    there = folder(kind)
    try:
        shutil.rmtree(there, ignore_errors=True)
        there.mkdir(parents=True, exist_ok=True)
        if shutil.disk_usage(there).free < size * 2.5:
            raise OSError(f"not enough space on the disk: {size * 5 // 2_000_000} MB are needed")
        tell(f"Downloading Whisper ({kind}), {size // 1_000_000} MB...")
        _fetch(program, there / "program.zip")
        names = ["whisper-cli.exe", "whisper.dll", "ggml*.dll", *(["cu*.dll"] * (kind == "best"))]
        parts = [f"Release/{name}" for name in names]
        command = [_system("tar.exe"), "-xf", "program.zip", "--strip-components=1", *parts]
        code, error = _run(*command, cwd=there, longest=300)
        (there / "program.zip").unlink()
        if code != 0 or not (there / "whisper-cli.exe").is_file():
            raise OSError(f"the archive cannot be unpacked: {error}")
        _fetch(model, there / "model.bin")
        (there / "ready").write_text("1", encoding="ascii")
    except OSError as exc:
        shutil.rmtree(there, ignore_errors=True)
        return False, f"Whisper was not installed: {exc}."
    return True, f"Whisper ({kind}) is installed."


def recognise(kind: str, sound: Path | None = None) -> Answer:
    """Read a wav file, or two seconds of silence: then only the program and the model are tried."""
    there = folder(kind)
    base = "check"  # not the files of the game
    own = there / f"{base}.wav"
    try:
        if sound is not None:
            shutil.copyfile(sound, own)
        else:
            with wave.open(str(own), "wb") as out:
                out.setnchannels(1)
                out.setsampwidth(2)
                out.setframerate(16000)
                out.writeframes(bytes(64000))
        args = ["-m", "model.bin", "-f", own.name, "-l", "auto", "-nt", "-np", "-otxt", "-of", base]
        code, error = _run(str(there / "whisper-cli.exe"), *args, cwd=there, longest=120)
        text = there / f"{base}.txt"
        if code != 0 or not text.is_file():
            return False, f"Whisper does not run (code {code}): {error[-300:]}"
        return True, " ".join(text.read_text(encoding="utf-8", errors="replace").split())
    except OSError as exc:
        return False, f"Whisper does not run: {exc}"
    finally:
        own.unlink(missing_ok=True)
        (there / f"{base}.txt").unlink(missing_ok=True)


def check(sound: str = "") -> Answer:
    kinds = installed()
    if not kinds:
        return False, "Whisper is not installed: run --voice-setup."
    kind = "best" if "best" in kinds else "quick"
    start = time.monotonic()
    good, text = recognise(kind, Path(sound) if sound else None)
    if not good:
        return False, text
    said = f"Whisper ({kind}) works, {time.monotonic() - start:.1f} s."
    if sound:
        said += f' It understood: "{text}".'
    heard, about = microphone()
    return heard, f"{said} {about}"


def remove() -> Answer:
    if not folder().exists():
        return True, "Whisper was not installed."
    try:
        shutil.rmtree(folder())
    except OSError as exc:
        return False, f"Whisper was not removed, is it working now? {exc}"
    return True, "Whisper is removed."


def main(what: str, more: list[str]) -> int:
    if what == "--voice-setup":
        good, text = setup(*more[:1])
    elif what == "--voice-check":
        good, text = check(*more[:1])
    else:
        good, text = remove()
    print(text)
    return 0 if good else 1
