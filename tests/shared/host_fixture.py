# SPDX-License-Identifier: GPL-3.0-or-later
"""Bounded host fixtures using the shared owned-artifact lifecycle."""
import os
from pathlib import Path
import signal
import subprocess
import sys

from artifact_lifecycle import ArtifactWorkspace
from windows_process import install_test_process_policy

install_test_process_policy(Path(__file__).resolve().parent)


class HostFixture:
    def __init__(self, name):
        self.workspace = ArtifactWorkspace(name=name)
        self.path = self.workspace.path
        self.step = 0

    def __enter__(self):
        self.workspace.require_free_space(16 * 1024 * 1024, "host fixture")
        return self

    def run(self, command, *, timeout=30, check=True, env=None):
        self.step += 1
        log = self.path / f"step-{self.step}.log"
        process = None
        with log.open("w") as stream:
            stream.write(repr(command) + "\n")
            stream.flush()
            try:
                child_env = dict(os.environ if env is None else env)
                temporary = Path(child_env.get("TMPDIR") or self.path).resolve()
                if not temporary.is_dir():
                    raise ValueError(f"configured TMPDIR is not a directory: {temporary}")
                # Resolve relative caller paths before switching the child cwd.
                # A missing compiler temp root must never fall back to /tmp.
                child_env["TMPDIR"] = str(temporary)
                if os.name == "nt":
                    guest_helpers = Path(__file__).resolve().parents[1] / "guest"
                    if str(guest_helpers) not in sys.path:
                        sys.path.insert(0, str(guest_helpers))
                    import windows_job
                    process = windows_job.start(command, cwd=self.path,
                        env=child_env, stdout=stream, stderr=subprocess.STDOUT)
                else:
                    process = subprocess.Popen(command, cwd=self.path,
                        env=child_env, stdout=stream, stderr=subprocess.STDOUT,
                        start_new_session=True)
                result = process.wait(timeout=timeout)
            except BaseException:
                if process is not None:
                    if os.name == "nt":
                        # The helper owns a kill-on-close job assigned before
                        # the child starts, so every descendant is terminated.
                        windows_job.terminate(process)
                    else:
                        # This process group was created by this invocation.
                        try:
                            os.killpg(process.pid, signal.SIGTERM)
                        except ProcessLookupError:
                            pass
                        try:
                            process.wait(timeout=2)
                        except subprocess.TimeoutExpired:
                            try:
                                os.killpg(process.pid, signal.SIGKILL)
                            except ProcessLookupError:
                                pass
                            process.wait(timeout=2)
                raise
        output = log.read_text(errors="replace")[-1024 * 1024:]
        completed = subprocess.CompletedProcess(command, result, output, output)
        if check and result:
            raise subprocess.CalledProcessError(result, command, output=output)
        return completed

    def __exit__(self, kind, value, traceback):
        if kind is not None:
            for source in self.path.glob("*.c"):
                if source.stat().st_size <= 8 * 1024 * 1024:
                    source.with_suffix(".source.txt").write_bytes(source.read_bytes())
        report = self.workspace.finish({
            "status": "PASS" if kind is None else "FAIL",
            "error": None if kind is None else str(value),
        }, verified=kind is None)
        if kind is not None:
            print("host fixture evidence:", report.get("failure_evidence"))
        return False
