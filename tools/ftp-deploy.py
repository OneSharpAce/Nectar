"""Sends files to the 3DS over FTP (the ftpd homebrew app, port 5000 by default).

Usage:
  python -I tools/ftp-deploy.py <host> [--port 5000] [--state file]
         [--dir LOCAL_DIR=REMOTE_DIR]... [--file LOCAL_FILE=REMOTE_FILE]...
         [--mkdir REMOTE_DIR]... [--clean REMOTE_DIR]...

Only files that changed since the last upload to that console are sent:
--state (a JSON file, by default work/ftp-state/<host>.json) records each
remote file's size and SHA-1 after it went up. A file that was sent before
but no longer exists locally under a --dir is deleted on the console, so
files from older conversions don't linger. --clean empties a remote folder
first (everything in it, not just what this tool sent) and forgets it in the
state: a full upload.

Remote paths are from the SD card's root, e.g. 3ds/nectar/content.
"""

import argparse
import ftplib
import hashlib
import json
import os
import posixpath
import sys
import time


def sha1_of(path):
    h = hashlib.sha1()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


class Console:
    """An FTP connection that reconnects once when ftpd drops it."""

    def __init__(self, host, port):
        self.host, self.port = host, port
        self.ftp = None
        self.made = set()

    def connect(self):
        self.close()
        self.ftp = ftplib.FTP()
        self.ftp.connect(self.host, self.port, timeout=30)
        self.ftp.login()  # ftpd takes any user
        self.ftp.set_pasv(True)

    def close(self):
        if self.ftp:
            try:
                self.ftp.quit()
            except (ftplib.all_errors):
                pass
        self.ftp = None

    def retry(self, fn):
        for attempt in range(3):
            try:
                if not self.ftp:
                    self.connect()
                return fn()
            except (ftplib.error_temp, OSError, EOFError) as e:
                if attempt == 2:
                    raise
                print(f'  (connection trouble: {e}; reconnecting)')
                self.ftp = None
                time.sleep(1 + attempt)

    def makedirs(self, remote_dir):
        parts = [p for p in remote_dir.split('/') if p]
        path = ''
        for p in parts:
            path = f'{path}/{p}'
            if path in self.made:
                continue
            try:
                self.retry(lambda: self.ftp.mkd(path))
            except ftplib.error_perm:
                pass  # already there
            self.made.add(path)

    def upload(self, local, remote):
        self.makedirs(posixpath.dirname('/' + remote))
        def send():
            with open(local, 'rb') as f:
                self.ftp.storbinary(f'STOR /{remote}', f, blocksize=64 * 1024)
        self.retry(send)

    def delete(self, remote):
        try:
            self.retry(lambda: self.ftp.delete('/' + remote))
        except ftplib.error_perm:
            pass  # already gone

    def walk_dirs(self, remote_dir):
        """Every folder under remote_dir, deepest first."""
        out = []
        try:
            listing = self.retry(lambda: list(self.ftp.mlsd('/' + remote_dir, facts=['type'])))
        except ftplib.error_perm:
            return out
        for name, facts in listing:
            if name not in ('.', '..') and facts.get('type') == 'dir':
                path = f'{remote_dir}/{name}'
                out += self.walk_dirs(path) + [path]
        return out

    def remove_dir(self, remote):
        try:
            self.retry(lambda: self.ftp.rmd('/' + remote))
        except ftplib.error_perm:
            pass  # not empty or gone

    def walk_files(self, remote_dir):
        """Every file under remote_dir (MLSD, which ftpd supports)."""
        out = []
        def entries(path):
            return list(self.ftp.mlsd('/' + path, facts=['type']))
        try:
            listing = self.retry(lambda: entries(remote_dir))
        except ftplib.error_perm:
            return out  # no such folder
        for name, facts in listing:
            if name in ('.', '..'):
                continue
            path = f'{remote_dir}/{name}'
            if facts.get('type') == 'dir':
                out += self.walk_files(path)
            elif facts.get('type') == 'file':
                out.append(path)
        return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('host')
    ap.add_argument('--port', type=int, default=5000)
    ap.add_argument('--state')
    ap.add_argument('--dir', action='append', default=[], help='LOCAL_DIR=REMOTE_DIR')
    ap.add_argument('--file', action='append', default=[], help='LOCAL_FILE=REMOTE_FILE')
    ap.add_argument('--mkdir', action='append', default=[])
    ap.add_argument('--clean', action='append', default=[])
    args = ap.parse_args()

    state_path = args.state or os.path.join('work', 'ftp-state', f'{args.host}.json')
    try:
        with open(state_path, encoding='utf-8') as f:
            state = json.load(f)
    except (OSError, ValueError):
        state = {}

    def save_state():
        os.makedirs(os.path.dirname(state_path) or '.', exist_ok=True)
        tmp = state_path + '.tmp'
        with open(tmp, 'w', encoding='utf-8') as f:
            json.dump(state, f, indent=0, sort_keys=True)
        os.replace(tmp, state_path)

    # What should be on the console: remote path -> local file.
    wanted = {}
    managed_dirs = []
    for spec in args.dir:
        local, remote = spec.split('=', 1)
        remote = remote.strip('/')
        managed_dirs.append(remote)
        if not os.path.isdir(local):
            sys.exit(f'no folder {local}')
        for dirpath, _, files in os.walk(local):
            for name in files:
                lp = os.path.join(dirpath, name)
                rel = os.path.relpath(lp, local).replace(os.sep, '/')
                wanted[f'{remote}/{rel}'] = lp
    for spec in args.file:
        local, remote = spec.split('=', 1)
        if not os.path.isfile(local):
            sys.exit(f'no file {local}')
        wanted[remote.strip('/')] = local

    console = Console(args.host, args.port)
    print(f'Connecting to ftpd at {args.host}:{args.port}...')
    try:
        console.connect()
    except OSError as e:
        sys.exit(f"Can't reach {args.host}:{args.port} ({e}). Is ftpd running on the console, "
                 f"and is that its address (ftpd shows it at the top)?")

    for remote_dir in args.clean:
        remote_dir = remote_dir.strip('/')
        files = console.walk_files(remote_dir)
        print(f'Cleaning {remote_dir}: {len(files)} file(s)')
        for path in files:
            console.delete(path)
        # The emptied folders go too, so the upload makes them anew (a full
        # reset).
        for path in console.walk_dirs(remote_dir):
            console.remove_dir(path)
        for key in [k for k in state if k == remote_dir or k.startswith(remote_dir + '/')]:
            del state[key]
        save_state()

    for d in args.mkdir:
        console.makedirs('/' + d.strip('/'))

    # Gone locally: delete what we sent before under the managed folders.
    stale = [k for k in state if k not in wanted and any(k.startswith(d + '/') for d in managed_dirs)]
    for path in stale:
        console.delete(path)
        del state[path]
    if stale:
        print(f'Deleted {len(stale)} old file(s) on the console')
        save_state()

    todo = []
    for remote, local in sorted(wanted.items()):
        size = os.path.getsize(local)
        digest = sha1_of(local)
        rec = state.get(remote)
        if rec and rec.get('size') == size and rec.get('sha1') == digest:
            continue
        todo.append((remote, local, size, digest))

    total = sum(t[2] for t in todo)
    print(f'{len(wanted)} file(s) wanted, {len(todo)} to send ({total / 1048576:.1f} MB); '
          f'{len(wanted) - len(todo)} unchanged')
    sent = 0
    t0 = time.time()
    for i, (remote, local, size, digest) in enumerate(todo, 1):
        console.upload(local, remote)
        state[remote] = {'size': size, 'sha1': digest}
        save_state()
        sent += size
        rate = sent / max(time.time() - t0, 0.001) / 1048576
        print(f'  [{i}/{len(todo)}] {remote} ({size / 1048576:.2f} MB, {rate:.2f} MB/s)')
    console.close()
    elapsed = time.time() - t0
    print(f'Done: {sent / 1048576:.1f} MB in {elapsed:.0f} s')


if __name__ == '__main__':
    main()
