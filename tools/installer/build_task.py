# SPDX-License-Identifier: GPL-3.0-only
"""Run interruptible work in a private Windows job. The parent owns cleanup and publication."""

import ctypes
from ctypes import wintypes
from contextlib import contextmanager
import multiprocessing
from pathlib import Path
import subprocess
import sys
from threading import Event, Lock
import time
import traceback
from urllib.error import URLError

import pipeline
import setup_messages as msg

kernel = ctypes.WinDLL("kernel32", use_last_error=True)
kernel.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
kernel.CreateJobObjectW.restype = wintypes.HANDLE
kernel.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
kernel.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
kernel.QueryInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                              wintypes.DWORD, ctypes.c_void_p]
kernel.CloseHandle.argtypes = [wintypes.HANDLE]


class JobAccounting(ctypes.Structure):
    _fields_ = [("times", ctypes.c_int64 * 4), ("page_faults", wintypes.DWORD),
                ("total", wintypes.DWORD), ("active", wintypes.DWORD), ("terminated", wintypes.DWORD)]


class Stopped(Exception):
    pass


def error_message(error):
    if error.args and isinstance(error.args[0], msg.Message):
        return error.args[0]
    if isinstance(error, subprocess.CalledProcessError):
        if error.returncode == 0xC0000135:
            return msg.MISSING_DLL
        return msg.TOOL_FAILED.format(tool=Path(error.cmd[0]).name, code=error.returncode)
    if isinstance(error, (URLError, TimeoutError, ConnectionError)):
        return msg.DOWNLOAD_FAILED
    if isinstance(error, PermissionError):
        return msg.ACCESS_DENIED
    return msg.OTHER_ERROR.format(error=error)


def _child(pipe, operation, args):
    # Never start CMake or another tool until the parent owns this entire process tree.
    with pipe:
        try:
            pipe.recv()
        except EOFError:
            return
        if getattr(sys, "frozen", False):
            kernel.SetDllDirectoryW(None)
        pipeline.build.progress_sink.set(lambda line, status: pipe.send(("report", line, status)))
        try:
            operation(*args, status=lambda step: pipe.send(("stage", step)),
                      log=lambda line: pipe.send(("log", line)))
        except Exception as error:
            if not error.args or not isinstance(error.args[0], msg.Message):
                pipe.send(("log", traceback.format_exc()))
            # Network exceptions may hold open streams. Send only the display text.
            pipe.send(("error", error_message(error)))
        else:
            pipe.send(("ready",))


def _terminate(job):
    if not kernel.TerminateJobObject(job, 1):
        raise ctypes.WinError(ctypes.get_last_error())
    # Termination is asynchronous. Wait for compiler file handles to be released.
    info = JobAccounting()
    while True:
        if not kernel.QueryInformationJobObject(job, 1, ctypes.byref(info), ctypes.sizeof(info), None):
            raise ctypes.WinError(ctypes.get_last_error())
        if not info.active:
            return
        time.sleep(.02)


@contextmanager
def _process(operation, args):
    job = kernel.CreateJobObjectW(None, None)
    if not job:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        parent, child = multiprocessing.Pipe()
        with parent, child:
            process = multiprocessing.Process(target=_child, args=(child, operation, args))
            process.start()
            child.close()
            try:
                # On Windows the multiprocessing sentinel is the process handle.
                if not kernel.AssignProcessToJobObject(job, process.sentinel):
                    raise ctypes.WinError(ctypes.get_last_error())
                parent.send(True)
                yield parent
                process.join(timeout=1)
            finally:
                parent.close()
                _terminate(job)
                process.join()
                process.close()
    finally:
        kernel.CloseHandle(job)


class BuildTask:
    def __init__(self, on_commit=None):
        self.requested = Event()
        self.lock = Lock()
        self.committing = False
        self.on_commit = on_commit

    def stop(self):
        with self.lock:
            if self.committing:
                return False
            self.requested.set()
            return True

    def commit(self):
        with self.lock:
            if self.requested.is_set():
                raise Stopped
            self.committing = True
        if self.on_commit:
            self.on_commit()

    def run(self, operation, args, status, log):
        if self.requested.is_set():
            raise Stopped
        with _process(operation, args) as pipe:
            while not self.requested.is_set():
                if not pipe.poll(.05):
                    continue
                try:
                    kind, *values = pipe.recv()
                except EOFError as error:
                    raise RuntimeError(msg.WORKER_EXITED) from error
                if kind == "ready":
                    return
                if kind == "error":
                    raise RuntimeError(values[0])
                if kind == "stage":
                    status(*values)
                elif kind == "report":
                    pipeline.build.report(*values)
                else:
                    log(*values)
            raise Stopped
