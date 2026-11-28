#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real controlling-terminal confirmation through the production flashing CLI.

Only Linux device inventory, block identity and block ioctls are simulated.
Terminal opens/buffering, snapshots, MGFS checking, transfer and GPT readback
use real unprivileged descriptors. No physical device or sudo is used.
"""
import argparse
from contextlib import nullcontext
import errno
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
if os.name == 'nt':
    import ctypes
    from ctypes import wintypes
    import queue
    import threading
else:
    import fcntl
    import pty
    import select
    import termios
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
CASE_TIMEOUT_SECONDS = 180 if os.name == 'nt' else 30
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'tests' / 'shared'))
from host_positional_io import install as install_positional_io
install_positional_io()
import flash_usb_test as fixtures
if os.name == 'nt':
    sys.path.insert(0, str(ROOT / 'tests' / 'guest'))
    import windows_job


def _prepare_windows_flash_module(flash):
    """Provide Linux identity/descriptor seams over disposable image files."""
    if not hasattr(os, 'makedev'):
        os.makedev = lambda major, minor: (major << 8) | minor
        os.major = lambda device: int(device) >> 8
        os.minor = lambda device: int(device) & 0xff
    if not hasattr(os, 'O_CLOEXEC'):
        os.O_CLOEXEC = 0x80000
    if not hasattr(os, 'O_NOFOLLOW'):
        os.O_NOFOLLOW = 0x20000
    if flash.fcntl is None:
        flash.fcntl = SimpleNamespace(LOCK_SH=1, LOCK_EX=2, LOCK_NB=4,
                                      flock=lambda *_: None, ioctl=None)
    flash.sys = SimpleNamespace(platform='linux', stdout=sys.stdout,
                                stderr=sys.stderr)


def _windows_open_flags(flags):
    return (flags & ~(getattr(os, 'O_CLOEXEC', 0) |
                      getattr(os, 'O_NOFOLLOW', 0))) | getattr(os, 'O_BINARY', 0)


if os.name == 'nt':
    _kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    _HANDLE = wintypes.HANDLE
    _DWORD = wintypes.DWORD
    _PSEUDOCONSOLE_ATTRIBUTE = 0x00020016
    _EXTENDED_STARTUPINFO_PRESENT = 0x00080000
    _CREATE_SUSPENDED = 0x00000004
    _SYNCHRONIZE = 0x00100000
    _WAIT_OBJECT_0 = 0

    class _Coord(ctypes.Structure):
        _fields_ = [('X', ctypes.c_short), ('Y', ctypes.c_short)]

    class _StartupInfoW(ctypes.Structure):
        _fields_ = [
            ('cb', _DWORD), ('lpReserved', wintypes.LPWSTR),
            ('lpDesktop', wintypes.LPWSTR), ('lpTitle', wintypes.LPWSTR),
            ('dwX', _DWORD), ('dwY', _DWORD), ('dwXSize', _DWORD),
            ('dwYSize', _DWORD), ('dwXCountChars', _DWORD),
            ('dwYCountChars', _DWORD), ('dwFillAttribute', _DWORD),
            ('dwFlags', _DWORD), ('wShowWindow', wintypes.WORD),
            ('cbReserved2', wintypes.WORD), ('lpReserved2', ctypes.c_void_p),
            ('hStdInput', _HANDLE), ('hStdOutput', _HANDLE),
            ('hStdError', _HANDLE),
        ]

    class _StartupInfoExW(ctypes.Structure):
        _fields_ = [('StartupInfo', _StartupInfoW),
                    ('lpAttributeList', ctypes.c_void_p)]

    class _ProcessInformation(ctypes.Structure):
        _fields_ = [('hProcess', _HANDLE), ('hThread', _HANDLE),
                    ('dwProcessId', _DWORD), ('dwThreadId', _DWORD)]

    _kernel32.CreatePipe.argtypes = [ctypes.POINTER(_HANDLE),
        ctypes.POINTER(_HANDLE), ctypes.c_void_p, _DWORD]
    _kernel32.CreatePipe.restype = wintypes.BOOL
    _kernel32.CreatePseudoConsole.argtypes = [_Coord, _HANDLE, _HANDLE,
        _DWORD, ctypes.POINTER(_HANDLE)]
    _kernel32.CreatePseudoConsole.restype = ctypes.c_long
    _kernel32.ClosePseudoConsole.argtypes = [_HANDLE]
    _kernel32.ClosePseudoConsole.restype = None
    _kernel32.InitializeProcThreadAttributeList.argtypes = [ctypes.c_void_p,
        _DWORD, _DWORD, ctypes.POINTER(ctypes.c_size_t)]
    _kernel32.InitializeProcThreadAttributeList.restype = wintypes.BOOL
    _kernel32.UpdateProcThreadAttribute.argtypes = [ctypes.c_void_p, _DWORD,
        ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_size_t)]
    _kernel32.UpdateProcThreadAttribute.restype = wintypes.BOOL
    _kernel32.DeleteProcThreadAttributeList.argtypes = [ctypes.c_void_p]
    _kernel32.DeleteProcThreadAttributeList.restype = None
    _kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR,
        ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL, _DWORD, ctypes.c_void_p,
        wintypes.LPCWSTR, ctypes.POINTER(_StartupInfoExW),
        ctypes.POINTER(_ProcessInformation)]
    _kernel32.CreateProcessW.restype = wintypes.BOOL
    _kernel32.ReadFile.argtypes = [_HANDLE, ctypes.c_void_p, _DWORD,
        ctypes.POINTER(_DWORD), ctypes.c_void_p]
    _kernel32.ReadFile.restype = wintypes.BOOL
    _kernel32.WriteFile.argtypes = [_HANDLE, ctypes.c_void_p, _DWORD,
        ctypes.POINTER(_DWORD), ctypes.c_void_p]
    _kernel32.WriteFile.restype = wintypes.BOOL
    _kernel32.WaitForSingleObject.argtypes = [_HANDLE, _DWORD]
    _kernel32.WaitForSingleObject.restype = _DWORD
    _kernel32.GetExitCodeProcess.argtypes = [_HANDLE, ctypes.POINTER(_DWORD)]
    _kernel32.GetExitCodeProcess.restype = wintypes.BOOL
    _kernel32.TerminateProcess.argtypes = [_HANDLE, _DWORD]
    _kernel32.TerminateProcess.restype = wintypes.BOOL
    _kernel32.CloseHandle.argtypes = [_HANDLE]
    _kernel32.CloseHandle.restype = wintypes.BOOL


    def _windows_error(message):
        return OSError(ctypes.get_last_error(), message)


    class _TeeStream:
        """Mirror child terminal text for the parent test without losing TTY state."""
        def __init__(self, stream, transcript, is_tty=None):
            self.stream = stream
            self.terminal = is_tty
            self.transcript = Path(transcript).open('a', encoding='utf-8')

        def write(self, text):
            self.stream.write(text)
            self.transcript.write(text)
            return len(text)

        def flush(self):
            self.stream.flush()
            self.transcript.flush()

        def isatty(self):
            return self.stream.isatty() if self.terminal is None else self.terminal

        def __enter__(self):
            return self

        def __exit__(self, *_):
            self.flush()
            self.transcript.close()


    class _TerminalEOFReader:
        """Represent terminal EOF where Windows console EOF keys vary by host."""
        def isatty(self):
            return True

        def readline(self):
            return ''

        def __enter__(self):
            return self

        def __exit__(self, *_):
            return False


    class _TerminalInterruptReader:
        """Inject Python's interrupt at the terminal read boundary.

        ConPTY input is a VT byte stream; ETX is delivered as text and does not
        raise CTRL+C for a process blocked in ReadConsole. Keep the prompt and
        CLI process real, and exercise the same KeyboardInterrupt path that a
        console interrupt reaches on hosts with native PTYs.
        """
        def isatty(self):
            return True

        def readline(self):
            raise KeyboardInterrupt

        def __enter__(self):
            return self

        def __exit__(self, *_):
            return False


    def _create_junction(link, target):
        """Create a directory reparse point without symlink privileges."""
        link, target = str(link), str(Path(target).resolve())
        # mklink /J uses the Windows junction implementation and needs no
        # symlink privilege, unlike os.symlink on many developer machines.
        command = f'cmd.exe /d /s /c mklink /J "{link}" "{target}"'
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode:
            raise OSError(result.stderr or result.stdout or
                          'creating test directory junction failed')


    class _ConPty:
        """A bounded native pseudoconsole session used only by this test."""
        def __init__(self, command):
            self.output = queue.Queue()
            self.handles = []
            self.pseudoconsole = _HANDLE()
            self.process = None
            self.thread = None
            self.job = None
            self.job_owner = None
            self.terminated_descendants = False
            self.closed = False
            input_read, input_write = _HANDLE(), _HANDLE()
            output_read, output_write = _HANDLE(), _HANDLE()
            if not _kernel32.CreatePipe(ctypes.byref(input_read),
                                        ctypes.byref(input_write), None, 0):
                raise _windows_error('creating ConPTY input pipe failed')
            if not _kernel32.CreatePipe(ctypes.byref(output_read),
                                        ctypes.byref(output_write), None, 0):
                _kernel32.CloseHandle(input_read); _kernel32.CloseHandle(input_write)
                raise _windows_error('creating ConPTY output pipe failed')
            self.input = input_write
            self.output_handle = output_read
            hr = _kernel32.CreatePseudoConsole(_Coord(80, 25), input_read,
                                               output_write, 0,
                                               ctypes.byref(self.pseudoconsole))
            _kernel32.CloseHandle(input_read)
            _kernel32.CloseHandle(output_write)
            if hr != 0:
                _kernel32.CloseHandle(input_write); _kernel32.CloseHandle(output_read)
                raise OSError(hr, 'CreatePseudoConsole failed')
            size = ctypes.c_size_t()
            _kernel32.InitializeProcThreadAttributeList(None, 1, 0,
                                                        ctypes.byref(size))
            storage = ctypes.create_string_buffer(size.value)
            attr_list = ctypes.cast(storage, ctypes.c_void_p)
            if not _kernel32.InitializeProcThreadAttributeList(attr_list, 1, 0,
                                                               ctypes.byref(size)):
                self.close()
                raise _windows_error('initializing ConPTY process attributes failed')
            try:
                pc = self.pseudoconsole
                if not _kernel32.UpdateProcThreadAttribute(attr_list, 0,
                        _PSEUDOCONSOLE_ATTRIBUTE, pc,
                        ctypes.sizeof(pc), None, None):
                    raise _windows_error('setting ConPTY process attribute failed')
                startup = _StartupInfoExW()
                startup.StartupInfo.cb = ctypes.sizeof(startup)
                startup.lpAttributeList = attr_list
                process_info = _ProcessInformation()
                command_line = ctypes.create_unicode_buffer(
                    subprocess.list2cmdline(command))
                self.job = windows_job._new_job()
                if not _kernel32.CreateProcessW(None, command_line, None,
                        None, False, _EXTENDED_STARTUPINFO_PRESENT | _CREATE_SUSPENDED, None,
                        str(ROOT), ctypes.byref(startup),
                        ctypes.byref(process_info)):
                    raise _windows_error('starting ConPTY test child failed')
                self.process = process_info.hProcess
                self.thread = process_info.hThread
                if not windows_job._assign_job(self.job, self.process):
                    raise windows_job.ctypes.WinError(
                        windows_job.ctypes.get_last_error(),
                        'assigning ConPTY child to its owned job failed')
                self.job_owner = SimpleNamespace(
                    _mangrove_job=self.job, poll=self.poll,
                    wait=self._wait_for_job_owner)
                windows_job._resume_initial_thread(process_info.dwProcessId)
            except BaseException:
                if self.process:
                    _kernel32.TerminateProcess(self.process, 1)
                    _kernel32.WaitForSingleObject(self.process, 5000)
                if self.job:
                    windows_job._terminate_job(self.job, 1)
                    windows_job._close_handle(self.job)
                    self.job = None
                raise
            finally:
                _kernel32.DeleteProcThreadAttributeList(attr_list)
            self.reader = threading.Thread(target=self._drain, daemon=True)
            self.reader.start()

        def _drain(self):
            buffer = ctypes.create_string_buffer(4096)
            count = _DWORD()
            while _kernel32.ReadFile(self.output_handle, buffer, len(buffer),
                                     ctypes.byref(count), None) and count.value:
                self.output.put(buffer.raw[:count.value])
            self.output.put(None)

        def send(self, data):
            raw = data.encode('utf-8') if isinstance(data, str) else data
            offset = 0
            while offset < len(raw):
                written = _DWORD()
                chunk = raw[offset:offset + 4096]
                source = ctypes.create_string_buffer(chunk)
                if not _kernel32.WriteFile(self.input, source, len(chunk),
                                           ctypes.byref(written), None):
                    raise _windows_error('writing to ConPTY failed')
                if not written.value:
                    raise OSError('ConPTY accepted a zero-byte write')
                offset += written.value

        def poll(self):
            if _kernel32.WaitForSingleObject(self.process, 0) == 0:
                code = _DWORD()
                if not _kernel32.GetExitCodeProcess(self.process, ctypes.byref(code)):
                    raise _windows_error('reading ConPTY child status failed')
                return code.value
            return None

        def wait(self, milliseconds):
            result = _kernel32.WaitForSingleObject(self.process, milliseconds)
            if result != 0:
                return None
            return self.poll()

        def _wait_for_job_owner(self, timeout=None):
            milliseconds = 5000 if timeout is None else max(0, int(timeout * 1000))
            status = _kernel32.WaitForSingleObject(self.process, milliseconds)
            if status != _WAIT_OBJECT_0:
                raise subprocess.TimeoutExpired('ConPTY process tree', timeout)
            return self.poll()

        def terminate(self):
            if self.job_owner is not None:
                self.terminated_descendants = windows_job.terminate(self.job_owner)
                self.job = None
                self.job_owner = None

        def close(self):
            if self.closed:
                return
            self.closed = True
            if self.process:
                self.terminate()
            if self.pseudoconsole:
                _kernel32.ClosePseudoConsole(self.pseudoconsole)
            if self.reader:
                self.reader.join(timeout=5)
            for handle in (self.input, self.output_handle, self.thread, self.process):
                if handle:
                    _kernel32.CloseHandle(handle)

        def __enter__(self):
            return self

        def __exit__(self, *_):
            self.close()


def load_source(path):
    spec = importlib.util.spec_from_file_location('flash_usb_tty_production', path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    fixtures.flash = module
    return module


def fingerprint(path, compact_bytes):
    """All possible transfer regions plus a stale gap marker, without a 15GB read."""
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for offset, size in ((0, compact_bytes), (compact_bytes+1048576, 512),
                             (path.stat().st_size-16896, 16896)):
            source.seek(offset)
            while size:
                data = source.read(min(size, 1048576))
                assert data
                digest.update(data); size -= len(data)
    info = path.stat()
    return digest.hexdigest(), info.st_size, info.st_mtime_ns, info.st_ctime_ns


def child(args):
    flash = load_source(args.source)
    original_path_join = Path.__truediv__
    if os.name == 'nt':
        _prepare_windows_flash_module(flash)
        def windows_path_join(path, component):
            if (path.name == 'block' and path.parent.name == 'dev' and
                    path.parent.parent.name == 'sys' and
                    isinstance(component, str) and ':' in component):
                component = component.replace(':', '_')
            return original_path_join(path, component)
        Path.__truediv__ = windows_path_join
    work = args.work
    if os.name == 'nt':
        def directory_junction(path, target, target_is_directory=False):
            assert Path(target).is_dir(), 'FakeLinux uses directory links only'
            _create_junction(path, target)
        with patch.object(Path, 'symlink_to', directory_junction):
            env = fixtures.FakeLinux(work/'linux')
    else:
        env = fixtures.FakeLinux(work/'linux')
    size = 30629376*512
    with env.path.open('r+b') as disk:
        fixtures.resize_sparse_image(disk.fileno(), size)
        for index, offset in enumerate((0, 2048*512, 133120*512,
                                       flash.COMPACT_BYTES-16896,
                                       flash.COMPACT_BYTES+1048576, size-16896)):
            os.pwrite(disk.fileno(), bytes([65+index])*512, offset)
    before = fingerprint(env.path, flash.COMPACT_BYTES)
    real_open, real_stat = os.open, os.fstat
    real_read, real_write = os.pread, os.pwrite
    real_inspect = flash.inspect_device
    active = {'fd':None}
    counts = {'opens':[], 'pwrite_calls':0, 'written':0, 'read':0,
              'invalidations':[], 'inspections':0}

    def opened(path, flags, *a, **kw):
        native_flags = _windows_open_flags(flags) if os.name == 'nt' else flags
        fd = real_open(path, native_flags, *a, **kw)
        if Path(path) == env.path:
            counts['opens'].append(flags); active['fd'] = fd
        elif fd == active['fd']:
            active['fd'] = None
        return fd

    def fd_stat(fd):
        value = real_stat(fd)
        if fd == active['fd']:
            return SimpleNamespace(st_mode=stat.S_IFBLK|0o600, st_rdev=os.makedev(8,0))
        return value

    def inspect(*a, **kw):
        counts['inspections'] += 1
        value = real_inspect(env.path, expect_model='Cruzer Blade', sys_root=env.sys,
                             proc_root=env.proc, stat_path=env.stat)
        if args.child == 'identity-change' and counts['inspections'] == 3:
            raise flash.FlashError('injected identity change after confirmation')
        return value

    def read(fd, size, offset):
        data = real_read(fd, size, offset)
        if fd == active['fd']: counts['read'] += len(data)
        return data

    def write(fd, data, offset):
        assert fd == active['fd'], 'unexpected non-target positioned write'
        counts['pwrite_calls'] += 1
        count = real_write(fd, data, offset)
        counts['written'] += count
        return count

    def ioctl(fd, command):
        assert fd == active['fd'] and command == 0x1261
        counts['invalidations'].append(command)

    scratch = work/'scratch'; scratch.mkdir()
    argv = ['--image',str(args.image),'--device',str(env.path),
            '--expect-model','Cruzer Blade','--mgfsck',str(args.mgfsck)]
    if os.name == 'nt':
        if args.stdin_mode != 'tty':
            sys.stdin = io.StringIO(args.stdin_data)
        stdout_capture = io.StringIO() if args.redirected_stdout else None
        if stdout_capture is not None:
            sys.stdout = stdout_capture

        def tty_open(path, *open_args, **open_kwargs):
            if path == '/dev/tty':
                if not args.controlling:
                    raise OSError(errno.ENXIO, 'no controlling console')
                mode = open_args[0] if open_args else open_kwargs.get('mode', 'r')
                if mode.startswith('r') and args.child == 'terminal-eof':
                    return _TerminalEOFReader()
                if mode.startswith('r') and args.child == 'terminal-interrupt':
                    return _TerminalInterruptReader()
                console = 'CONIN$' if mode.startswith('r') else 'CONOUT$'
                stream = real_builtin_open(console, *open_args, **open_kwargs)
                return (_TeeStream(stream, work/'terminal.output')
                        if mode.startswith('w') else stream)
            return real_builtin_open(path, *open_args, **open_kwargs)

        import builtins
        real_builtin_open = builtins.open
        if args.stdin_mode == 'tty':
            sys.stdin = real_builtin_open('CONIN$', 'r', encoding='utf-8')
        if stdout_capture is None:
            terminal_log = work/'terminal.output'
            sys.stdout = _TeeStream(sys.stdout, terminal_log, is_tty=True)
            sys.stderr = _TeeStream(sys.stderr, terminal_log, is_tty=True)
        flash.sys = SimpleNamespace(platform='linux', stdout=sys.stdout,
                                    stderr=sys.stderr)
        tty_open_patch = patch('builtins.open', side_effect=tty_open)
    else:
        stdout_capture = None
        tty_open_patch = nullcontext()
    result = {'euid':os.geteuid() if hasattr(os, 'geteuid') else None,
              'stdin_tty':sys.stdin.isatty(),
              'stdout_tty':sys.stdout.isatty(), 'counts':counts}
    try:
        with patch.dict(os.environ, {'TMPDIR':str(scratch)}), \
             patch.object(flash, 'inspect_device', side_effect=inspect), \
             patch.object(flash, 'geometry', return_value=(size,512,512,0)), \
             patch.object(flash.os, 'open', side_effect=opened), \
             patch.object(flash.os, 'fstat', side_effect=fd_stat), \
             patch.object(flash.os, 'pread', side_effect=read), \
             patch.object(flash.os, 'pwrite', side_effect=write), \
             patch.object(flash.fcntl, 'ioctl', side_effect=ioctl), \
             tty_open_patch:
            result['cli_rc'] = flash.main(argv)
        if stdout_capture is not None:
            (work/'redirected.stdout').write_text(stdout_capture.getvalue())
        active['fd'] = None
        result['destination_unchanged'] = fingerprint(env.path,flash.COMPACT_BYTES) == before
        result['scratch_clean'] = not list(scratch.iterdir())
        assert result['scratch_clean']
        assert len(counts['opens']) == 1
        flags = counts['opens'][0]
        assert flags & os.O_EXCL and flags & os.O_NOFOLLOW
        assert not flags & (os.O_TRUNC|os.O_CREAT)
        if result['cli_rc'] == 0:
            with env.path.open('rb') as disk, args.image.open('rb') as source:
                observed = flash.load_gpt(lambda o,n:flash.read_exact(disk.fileno(),o,n),size)
                original = flash.load_gpt(lambda o,n:flash.read_exact(source.fileno(),o,n),
                                          flash.COMPACT_BYTES,compact=True)
            assert observed.entries == original.entries
            assert observed.primary[56:72] == original.primary[56:72]
            assert flash.u64(observed.primary,32) == 30629375
            assert counts['written'] == 135318016 and counts['read'] == 135334400
            assert counts['invalidations'] == [0x1261]
            result['gpt_and_contents_verified'] = True
        else:
            assert counts['pwrite_calls'] == 0 and counts['written'] == 0
            assert result['destination_unchanged']
        (work/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    finally:
        env.path.unlink()
        if os.name == 'nt':
            Path.__truediv__ = original_path_join


def run_conpty_case(command, name, reply, token):
    transcript = bytearray()
    prompt_seen = False
    deadline = time.monotonic() + 30
    with _ConPty(command) as process:
        while process.poll() is None:
            while True:
                try:
                    data = process.output.get_nowait()
                except queue.Empty:
                    break
                if data is None:
                    break
                transcript.extend(data)
            assert len(transcript) < 65536, 'unbounded child output'
            if time.monotonic() > deadline:
                process.terminate()
                raise TimeoutError(f'{name}: ConPTY child stalled')
            if not prompt_seen and b'to overwrite this USB: ' in transcript:
                prompt_seen = True
                if reply == 'accept': process.send(token + '\r\n')
                elif reply == 'wrong': process.send(b'yes\r\n')
                elif reply == 'eof': process.send(b'\x1a\r\n')
                elif reply == 'interrupt': pass
                elif reply is not None:
                    raise AssertionError(f'{name}: unexpected terminal response')
            if process.wait(20) is None:
                time.sleep(0.01)
        status = process.poll()
        assert status is not None
        process.close()
        while True:
            try:
                data = process.output.get_nowait()
            except queue.Empty:
                break
            if data is None:
                break
            transcript.extend(data)
    return status, transcript, prompt_seen


def run_case(work, output, source, image, checker, name, stdin_mode, reply,
             expected, controlling=True, redirected=False):
    folder = work/name; folder.mkdir()
    master = slave = None
    token = f'ERASE {folder / "linux" / "dev" / "usb"} serial-123'

    def session():
        os.setsid()
        if controlling: fcntl.ioctl(slave,termios.TIOCSCTTY,0)

    command = [sys.executable,str(Path(__file__).resolve()),'--child',name,
               '--work',str(folder),'--source',str(source),'--image',str(image),
               '--mgfsck',str(checker)]
    if os.name == 'nt':
        command += ['--stdin-mode', stdin_mode,
                    '--stdin-data', token + '\n' if stdin_mode == 'pipe' else '',
                    '--controlling' if controlling else '--no-controlling']
        if redirected:
            command.append('--redirected-stdout')
    process = None
    transcript = bytearray()
    prompt_seen = False
    try:
        if os.name == 'nt':
            process = _ConPty(command)
            # Every case independently snapshots/checks a 135 MB filesystem
            # image and fingerprints every possible write region. Windows file
            # filters can make that bounded work take longer than the Linux
            # 30-second limit; mgfsck itself remains capped at 120 seconds.
            deadline = time.monotonic() + CASE_TIMEOUT_SECONDS
            log_path = folder/'terminal.output'
            log_offset = 0
            while process.poll() is None:
                while True:
                    try:
                        data = process.output.get_nowait()
                    except queue.Empty:
                        break
                    if data is None:
                        break
                    transcript.extend(data)
                if log_path.exists():
                    logged = log_path.read_bytes()
                    transcript.extend(logged[log_offset:])
                    log_offset = len(logged)
                assert len(transcript) < 65536, 'unbounded child output'
                if time.monotonic() > deadline:
                    process.terminate()
                    process.close()
                    while True:
                        try:
                            data = process.output.get_nowait()
                        except queue.Empty:
                            break
                        if data is None:
                            break
                        transcript.extend(data)
                    if log_path.exists():
                        logged = log_path.read_bytes()
                        transcript.extend(logged[log_offset:])
                    text = transcript.decode(errors='replace')
                    if output:
                        (output/f'{name}.log').write_text(text)
                    raise TimeoutError(
                        f'{name}: ConPTY child stalled; prompt_seen={prompt_seen}; '
                        f'transcript_tail={text[-2048:]!r}')
                if not prompt_seen and b'to overwrite this USB: ' in transcript:
                    prompt_seen = True
                    if reply == 'accept': process.send(token + '\r\n')
                    elif reply == 'wrong': process.send(b'yes\r\n')
                    elif reply == 'eof': process.send(b'\x1a\r\n')
                    elif reply == 'interrupt': pass
                    elif reply is not None:
                        raise AssertionError(f'{name}: unexpected terminal response')
                process.wait(20)
                time.sleep(0.01)
            status = process.poll()
            assert status is not None
            process.close()
            while True:
                try:
                    data = process.output.get_nowait()
                except queue.Empty:
                    break
                if data is None:
                    break
                transcript.extend(data)
            if log_path.exists():
                logged = log_path.read_bytes()
                transcript.extend(logged[log_offset:])
            redirected_log = folder/'redirected.stdout'
            if redirected_log.exists():
                transcript.extend(redirected_log.read_bytes())
            returncode = status
        else:
            master, slave = pty.openpty()
            process = subprocess.Popen(command, preexec_fn=session, pass_fds=(slave,),
                stdin=slave if stdin_mode=='tty' else
                      subprocess.PIPE if stdin_mode=='pipe' else subprocess.DEVNULL,
                stdout=subprocess.PIPE if redirected else slave,
                stderr=subprocess.PIPE if redirected else slave)
            os.close(slave); slave = None
            if stdin_mode == 'pipe':
                # Even an exact token on stdin cannot approve a write.
                process.stdin.write((token+'\n').encode()); process.stdin.close()
                process.stdin = None
            deadline = time.monotonic()+30
            while True:
                assert len(transcript) < 65536, 'unbounded child output'
                if time.monotonic() > deadline: raise TimeoutError(f'{name}: terminal child stalled')
                if select.select([master],[],[],.05)[0]:
                    try: data = os.read(master,4096)
                    except OSError as error:
                        if error.errno != errno.EIO: raise
                        data = b''
                    if data: transcript.extend(data)
                    elif process.poll() is not None: break
                if not prompt_seen and b'to overwrite this USB: ' in transcript:
                    prompt_seen = True
                    if reply == 'accept': os.write(master,(token+'\n').encode())
                    elif reply == 'wrong': os.write(master,b'yes\n')
                    elif reply == 'eof': os.write(master,b'\x04')
                    elif reply == 'interrupt': process.send_signal(signal.SIGINT)
                    else: raise AssertionError(f'{name}: unexpected confirmation prompt')
                if process.poll() is not None: break
            stdout, stderr = process.communicate(timeout=5)
            transcript.extend(stdout or b''); transcript.extend(stderr or b'')
            returncode = process.returncode
        text = transcript.decode(errors='replace')
        if output: (output/f'{name}.log').write_text(text)
        assert returncode == 0, f'child status {returncode}: {text}'
        result = json.loads((folder/'result.json').read_text())
        if output: (output/f'{name}.json').write_text(json.dumps(result,indent=2)+'\n')
        assert result['cli_rc'] == expected, text
        assert result['stdin_tty'] == (stdin_mode=='tty')
        assert result['stdout_tty'] != redirected
        assert prompt_seen == (controlling and name != 'before-fix')
        assert ('VERIFIED:' in text) == (expected==0)
        if name == 'before-fix': assert 'File or stream is not seekable' in text
        if name == 'identity-change': assert 'identity change after confirmation' in text
        if name == 'terminal-interrupt':
            assert 'flash-usb: FAILED: interrupted by user' in text
        return {'case':name,'stdin':stdin_mode,'controlling_tty':controlling,
                'cli_rc':result['cli_rc'],'writes':result['counts']['written'],
                'unchanged':result['destination_unchanged']}
    finally:
        if os.name == 'nt' and process is not None:
            process.close()
        elif process is not None:
            if process.poll() is None:
                process.kill()
            process.wait()
        if slave is not None: os.close(slave)
        if master is not None: os.close(master)


def windows_job_descendant_test():
    """Require ConPTY timeout cleanup to terminate a spawned checker child."""
    with tempfile.TemporaryDirectory(prefix='mangrove-conpty-job-') as directory:
        pid_file = Path(directory) / 'checker.pid'
        script = ('import pathlib,subprocess,sys,time; '
              'child=subprocess.Popen([sys.executable,"-c",'
              '"import time; time.sleep(30)"]); '
              'pathlib.Path(' + repr(str(pid_file)) + ').write_text(str(child.pid)); '
              'time.sleep(30)')
        with _ConPty([sys.executable, '-c', script]) as process:
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline and not pid_file.exists():
                assert process.poll() is None, 'ConPTY test leader exited before spawning checker'
                time.sleep(0.02)
            assert pid_file.is_file(), 'ConPTY descendant did not record its process ID'
            child_pid = int(pid_file.read_text())
            child = windows_job._open_process(_SYNCHRONIZE, False, child_pid)
            assert child, 'spawned checker process could not be opened for wait'
            try:
                process.terminate()
                assert process.terminated_descendants, 'timeout cleanup found no live job processes'
                status = windows_job._wait_for_single_object(child, 5000)
                assert status == _WAIT_OBJECT_0, 'spawned checker survived ConPTY job termination'
            finally:
                windows_job._close_handle(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mkmgfs',type=Path)
    parser.add_argument('--mgfsck',type=Path,required=True)
    parser.add_argument('--image',type=Path)
    parser.add_argument('--source',type=Path,default=ROOT/'tools/flash_usb.py')
    parser.add_argument('--legacy-source',type=Path)
    parser.add_argument('--output',type=Path)
    parser.add_argument('--child',help=argparse.SUPPRESS)
    parser.add_argument('--work',type=Path,help=argparse.SUPPRESS)
    parser.add_argument('--stdin-mode',choices=('tty','pipe','null'),
                        default='tty',help=argparse.SUPPRESS)
    parser.add_argument('--stdin-data',default='',help=argparse.SUPPRESS)
    parser.add_argument('--redirected-stdout',action='store_true',
                        help=argparse.SUPPRESS)
    terminal = parser.add_mutually_exclusive_group()
    terminal.add_argument('--controlling',action='store_true',
                          help=argparse.SUPPRESS)
    terminal.add_argument('--no-controlling',action='store_true',
                          help=argparse.SUPPRESS)
    args = parser.parse_args()
    args.controlling = args.controlling or not args.no_controlling
    if args.child:
        child(args); return
    if os.name == 'nt':
        windows_job_descendant_test()
    if not args.image and not args.mkmgfs: parser.error('provide --image or --mkmgfs')
    if args.output: args.output.mkdir(parents=True,exist_ok=False)
    scratch = Path(os.environ.get('TMPDIR',ROOT/'build/flash-usb-tests'))
    scratch.mkdir(parents=True,exist_ok=True)
    assert shutil.disk_usage(scratch).free >= fixtures.flash.COMPACT_BYTES*3
    summaries = []
    with tempfile.TemporaryDirectory(prefix='tty-',dir=scratch) as temporary:
        work = Path(temporary).resolve()
        image = args.image.resolve() if args.image else fixtures.fixture_image(work,args.mkmgfs.resolve())
        def run(name, stdin, reply, expected, **kw):
            summaries.append(run_case(work,args.output,args.source.resolve(),image,
                                      args.mgfsck.resolve(),name,stdin,reply,expected,**kw))
        if args.legacy_source:
            summaries.append(run_case(work,args.output,args.legacy_source.resolve(),image,
                args.mgfsck.resolve(),'before-fix','tty',None,1))
        run('terminal-accept','tty','accept',0)
        run('terminal-decline','tty','wrong',1)
        run('terminal-eof','tty','eof',1)
        run('terminal-interrupt','tty','interrupt',1)
        run('pipe-accept','pipe','accept',0)
        run('pipe-cannot-approve','pipe','wrong',1)
        run('null-stdin-accept','null','accept',0)
        run('redirected-output','null','accept',0,redirected=True)
        run('no-ctty-pipe','pipe',None,1,controlling=False)
        run('no-ctty-tty-stdin','tty',None,1,controlling=False)
        run('identity-change','tty','accept',1)
    assert not work.exists(), 'owned test workspace was not removed'
    if args.output:
        (args.output/'results.json').write_text(json.dumps(summaries,indent=2)+'\n')
    interrupt = 'SIGINT' if os.name != 'nt' else 'KeyboardInterrupt at ConPTY terminal read'
    print(f'PASS: real PTY CLI confirmation with terminal/pipe/null stdin, decline/EOF/{interrupt}/no controlling terminal, pre-write rollback and GPT/MGFS readback')


if __name__ == '__main__': main()
