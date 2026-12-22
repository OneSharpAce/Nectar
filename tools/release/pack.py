"""The Linux and Mac downloads, and each download's README (for make-release.ps1).

python -I pack.py text <in.txt> <windows|linux|mac> <out.txt>
    The text for that download: lines after {windows}, {linux}, {mac},
    {linux mac} or {all} kept or left out by the download, {# ... #} left
    out; Windows line endings for Windows.
python -I pack.py linux <stage> <programs> <out.tar.gz>
python -I pack.py mac <stage> <programs> <out_dir>
python -I pack.py mac-zip <out_dir> <out.zip>
    stage: the Windows download's Nectar folder (make-release.ps1 builds it:
    the 3DS files, the converter's data, layouts and art); its Windows
    programs are left out. programs: the workflow's download for that system
    (.github/workflows/desktop.yml: nectar-linux or nectar-mac, as GitHub
    gives it, a .zip with a .tar.gz in it, or the .tar.gz). The programs keep
    their permission to run (a .tar.gz, and a zip with Unix modes: a Mac's
    Archive Utility keeps them).
    Linux: Nectar/ with "Nectar Setup" and setup/ beside the 3DS files.
    Mac: Nectar/Nectar Setup.app, the 3DS files inside it
    (Contents/Resources/nectar), README.txt and THIRD-PARTY.txt beside it,
    laid out in out_dir (emptied first) for make-release.ps1 to seal the app
    (rcodesign: macOS checks a downloaded app is sealed whole, so after the
    3DS files are in it); then mac-zip zips out_dir, the Mac programs (found
    by their Mach-O headers) marked to run.
"""
import io
import os
import re
import sys
import tarfile
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
WINDOWS_ONLY = re.compile(r'^(Nectar Setup\.exe|setup/[^/]+\.(exe|dll)|README\.txt|THIRD-PARTY\.txt)$', re.I)


def text_for(path, system):
    out, keep, skipping = [], True, False
    for line in io.open(path, encoding='utf-8').read().splitlines():
        s = line.strip()
        if skipping or s.startswith('{#'):
            skipping = not s.endswith('#}')
            continue
        m = re.fullmatch(r'\{([a-z ]+)\}', s)
        if m:
            names = m.group(1).split()
            keep = 'all' in names or system in names
            continue
        if keep:
            out.append(line)
    while out and not out[0].strip():
        out.pop(0)
    nl = '\r\n' if system == 'windows' else '\n'
    return nl.join(out).rstrip() + nl


def programs_tar(path):
    """The workflow's .tar.gz: from GitHub's .zip around it, or itself."""
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if n.endswith('.tar.gz')]
            if len(names) != 1:
                sys.exit(f'{path}: expected one .tar.gz in it, found {names}')
            data = z.read(names[0])
        return tarfile.open(fileobj=io.BytesIO(data), mode='r:gz')
    return tarfile.open(path, mode='r:gz')


def program_files(path):
    """(name, mode, bytes) for each file in the programs, names checked."""
    files = []
    with programs_tar(path) as t:
        for m in t.getmembers():
            name = m.name[2:] if m.name.startswith('./') else m.name
            if not name or name == '.' or m.isdir():
                continue
            if not m.isfile() or name.startswith('/') or '..' in name.split('/'):
                sys.exit(f'{path}: unexpected entry {m.name!r}')
            files.append((name, m.mode & 0o777, t.extractfile(m).read()))
    return files


def stage_files(stage):
    """(name, mode, bytes) for the stage's files but Windows' own."""
    files = []
    for root, _, names in os.walk(stage):
        for n in names:
            full = os.path.join(root, n)
            rel = os.path.relpath(full, stage).replace(os.sep, '/')
            if WINDOWS_ONLY.match(rel):
                continue
            with open(full, 'rb') as f:
                files.append((rel, 0o644, f.read()))
    return files


def notes(system):
    return [(n, 0o644, text_for(os.path.join(HERE, n), system).encode('utf-8')) for n in ('README.txt', 'THIRD-PARTY.txt')]


