"""Compile and test the actual library against a Wire mock using MSVC."""

from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "test" / "host"
LIBRARY = ROOT / "lib" / "MagnetKeySensor" / "src"


def main():
    if not shutil.which("cl"):
        raise SystemExit("Run from an MSVC Developer Command Prompt (cl required).")
    with tempfile.TemporaryDirectory(prefix="magnetkey-library-") as folder:
        subprocess.run(
            [
                "cl", "/nologo", "/EHsc", "/W4", "/WX",
                f"/I{HOST}", f"/I{LIBRARY}",
                str(HOST / "test_library.cpp"),
                str(LIBRARY / "MagnetKeySensor.cpp"),
                "/Fe:tests.exe",
            ],
            cwd=folder, check=True,
        )
        subprocess.run([str(Path(folder) / "tests.exe")], cwd=folder, check=True)
    print("PASS: library reads, errors, multiple addresses and buses")


if __name__ == "__main__":
    main()
