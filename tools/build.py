r"""Builds the playable game folder straight from Spiderweb Software's installer, without installing anything.

    python tools/build.py [--installer source\NethFullWinInstaller.exe] [--out game] [--force]

The installer is Nethergate v1.0.2, the full game, as Spiderweb Software offers it:
http://www.spiderwebsoftware.com/ftp/installers/win/NethFullWinInstaller.exe
It is a Setup Factory 4 installer: tools/unpack_sf4.py unpacks it. The folder gets the installed files, our ddraw.dll
and launcher NethergateRevived.exe (build them first with build.bat), nethergate.ini, help\ (NETHER.HLP as HTML
pages, by tools/hlp2html.py: Windows 10/11 have no WinHelp) and the translations (lang\, Data\<lang>\). With --force
an existing folder is rebuilt and every file the game or the player added (preferences Data\Neth.dat, saved games,
nethergate.ini, logs) is kept.
"""
import argparse
import hashlib
import shutil
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hlp2html  # noqa: E402
import lang  # noqa: E402
import unpack_sf4  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
INSTALL_URL = 'http://www.spiderwebsoftware.com/ftp/installers/win/NethFullWinInstaller.exe'
INSTALL_MD5 = 'a1bf3b905489e92d0792a74bebf87de1'   # NethFullWinInstaller.exe, 6,462,591 bytes
EXE_MD5 = '2990d091b7646767e078635dac94ca8d'       # Nethergate.exe v1.0.2, PE time stamp 0x394f8e3b (Jun 2000)
DLL = ROOT / 'wrapper' / 'build' / 'ddraw' / 'Release' / 'ddraw.dll'
LAUNCHER = ROOT / 'wrapper' / 'build' / 'launcher' / 'Release' / 'NethergateRevived.exe'
INI = 'nethergate.ini'
OURS = {'ddraw.dll', 'nethergaterevived.exe'}      # our files: always replaced (and help/, Data/<lang>/, lang/)


def ours(rel):
    """files the build makes again: help pages and translations"""
    return rel.startswith(('help/', 'lang/')) or (rel.startswith('data/') and rel.count('/') == 2)


def move_dir(src, dst):
    """Renames src to dst. A fresh Nethergate.exe is often held open for a moment (antivirus scan), which makes
    the rename fail: retry, then copy and leave the temporary folder for the cleanup."""
    for _ in range(10):
        try:
            src.rename(dst)
            return
        except PermissionError:
            time.sleep(1)
    shutil.copytree(src, dst)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--installer', type=Path, default=ROOT / 'source' / 'NethFullWinInstaller.exe')
    ap.add_argument('--out', type=Path, default=ROOT / 'game')
    ap.add_argument('--force', action='store_true', help='rebuild an existing folder, keeping preferences and saves')
    a = ap.parse_args()

    if not a.installer.exists():
        sys.exit(f'installer not found: {a.installer} (download it from {INSTALL_URL})')
    if not DLL.exists():
        sys.exit(f'{DLL} is missing: run build.bat first')
    if a.out.exists() and not a.force:
        sys.exit(f'{a.out} exists: give --force to rebuild it (preferences and saves are kept)')

    install = a.installer.read_bytes()
    if hashlib.md5(install).hexdigest() != INSTALL_MD5:
        sys.exit(f'{a.installer} is not the Nethergate v1.0.2 installer this port supports ({INSTALL_URL})')

    with tempfile.TemporaryDirectory(dir=ROOT / 'scratch', prefix='build_', ignore_cleanup_errors=True) as tmp:
        tmp = Path(tmp)
        files = unpack_sf4.unpack(install, tmp / 'game')
        if hashlib.md5((tmp / 'game' / 'Nethergate.exe').read_bytes()).hexdigest() != EXE_MD5:
            sys.exit('unexpected Nethergate.exe in the installer')
        hlp2html.convert(str(tmp / 'game' / 'NETHER.HLP'), str(tmp / 'game' / 'help'), 'Nethergate Help')
        for lang_dir in sorted((ROOT / 'lang').glob('*/')):     # translations: Data\<lang>\, lang\<lang>.lng
            lang.cmd_build(tmp / 'game', lang_dir.name)
        shutil.copyfile(DLL, tmp / 'game' / 'ddraw.dll')
        shutil.copyfile(LAUNCHER, tmp / 'game' / LAUNCHER.name)
        shutil.copyfile(ROOT / 'wrapper' / INI, tmp / 'game' / INI)
        # only now, with the new folder complete, the old one is touched: copy what the game and the player added
        # (saves, preferences, the ini, logs), then replace it
        installed = {f.lower() for f in files} | OURS
        if a.out.exists():
            for f in a.out.rglob('*'):
                rel = f.relative_to(a.out).as_posix()
                if f.is_file() and rel.lower() not in installed and not ours(rel.lower()):
                    dst = tmp / 'game' / rel
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(f, dst)
                    print('kept', rel)
            shutil.rmtree(a.out)
        a.out.parent.mkdir(parents=True, exist_ok=True)
        move_dir(tmp / 'game', a.out)
    print('done: run NethergateRevived.exe in', a.out)


if __name__ == '__main__':
    main()