def write_tar(out, files):
    now = int(time.time())
    dirs = sorted({'/'.join(n.split('/')[:i]) for n, _, _ in files for i in range(1, n.count('/') + 1)})
    with tarfile.open(out, 'w:gz', format=tarfile.PAX_FORMAT) as t:
        for d in dirs:
            info = tarfile.TarInfo(d)
            info.type, info.mode, info.mtime = tarfile.DIRTYPE, 0o755, now
            t.addfile(info)
        for name, mode, data in sorted(files):
            info = tarfile.TarInfo(name)
            info.size, info.mode, info.mtime = len(data), mode, now
            t.addfile(info, io.BytesIO(data))


MACHO = (b'\xcf\xfa\xed\xfe', b'\xce\xfa\xed\xfe', b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf')


def write_dir(out_dir, files):
    if os.path.isdir(out_dir):
        import shutil
        shutil.rmtree(out_dir)
    for name, _, data in files:
        path = os.path.join(out_dir, *name.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(data)


def dir_files(out_dir):
    """(name, mode, bytes) for each file laid out: a Mac program (Mach-O) runs."""
    files = []
    for root, _, names in os.walk(out_dir):
        for n in names:
            full = os.path.join(root, n)
            with open(full, 'rb') as f:
                data = f.read()
            rel = os.path.relpath(full, out_dir).replace(os.sep, '/')
            files.append((rel, 0o755 if data[:4] in MACHO else 0o644, data))
    return files


def write_zip(out, files):
    stamp = time.localtime()[:6]
    dirs = sorted({'/'.join(n.split('/')[:i]) for n, _, _ in files for i in range(1, n.count('/') + 1)})
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for d in dirs:
            info = zipfile.ZipInfo(d + '/', stamp)
            info.create_system = 3  # Unix: the modes below are read
            info.external_attr = (0o40755 << 16) | 0x10
            z.writestr(info, b'')
        for name, mode, data in sorted(files):
            info = zipfile.ZipInfo(name, stamp)
            info.create_system = 3
            info.external_attr = (0o100000 | mode) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)


def main():
    if len(sys.argv) == 5 and sys.argv[1] == 'text':
        with open(sys.argv[4], 'w', encoding='utf-8', newline='') as f:
            f.write(text_for(sys.argv[2], sys.argv[3]))
        return
    if len(sys.argv) == 4 and sys.argv[1] == 'mac-zip':
        files = dir_files(sys.argv[2])
        out = sys.argv[3]
        if os.path.exists(out):
            os.remove(out)
        write_zip(out, files)
        print(f'{out}: {len(files)} files ({sum(1 for _, m, _ in files if m == 0o755)} programs), {os.path.getsize(out) / 1e6:.1f} MB')
        return
    if len(sys.argv) != 5 or sys.argv[1] not in ('linux', 'mac'):
        sys.exit(__doc__)
    system, stage, programs, out = sys.argv[1:]
    progs = program_files(programs)
    if system == 'linux':
        need = {'Nectar Setup', 'setup/nectar-convert', 'setup/innoextract'}
        files = [('Nectar/' + n, m, d) for n, m, d in stage_files(stage) + progs + notes('linux')]
        write = write_tar
    else:
        app = 'Nectar Setup.app'
        need = {app + '/Contents/MacOS/Nectar Setup', app + '/Contents/Resources/nectar/setup/nectar-convert',
                app + '/Contents/Resources/nectar/setup/innoextract'}
        inside = app + '/Contents/Resources/nectar/'
        files = ([('Nectar/' + n, m, d) for n, m, d in progs] +
                 [('Nectar/' + inside + n, m, d) for n, m, d in stage_files(stage) + notes('mac')] +
                 [('Nectar/' + n, m, d) for n, m, d in notes('mac')])
        write = write_dir
    have = {n for n, _, _ in progs}
    missing = need - have
    if missing:
        sys.exit(f'{programs}: missing {sorted(missing)}')
    names = [n for n, _, _ in files]
    if len(names) != len(set(names)):
        sys.exit('the same file twice: ' + ', '.join(sorted({n for n in names if names.count(n) > 1})))
    if os.path.isfile(out):
        os.remove(out)
    write(out, files)
    print(f'{out}: {len(files)} files' + (f', {os.path.getsize(out) / 1e6:.1f} MB' if os.path.isfile(out) else ''))


if __name__ == '__main__':
    main()
