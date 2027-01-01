#!/usr/bin/env python3
# src/python/scripts/worker_daemon.py — Out-of-Process Python Worker Daemon for SICNU GEO RS
import sys
import os
import argparse
import socket
import json
import struct
import mmap
import numpy as np

import importlib
import re

callbacks = {}
loaded_plugins = {}
algo_executors = {}

# JSON reply budget for plugin results, mirroring the host's 1 MiB IPC line
# limit the dispatch loop enforces on the encoded reply. Used to refuse an
# oversized ndarray BEFORE materializing it: tolist() on a 1e8-element
# array builds a multi-GB Python list that the wire check would reject
# anyway (R35-T05 WP15).
_JSON_REPLY_BUDGET_BYTES = 1048576
# Host severs a frame above 4 MiB and drops lines above 1 MiB. The worker
# must apply the same caps on the way in: a peer that never sends '\\n'
# otherwise grows the recv buffer without bound (X-IO-01-F08).
_IPC_BUFFER_LIMIT = 4 * 1024 * 1024


def _json_element_text_estimate(dtype):
    """Worst-case JSON text width per element of a numeric ndarray dtype.

    An engineering upper bound per dtype, not one flat constant: integers
    are digits + separator, floats use the round-trip repr (float64 can
    reach ~26 chars). Keeps compact dtype results (a 200x200 uint8 mask is
    ~200 KB of JSON) deliverable while float64-heavy arrays are refused up
    front; the dispatch loop's encoded-payload check remains the
    authoritative wire limit for everything that slips an estimate.
    """
    if np.issubdtype(dtype, np.integer):
        # The negative extreme prints one char longer than the max (sign +
        # extra digit, e.g. int32 "-2147483648"): bound by both ends.
        info = np.iinfo(dtype)
        return max(len(str(int(info.max))), len(str(int(info.min)))) + 2
    if np.issubdtype(dtype, np.floating):
        return 26 + 2  # float64 round-trip repr + ", "
    return 32  # unknown/object dtypes: generous default


def _json_safe(value):
    """Coerce a plugin return value into JSON-encodable Python types.

    Plugin executors routinely hand back numpy values (np.int64 counters,
    ndarrays from raster ops); ``json.dumps`` rejects them with TypeError,
    which the dispatch loop's outer handler would report as a JSON-RPC
    -32700 "parse error" instead of a typed algorithm failure (#1608).
    ``np.generic`` unwraps via ``.item()``, ``ndarray`` via ``.tolist()``
    (refused first when its projected JSON size exceeds the reply budget),
    containers are recursed (dict keys included — numpy keys hit the same
    wall). Anything else is passed through untouched so ``json.dumps``
    still decides, and the caller reports a typed failure for it.
    """
    if isinstance(value, np.generic):
        return value.item()
    if isinstance(value, np.ndarray):
        per_element = _json_element_text_estimate(value.dtype)
        if value.size * per_element > _JSON_REPLY_BUDGET_BYTES:
            raise ValueError(
                f"result array of {value.size} {value.dtype} elements "
                f"exceeds the {_JSON_REPLY_BUDGET_BYTES} byte JSON reply "
                "budget; return large results via a file/shared-memory "
                "reference"
            )
        return value.tolist()
    if isinstance(value, dict):
        return {
            (k if isinstance(k, str) else _json_safe(k)): _json_safe(v)
            for k, v in value.items()
        }
    if isinstance(value, (list, tuple)):
        return [_json_safe(v) for v in value]
    return value


def _proxy_recv_timeout_s():
    # Bounded wait for host-UI proxy answers (#1462): an unanswered request
    # (e.g. a version-skewed method the host bridge no longer knows, before
    # it answered unknown-method errors) used to block recv() forever,
    # wedging the daemon until the host's whole-request timeout. 120 s per
    # recv is far above any legitimate UI round trip; override with
    # SICNU_WORKER_PROXY_RECV_TIMEOUT_S (<=0 restores the unbounded wait).
    raw = os.environ.get("SICNU_WORKER_PROXY_RECV_TIMEOUT_S", "")
    try:
        value = float(raw)
        return value if value > 0 else None
    except ValueError:
        return 120.0


# Monotonic per-call request ids for host round trips (DATAPY-11). A FIXED
# id (8001/8003 formerly) let a LATE response to a timed-out call be
# consumed by the NEXT call that reused the id: request B accepted stale
# state from request A's generation (reproduced on a real AF_UNIX
# socketpair — A times out, A's answer arrives after B was sent, B matched
# it). Each correlated call mints a fresh id, so a late response matches no
# live request and the main dispatch loop drops it (pure result/error
# lines are skipped there). MUST start above 9999: the host ACKs every
# daemon request by echoing its id, and the fixed fire-and-forget ids
# (8002 pushMessage / 8004 addRasterLayer / 8005 registerProcessingAlgorithm
# / 9999 addPluginToMenu) sit below — a correlated call minting one of
# those would consume the pending ack as its answer (R1 finding).
_proxy_request_seq = 10000


def _next_proxy_request_id():
    global _proxy_request_seq
    _proxy_request_seq += 1
    return _proxy_request_seq

# Worker protocol version (Python side). Bumped on incompatible message
# changes; hosts compare against their own constant to gate, and older hosts
# ignore the field (tolerant handshake, see docs/python/runtime.md).
PYTHON_WORKER_PROTOCOL_VERSION = 1


def _mount_shm_array(key, width, height, bands, dtype_code):
    """ADR 0064 - attach to a POSIX shared-memory segment created by the C++
    side and mount its payload as a zero-copy numpy array (no copy).

    Layout: a 32-byte header (uuid[16] + width/height/bands/dtype int32)
    followed by the payload. Returns (shm, ndarray). The caller MUST
    shm.close() (and best-effort shm.unlink()) in a finally once done with the
    array - the buffer stays valid only while the mapping is open.

    The HEADER is the authority for what is mapped: the requested dtype must
    match it, requested dims (when given) must agree with it, and the mapping
    must be large enough for the header's dims. Mounting by the REQUEST
    alone used to read a UInt8 frame as float32 when the two disagreed — a
    silent retype, not a fallback. A refused mount closes its mapping handle
    (no FD/segment leak) and raises; the creator keeps the unlink duty.

    Shared by the `shm.read` checksum probe and the `processing.execute_algorithm`
    `__shm_key__` delivery path so the mount logic has a single owner.
    """
    from multiprocessing import shared_memory
    # Must stay in sync with SharedMemorySegment::DType (shared_memory_segment.h).
    dtype_map = {0: np.float32, 1: np.uint8, 2: np.int32, 3: np.uint16, 4: np.float64}
    # SPP-3 (#1806): an unknown dtype code used to silently default to
    # float32 — a misinterpreted buffer (e.g. an int16 frame read as float)
    # is silent data corruption, not a fallback. Fail closed instead.
    if dtype_code not in dtype_map:
        raise ValueError(
            f"Unknown shared-memory dtype code {dtype_code!r}; refusing to "
            f"mount the segment with a guessed element type"
        )
    np_dtype = dtype_map[dtype_code]
    shm = shared_memory.SharedMemory(name=key)
    try:
        # Header is 32 bytes: uuid[16] + 4*int32 (native order). Payload
        # follows. Validate it BEFORE mounting anything off the buffer.
        if len(shm.buf) < 32:
            raise ValueError(
                f"Shared memory segment {key!r} mapping is {len(shm.buf)} "
                "bytes; it cannot hold the 32-byte header"
            )
        _, hdr_width, hdr_height, hdr_bands, hdr_dtype = struct.unpack(
            "=16s4i", bytes(shm.buf[:32])
        )
        if hdr_dtype != dtype_code:
            raise ValueError(
                f"Shared memory segment {key!r} header dtype {hdr_dtype} "
                f"does not match the requested dtype code {dtype_code!r}; "
                "refusing to mount with a retyped interpretation"
            )
        if hdr_width <= 0 or hdr_height <= 0 or hdr_bands <= 0:
            raise ValueError(
                f"Shared memory segment {key!r} header has non-positive "
                f"dims {hdr_width}x{hdr_height}x{hdr_bands}"
            )
        for label, requested, header_value in (
            ("width", width, hdr_width),
            ("height", height, hdr_height),
            ("bands", bands, hdr_bands),
        ):
            if requested is not None and requested != header_value:
                raise ValueError(
                    f"Shared memory segment {key!r} header {label} "
                    f"{header_value} does not match the requested "
                    f"{label} {requested}"
                )
        itemsize = np.dtype(np_dtype).itemsize
        needed = 32 + hdr_width * hdr_height * hdr_bands * itemsize
        if len(shm.buf) < needed:
            raise ValueError(
                f"Shared memory segment {key!r} mapping is {len(shm.buf)} "
                f"bytes but header dims {hdr_width}x{hdr_height}x{hdr_bands} "
                f"({np_dtype}) need {needed}"
            )
        arr = np.ndarray(
            (hdr_height, hdr_width, hdr_bands), dtype=np_dtype, buffer=shm.buf, offset=32
        )
    except BaseException:
        # A refused mount must not leak the mapping handle; the backing
        # object stays alive for the creator (unlink duty unchanged).
        shm.close()
        raise
    return shm, arr


_pending_proxy_buf = b""  # raw carryover bytes (#649) — never decoded with errors="replace"
_pending_proxy_lines = []  # type: list[str]

class SicnuMapCanvasProxy:
    def __init__(self, socket_conn):
        self._s = socket_conn

    def _get_state(self):
        import collections
        global _pending_proxy_buf, _pending_proxy_lines
        # Unique id per call (DATAPY-11): correlate with THIS round trip only,
        # so a late response to a previous timed-out call cannot be mistaken
        # for this call's answer. Host->daemon requests (they carry "method")
        # are still never consumed as proxy responses.
        req_id = _next_proxy_request_id()
        req_msg = {
            "jsonrpc": "2.0",
            "method": "canvas.get_state",
            "params": {},
            "id": req_id
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))
        # Carryover is raw bytes: the previous str round-trip replaced a
        # multi-byte UTF-8 sequence split at the tail with U+FFFD, silently
        # corrupting the interleaved host request (#649).
        buf = _pending_proxy_buf
        buf_bytes = b""
        # Scan the queued lines ONCE per wait cycle, then fall through to
        # recv(). The previous pop+append rotation spun forever (never
        # reaching recv) on a stale line whose id never matched (#649).
        drained_queue = False
        while True:
            if _pending_proxy_lines and not drained_queue:
                remaining = []
                while _pending_proxy_lines:
                    line = _pending_proxy_lines.pop(0)
                    try:
                        obj = json.loads(line)
                    except Exception:
                        continue
                    # DATAPY-11: a host->daemon request has "method" and no
                    # result/error - never consume it as a proxy response.
                    if obj.get("id") == req_id and ("result" in obj or "error" in obj):
                        _pending_proxy_buf = buf + buf_bytes
                        return obj.get("result", {})
                    remaining.append(line)
                _pending_proxy_lines.extend(remaining)
                drained_queue = True
                continue
            try:
                self._s.settimeout(_proxy_recv_timeout_s())
                data = self._s.recv(4096)
            except socket.timeout:
                # Bounded wait (#1462): returns the SAME sentinel the pre-fix
                # path produced after the host's whole-request timeout closed
                # the socket - plugin code keeps reading it as "host did not
                # answer" ({} here / None in activeLayer).
                sys.stderr.write(
                    "WorkerDaemon: proxy canvas.get_state timed out waiting for the host\n"
                )
                break
            finally:
                self._s.settimeout(None)
            if not data:
                break
            # Byte-accurate framing (#624): decode only COMPLETE lines so a
            # multi-byte UTF-8 sequence split across a recv boundary waits
            # for its continuation instead of being corrupted.
            buf_bytes += data
            if len(buf_bytes) > _IPC_BUFFER_LIMIT:
                sys.stderr.write(
                    "WorkerDaemon: proxy IPC buffer exceeded 4 MiB; closing\n"
                )
                try:
                    self._s.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
                _pending_proxy_buf = b""
                return {}
            while b"\n" in buf_bytes:
                raw, buf_bytes = buf_bytes.split(b"\n", 1)
                if len(raw) > _JSON_REPLY_BUDGET_BYTES:
                    sys.stderr.write("WorkerDaemon: dropping IPC line above 1 MiB\n")
                    continue
                # Complete-line framing means a decode failure here is
                # genuinely invalid UTF-8, not a split multibyte sequence.
                # errors="replace" used to launder invalid bytes (e.g. 0xff)
                # into U+FFFD and the line was accepted as legal JSON with a
                # rewritten path/name — drop the malformed line instead.
                try:
                    line = raw.decode("utf-8", errors="strict").strip()
                except UnicodeDecodeError as ex:
                    sys.stderr.write(
                        "WorkerDaemon: dropping malformed proxy line "
                        f"(invalid UTF-8: {ex})\n"
                    )
                    continue
                if not line:
                    continue
                try:
                    obj = json.loads(line)
                except Exception:
                    continue
                # DATAPY-11: correlate on id; host→daemon requests have "method"
                # and must not be consumed as proxy response.
                if obj.get("id") == req_id and ("result" in obj or "error" in obj):
                    _pending_proxy_buf = buf + buf_bytes
                    return obj.get("result", {})
                # Non-matching line: buffer for main loop to dispatch
                _pending_proxy_lines.append(line)
        _pending_proxy_buf = buf + buf_bytes
        return {}

    def extent(self):
        st = self._get_state()
        return st.get("extent", [0, 0, 0, 0])

    def scale(self):
        st = self._get_state()
        return st.get("scale", 1.0)


class SicnuMessageBarProxy:
    def __init__(self, socket_conn):
        self._s = socket_conn

    def pushMessage(self, title, text, level="info"):
        req_msg = {
            "jsonrpc": "2.0",
            "method": "ui.push_message_bar",
            "params": {
                "title": title,
                "text": text,
                "level": level
            },
            "id": 8002
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))


class SicnuPythonIface:
    def __init__(self, socket_conn):
        self._s = socket_conn
        self._canvas_proxy = SicnuMapCanvasProxy(socket_conn)
        self._message_bar_proxy = SicnuMessageBarProxy(socket_conn)
        # Algorithm ids this plugin registered via registerProcessingAlgorithm
        # (issue #755: popped from algo_executors on unload_plugin).
        self.registered_algo_ids = []
        # callback ids this plugin registered via addPluginToMenu (issue
        # #1609: popped from callbacks on unload_plugin — that dict is the
        # only strong reference to the action objects, so leaving entries
        # behind keeps an unloaded plugin's module alive for the worker's
        # whole lifetime and still routable via ui.on_action_triggered).
        self.registered_callback_ids = []

    def addPluginToMenu(self, title, action):
        cb_id = f"cb_{id(action)}"
        callbacks[cb_id] = action
        if cb_id not in self.registered_callback_ids:
            self.registered_callback_ids.append(cb_id)
        action_text = action.text() if hasattr(action, "text") and callable(action.text) else str(action)
        req_msg = {
            "jsonrpc": "2.0",
            "method": "ui.add_plugin_menu",
            "params": {
                "menu_title": title,
                "action_title": action_text,
                "callback_id": cb_id
            },
            "id": 9999
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))

    def activeLayer(self):
        global _pending_proxy_buf, _pending_proxy_lines
        # Same unique-id correlation doctrine as _get_state: a late answer to
        # a previous timed-out catalog.get_active_layer must not be served to
        # this call as its layer.
        req_id = _next_proxy_request_id()
        req_msg = {
            "jsonrpc": "2.0",
            "method": "catalog.get_active_layer",
            "params": {},
            "id": req_id
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))
        buf = _pending_proxy_buf
        buf_bytes = b""
        drained_queue = False
        while True:
            if _pending_proxy_lines and not drained_queue:
                remaining = []
                while _pending_proxy_lines:
                    line = _pending_proxy_lines.pop(0)
                    try:
                        obj = json.loads(line)
                    except Exception:
                        continue
                    if obj.get("id") == req_id and ("result" in obj or "error" in obj):
                        _pending_proxy_buf = buf + buf_bytes
                        return obj.get("result", {})
                    remaining.append(line)
                _pending_proxy_lines.extend(remaining)
                drained_queue = True
                continue
            try:
                self._s.settimeout(_proxy_recv_timeout_s())
                data = self._s.recv(4096)
            except socket.timeout:
                # Same bounded-wait sentinel doctrine as canvas.get_state.
                sys.stderr.write(
                    "WorkerDaemon: proxy catalog.get_active_layer timed out waiting for the host\n"
                )
                break
            finally:
                self._s.settimeout(None)
            if not data:
                break
            # Byte-accurate framing (#624): decode only COMPLETE lines so a
            # multi-byte UTF-8 sequence split across a recv boundary waits
            # for its continuation instead of being corrupted.
            buf_bytes += data
            if len(buf_bytes) > _IPC_BUFFER_LIMIT:
                sys.stderr.write(
                    "WorkerDaemon: proxy IPC buffer exceeded 4 MiB; closing\n"
                )
                try:
                    self._s.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
                _pending_proxy_buf = b""
                return None
            while b"\n" in buf_bytes:
                raw, buf_bytes = buf_bytes.split(b"\n", 1)
                if len(raw) > _JSON_REPLY_BUDGET_BYTES:
                    sys.stderr.write("WorkerDaemon: dropping IPC line above 1 MiB\n")
                    continue
                # Same strict-UTF-8 doctrine as canvas.get_state above: a
                # complete line that does not decode is malformed input and
                # must not be laundered into U+FFFD placeholders.
                try:
                    line = raw.decode("utf-8", errors="strict").strip()
                except UnicodeDecodeError as ex:
                    sys.stderr.write(
                        "WorkerDaemon: dropping malformed proxy line "
                        f"(invalid UTF-8: {ex})\n"
                    )
                    continue
                if not line:
                    continue
                try:
                    obj = json.loads(line)
                except Exception:
                    continue
                if obj.get("id") == req_id and ("result" in obj or "error" in obj):
                    _pending_proxy_buf = buf + buf_bytes
                    return obj.get("result", {})
                _pending_proxy_lines.append(line)
        _pending_proxy_buf = buf + buf_bytes
        return None

    def mapCanvas(self):
        return self._canvas_proxy

    def messageBar(self):
        return self._message_bar_proxy

    def addRasterLayer(self, path, name):
        req_msg = {
            "jsonrpc": "2.0",
            "method": "data.add_layer",
            "params": {"path": path, "name": name, "type": "raster"},
            "id": 8004
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))

    def registerProcessingAlgorithm(self, algo_id, name="", group="Python Plugins", description="", execute_fn=None):
        if execute_fn is not None:
            algo_executors[algo_id] = execute_fn
        if algo_id not in self.registered_algo_ids:
            self.registered_algo_ids.append(algo_id)
        req_msg = {
            "jsonrpc": "2.0",
            "method": "processing.register_algorithm",
            "params": {
                "id": algo_id,
                "name": name,
                "group": group,
                "description": description
            },
            "id": 8005
        }
        self._s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))

def _add_bundled_sdk_path():
    """Make the bundled `exprs` SDK importable inside the worker.

    Installed layout: share/sicnu_geo_rs/scripts/worker_daemon.py puts
    share/sicnu_geo_rs/python on sys.path. Source-tree runs fall back to
    src/python/sdk relative to this file.
    """
    here = os.path.dirname(os.path.abspath(__file__))
    candidates = [
        os.path.normpath(os.path.join(here, "..", "python")),
        os.path.normpath(os.path.join(here, "..", "..", "python", "sdk")),
    ]
    for candidate in candidates:
        if os.path.isdir(candidate) and candidate not in sys.path:
            sys.path.append(candidate)


def _publish_builtin_operators(iface):
    """Register bundled SDK Python operators (e.g. cloud masks) with the host toolbox."""
    try:
        import exprs.cloud_mask as _cm  # noqa: F401
        from exprs.plugin import publish_to_iface

        publish_to_iface(iface, module="exprs.cloud_mask")
    except Exception as exc:
        sys.stderr.write(f"WorkerDaemon: skipped builtin cloud_mask registration: {exc}\n")


def main():
    _add_bundled_sdk_path()
    import tempfile
    parser = argparse.ArgumentParser(description="SICNU GEO RS Python Worker Daemon")
    parser.add_argument("--socket", required=True, help="Socket name / path for IPC")
    args = parser.parse_args()

    socket_path = args.socket
    if not os.path.isabs(socket_path):
        socket_path = os.path.join(tempfile.gettempdir(), socket_path)

    # The C++ side (python_ipc_server) speaks QLocalSocket: a unix socket on
    # POSIX, a named pipe on Windows. Python can connect to the POSIX unix
    # socket directly; the Windows named-pipe transport is not implemented
    # here, so fail fast with a clear message instead of pretending an
    # AF_INET fallback works (there is no TCP listener on the C++ side).
    if not hasattr(socket, "AF_UNIX"):
        sys.stderr.write(
            "WorkerDaemon: AF_UNIX unavailable on this platform — the out-of-process "
            "Python worker is not supported here\n"
        )
        sys.exit(1)

    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        s.connect(socket_path)
    except Exception as e:
        sys.stderr.write(f"WorkerDaemon: Failed to connect to socket {socket_path}: {e}\n")
        sys.exit(1)

    _publish_builtin_operators(SicnuPythonIface(s))

    # Eagerly register as toolbox-capable even when no plugin is ever loaded:
    # the host only trusts capabilities it receives from the worker, so a worker
    # that stays silent until load_plugin can otherwise hide the built-in masks.
    s.sendall(
        (
            json.dumps(
                {
                    "jsonrpc": "2.0",
                    "method": "worker.set_capabilities",
                    "params": {"capabilities": ["processing"]},
                    "id": 8001,
                }
            )
            + "\n"
        ).encode("utf-8")
    )

    buffer = ""

    buffer_bytes = b""
    # DATAPY-11: drain lines that proxy _get_state buffered as non-matching
    # responses so they are dispatched instead of lost.
    while True:
        try:
            # First drain any pending lines queued by proxy blocking calls
            while _pending_proxy_lines:
                line = _pending_proxy_lines.pop(0)
                line = line.strip()
                if not line:
                    continue
                msg_id = None
                try:
                    msg = json.loads(line)
                    msg_id = msg.get("id")
                    if "method" not in msg and ("result" in msg or "error" in msg):
                        continue
                    req_id = msg.get("id")
                    method = msg.get("method")
                    params = msg.get("params", {})
                    # Re-dispatch this queued line through the same handler
                    # (fall through to method handling below by reusing line)
                    # To avoid duplicating handler, push back and process as normal:
                    # Instead, handle it inline: re-enter processing by not skipping
                    # and letting the outer logic handle it. Simplest: treat as if
                    # it arrived now — we will process it in the same while iteration
                    # by handling msg directly here. Duplicate handler would be large,
                    # so instead re-insert into buffer front and break to process.
                    buffer = line + "\n" + buffer
                    break
                except Exception as ex:
                    sys.stderr.write(f"WorkerDaemon queued line error: {ex}\n")
                    err_resp = {
                        "jsonrpc": "2.0",
                        "id": msg_id,
                        "error": {"code": -32700, "message": str(ex)}
                    }
                    s.sendall((json.dumps(err_resp) + "\n").encode("utf-8"))
                    continue
            # Dispatch everything already buffered before blocking on the
            # socket: after a proxy round-trip the host may be waiting for our
            # reply and sends nothing further — recv() here would deadlock
            # both sides (#524).
            while "\n" in buffer:
                line, buffer = buffer.split("\n", 1)
                line = line.strip()
                if not line:
                    continue

                msg_id = None
                # Pre-encoded reply payload, set by the branches that must
                # report their own serialization failure (see #1608); None
                # means "encode resp below".
                encoded = None
                try:
                    msg = json.loads(line)
                    msg_id = msg.get("id")
                    if "method" not in msg and ("result" in msg or "error" in msg):
                        continue

                    req_id = msg.get("id")
                    method = msg.get("method")
                    params = msg.get("params", {})

                    if method == "ping":
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "pong", "pid": os.getpid(),
                                       "protocol": PYTHON_WORKER_PROTOCOL_VERSION}
                        }
                    elif method == "load_plugin":
                        plugin_dir = params.get("plugin_dir")
                        package_name = params.get("package_name")
                        if (not isinstance(package_name, str)
                                or not re.fullmatch(r"[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*", package_name)):
                            raise ValueError(f"invalid plugin package name: {package_name!r}")
                        if plugin_dir:
                            plugin_dir_abs = os.path.abspath(plugin_dir)
                            # Import resolution must prefer the plugin's parent
                            # over stdlib/site-packages. For the common package
                            # directory layout, require the first package
                            # component to name that directory so `json` or
                            # `socket` cannot silently resolve elsewhere.
                            first_component = package_name.split(".", 1)[0]
                            if os.path.basename(plugin_dir_abs) != first_component:
                                raise ValueError(
                                    f"plugin package '{package_name}' does not match directory "
                                    f"'{os.path.basename(plugin_dir_abs)}'"
                                )
                            parent_dir = os.path.dirname(plugin_dir_abs)
                            if parent_dir in sys.path:
                                sys.path.remove(parent_dir)
                            sys.path.insert(0, parent_dir)
                        mod = importlib.import_module(package_name)
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "loaded", "package_name": package_name}
                        }
                        if hasattr(mod, "classFactory"):
                            # #1797 (SPP-2): the plugin is committed to
                            # loaded_plugins BEFORE initGui, and any failure
                            # in classFactory/initGui rolls the registration
                            # state back (same pops unload_plugin's
                            # backstops use). Previously an initGui failure
                            # after registerProcessingAlgorithm left orphan
                            # executors/callbacks that no unload path could
                            # reach — a stale py: id kept executing in the
                            # reused worker.
                            iface_obj = SicnuPythonIface(s)
                            try:
                                plugin_obj = mod.classFactory(iface_obj)
                                # Owner evidence for unload-time executor cleanup.
                                setattr(plugin_obj, "_exprs_iface", iface_obj)
                                loaded_plugins[package_name] = plugin_obj
                                if hasattr(plugin_obj, "initGui"):
                                    plugin_obj.initGui()
                            except Exception as init_ex:
                                for algo_id in list(getattr(iface_obj,
                                                             "registered_algo_ids", [])):
                                    algo_executors.pop(algo_id, None)
                                for cb_id in list(getattr(iface_obj,
                                                          "registered_callback_ids", [])):
                                    callbacks.pop(cb_id, None)
                                loaded_plugins.pop(package_name, None)
                                resp = {
                                    "jsonrpc": "2.0",
                                    "id": req_id,
                                    "error": {
                                        "code": -32001,
                                        "message": (
                                            f"Plugin {package_name} failed to load: "
                                            f"{init_ex}"
                                        )
                                    }
                                }
                    elif method == "unload_plugin":
                        package_name = params.get("package_name")
                        if package_name in loaded_plugins:
                            plugin_obj = loaded_plugins.pop(package_name)
                            try:
                                if hasattr(plugin_obj, "unload"):
                                    plugin_obj.unload()
                            finally:
                                # #755 backstop: drop this plugin's algorithm
                                # executors so a stale py: id cannot execute in
                                # the reused worker after unload — even when
                                # plugin unload() raises.
                                iface_obj = getattr(plugin_obj, "_exprs_iface", None)
                                for algo_id in getattr(iface_obj, "registered_algo_ids", []):
                                    algo_executors.pop(algo_id, None)
                                # #1609 backstop: drop this plugin's menu
                                # callbacks too. `callbacks` is the only strong
                                # reference to the action objects, so leaving
                                # them behind pins the unloaded plugin's module
                                # (and its closures) for the worker's whole
                                # lifetime and still routes ui.on_action_triggered
                                # into it. Best-effort: unload() may already have
                                # torn the menu down on the host side.
                                for cb_id in getattr(iface_obj, "registered_callback_ids", []):
                                    callbacks.pop(cb_id, None)
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "unloaded", "package_name": package_name}
                        }
                    elif method == "ui.test_register_action":
                        # EN-24-F08: test-only surface — any same-user process
                        # that can reach the worker IPC could previously
                        # register arbitrary menu actions with no opt-in at
                        # all. Refuse unless the daemon was explicitly started
                        # with SICNU_WORKER_TEST_UI=1 (the plugin-manager test
                        # harness sets it via the spawn allowlist).
                        if os.environ.get("SICNU_WORKER_TEST_UI") != "1":
                            resp = {
                                "jsonrpc": "2.0",
                                "id": req_id,
                                "error": {
                                    "code": -32601,
                                    "message": "ui.test_register_action requires SICNU_WORKER_TEST_UI=1"
                                }
                            }
                            s.sendall((json.dumps(resp) + "\n").encode("utf-8"))
                            continue
                        cb_id = params.get("callback_id", "cb_test_001")
                        callbacks[cb_id] = True
                        req_msg = {
                            "jsonrpc": "2.0",
                            "method": "ui.add_plugin_menu",
                            "params": {
                                "menu_title": "测试菜单",
                                "action_title": "运行测试动作",
                                "callback_id": cb_id
                            },
                            "id": 9999
                        }
                        s.sendall((json.dumps(req_msg) + "\n").encode("utf-8"))
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "action_registered", "callback_id": cb_id}
                        }
                    elif method == "ui.on_action_triggered":
                        cb_id = params.get("callback_id")
                        if cb_id in callbacks:
                            cb = callbacks[cb_id]
                            if callable(cb):
                                cb()
                            elif hasattr(cb, "trigger") and callable(cb.trigger):
                                cb.trigger()
                            elif hasattr(cb, "run") and callable(cb.run):
                                cb.run()
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "action_executed", "callback_id": cb_id}
                        }
                    elif method == "processing.execute_algorithm":
                        algo_id = params.get("id")
                        if algo_id not in algo_executors:
                            resp = {
                                "jsonrpc": "2.0",
                                "id": req_id,
                                "error": {
                                    "code": -32602,
                                    "message": f"Unknown algorithm: {algo_id}"
                                }
                            }
                        else:
                            # #1796 (SPP-1): every mount + the execute sit in
                            # ONE try whose finally reclaims the shm handles.
                            # Previously only FileNotFoundError and a clean
                            # execute reclaimed; a ValueError/TypeError from
                            # bad tile dims or buffer shape propagated to the
                            # outer except and left prior successful mounts
                            # open (FD/segment pressure).
                            shm_handles = []
                            try:
                                exec_params = params.get("params", {})
                                # ADR 0064 zero-copy delivery: when the C++ side
                                # has migrated a raster input into a shared-memory
                                # segment, it sends __shm_key__ (+ namespaced
                                # __shm_width__/__shm_height__/__shm_bands__/
                                # __shm_dtype__) instead of the file path. Mount
                                # the payload as a numpy array (no copy) and
                                # expose it to the plugin as params["__shm_array__"].
                                # Plugins that don't read __shm_array__ are
                                # unaffected. Lifetime: close+best-effort unlink
                                # before reply, consistent with the shm.read
                                # sync contract.
                                if isinstance(exec_params, dict) and exec_params.get("__shm_key__"):
                                    try:
                                        shm_handle, arr = _mount_shm_array(
                                            exec_params["__shm_key__"],
                                            exec_params.get("__shm_width__", exec_params.get("width")),
                                            exec_params.get("__shm_height__", exec_params.get("height")),
                                            exec_params.get("__shm_bands__", exec_params.get("bands")),
                                            exec_params.get("__shm_dtype__", exec_params.get("dtype")),
                                        )
                                        shm_handles.append(shm_handle)
                                        exec_params = dict(exec_params)
                                        exec_params["__shm_array__"] = arr
                                    except FileNotFoundError:
                                        resp = {
                                            "jsonrpc": "2.0",
                                            "id": req_id,
                                            "error": {
                                                "code": -32603,
                                                "message": f"Shared memory segment not found: {exec_params.get('__shm_key__')}"
                                            }
                                        }
                                        exec_params = None
                                # ADR 0064 tile-by-tile delivery: when the C++
                                # side split a tall raster into row-chunk tiles,
                                # __shm_tiles__ is a manifest (list of per-tile
                                # {key,width,height,bands,dtype,row} objects).
                                # Mount every tile's segment and expose the list
                                # of zero-copy arrays as __shm_tiles__, which is
                                # what the plugin's __shm_tiles__ consumer expects.
                                if isinstance(exec_params, dict) and exec_params.get("__shm_tiles__"):
                                    manifest = exec_params["__shm_tiles__"]
                                    try:
                                        tiles = []
                                        for tile in manifest:
                                            shm_handle, arr = _mount_shm_array(
                                                tile.get("key"),
                                                tile.get("width"),
                                                tile.get("height"),
                                                tile.get("bands"),
                                                tile.get("dtype"),
                                            )
                                            shm_handles.append(shm_handle)
                                            tiles.append(arr)
                                        exec_params = dict(exec_params)
                                        exec_params["__shm_tiles__"] = tiles
                                    except FileNotFoundError:
                                        resp = {
                                            "jsonrpc": "2.0",
                                            "id": req_id,
                                            "error": {
                                                "code": -32603,
                                                "message": f"Shared memory tile segment not found"
                                            }
                                        }
                                        exec_params = None
                                if exec_params is not None:
                                    # #1608: coerce numpy returns (ndarray,
                                    # np.int64, ...) here so json.dumps does
                                    # not choke on them downstream.
                                    exec_result = _json_safe(
                                        algo_executors[algo_id](exec_params)
                                    )
                                    resp = {
                                        "jsonrpc": "2.0",
                                        "id": req_id,
                                        "result": {"status": "ok", "result": exec_result}
                                    }
                                    # #1608: encode the reply now so a return
                                    # value json still cannot encode (a custom
                                    # object, an open handle, ...) surfaces as
                                    # this algorithm's typed failure (-32000)
                                    # instead of the dispatch loop's -32700
                                    # "parse error". The pre-encoded payload is
                                    # reused by the shared send below — no
                                    # second serialization pass.
                                    try:
                                        encoded = json.dumps(resp)
                                    except (TypeError, ValueError) as ex:
                                        resp = {
                                            "jsonrpc": "2.0",
                                            "id": req_id,
                                            "error": {
                                                "code": -32000,
                                                "message": (
                                                    f"Algorithm {algo_id} returned a "
                                                    f"non-JSON-serializable result: {ex}"
                                                )
                                            }
                                        }
                            except Exception as ex:
                                resp = {
                                    "jsonrpc": "2.0",
                                    "id": req_id,
                                    "error": {
                                        "code": -32000,
                                        "message": f"Algorithm {algo_id} failed: {ex}"
                                    }
                                }
                            finally:
                                # #1796: single reclaim point — every mounted
                                # segment is closed and best-effort unlinked
                                # on ALL paths (clean execute, typed mount
                                # refusal, unexpected mount/execute failure).
                                for shm_handle in shm_handles:
                                    try:
                                        shm_handle.close()
                                        shm_handle.unlink()
                                    except FileNotFoundError:
                                        pass
                                    except Exception:
                                        pass
                                shm_handles = []
                    elif (method == "processing.test_register_algorithm"
                          and os.environ.get("SICNU_ENABLE_WORKER_TEST_METHODS") == "1"):
                        iface_obj = SicnuPythonIface(s)
                        iface_obj.registerProcessingAlgorithm(
                            "py:echo_test",
                            "Echo Test",
                            execute_fn=lambda p: {"echo": p}
                        )
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "algorithm_registered"}
                        }
                    elif (method == "processing.test_register_shm_algorithm"
                          and os.environ.get("SICNU_ENABLE_WORKER_TEST_METHODS") == "1"):
                        # ADR 0064 zero-copy delivery test fixture: registers an
                        # algorithm that consumes the __shm_array__ delivered via
                        # __shm_key__ and returns its sum + shape + dtype
                        # (byte-exact zero-copy proof), or - when no array was
                        # delivered - reports that it fell back to the file-path
                        # path.
                        def _shm_sum_fn(p):
                            arr = p.get("__shm_array__")
                            tiles = p.get("__shm_tiles__")
                            if tiles is not None:
                                # Tile-by-tile zero-copy delivery: __shm_tiles__
                                # is a list of per-tile numpy arrays.
                                return {"via": "tiles",
                                        "tile_count": len(tiles),
                                        "sums": [float(t.sum()) for t in tiles],
                                        "shapes": [list(t.shape) for t in tiles]}
                            if arr is not None:
                                return {"via": "shm",
                                        "sum": float(arr.sum()),
                                        "shape": list(arr.shape),
                                        "dtype": str(arr.dtype)}
                            return {"via": "path", "input": p.get("input")}
                        iface_obj = SicnuPythonIface(s)
                        iface_obj.registerProcessingAlgorithm(
                            "py:shm_sum",
                            "SHM Sum Test",
                            execute_fn=_shm_sum_fn,
                        )
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": {"status": "algorithm_registered"}
                        }
                    elif method == "shm.read":
                        # ADR 0064: zero-copy shared memory read. The C++ side
                        # creates a QSharedMemory segment, writes a Header
                        # (32 bytes: uuid[16] + width/height/bands/dtype int32)
                        # followed by the payload. We attach via
                        # multiprocessing.shared_memory, skip the header, and
                        # mount the payload as a numpy array (no copy).
                        #
                        # Synchronization: access to this segment is serialized
                        # by the shm.read request/response boundary, and every
                        # segment carries a unique key, so there is never
                        # concurrent read/write on the same buffer. No lock is
                        # needed — and adding one would force a copy here,
                        # defeating the zero-copy mount.
                        #
                        # Lifetime (ADR 0064 leak fix): the POSIX shm object
                        # persists until unlinked. The C++ creator unlinks it
                        # on detach(); we also best-effort unlink here so the
                        # object is reclaimed even if the C++ side exits
                        # first. shm.unlink() is safe to call from the reader
                        # once we have closed our local mapping.
                        key = params.get("key")
                        width = params.get("width")
                        height = params.get("height")
                        bands = params.get("bands")
                        dtype_code = params.get("dtype")
                        try:
                            shm, arr = _mount_shm_array(key, width, height, bands, dtype_code)
                            try:
                                result = {
                                    "status": "ok",
                                    "checksum": float(arr.sum()),
                                    "shape": list(arr.shape),
                                }
                            finally:
                                shm.close()
                            # Best-effort reclaim: unlink the backing object
                            # now that this reader is done with it. Either the
                            # C++ owner or this reader unlinking is sufficient;
                            # both calling is harmless (ENOENT is swallowed).
                            try:
                                shm.unlink()
                            except FileNotFoundError:
                                pass
                        except FileNotFoundError:
                            result = {"status": "error", "message": f"Shared memory segment not found: {key}"}
                        except ValueError as ex:
                            # Header/dtype/dims/capacity refusal from
                            # _mount_shm_array: typed result-error, same
                            # shape as the not-found branch (never a parse
                            # error and never a retyped read).
                            result = {"status": "error", "message": str(ex)}
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "result": result,
                        }
                    elif (method == "crash_test"
                          and os.environ.get("SICNU_ENABLE_WORKER_TEST_METHODS") == "1"):
                        sys.stderr.write("WorkerDaemon simulating segfault crash!\n")
                        sys.stderr.flush()
                        os._exit(139)
                    else:
                        resp = {
                            "jsonrpc": "2.0",
                            "id": req_id,
                            "error": {
                                "code": -32601,
                                "message": f"Method not found: {method}"
                            }
                        }
                    # #1608: `encoded` is set when a branch already serialized
                    # its reply (and possibly replaced it with a typed error);
                    # otherwise encode resp here as before.
                    if encoded is None:
                        encoded = json.dumps(resp)
                    payload = (encoded + "\n").encode("utf-8")
                    # #1692: the host frame reader drops any line above
                    # 1 MiB (and severs the connection above 4 MiB). A large
                    # algorithm result used to become a silently dropped
                    # frame whose caller then hung until its 300 s timeout —
                    # or, worse, a "crashed worker" replay that re-ran the
                    # algorithm. Answer with a typed error instead: large
                    # payloads belong behind a file/shared-memory reference.
                    if len(payload) > 1048576:
                        err_resp = {
                            "jsonrpc": "2.0",
                            "id": resp.get("id"),
                            "error": {
                                "code": -32001,
                                "message": (
                                    f"response of {len(payload)} bytes exceeds the "
                                    "1 MiB IPC line limit; return large results "
                                    "via a file/shared-memory reference"
                                ),
                            },
                        }
                        payload = (json.dumps(err_resp) + "\n").encode("utf-8")
                    s.sendall(payload)
                except Exception as ex:
                    sys.stderr.write(f"WorkerDaemon processing error: {ex}\n")
                    err_resp = {
                        "jsonrpc": "2.0",
                        "id": msg_id,
                        "error": {"code": -32700, "message": str(ex)}
                    }
                    s.sendall((json.dumps(err_resp) + "\n").encode("utf-8"))
            # Socket read comes last: only block when the buffer is fully
            # drained and no proxy lines are queued for dispatch.
            if _pending_proxy_lines:
                continue
            data = s.recv(4096)
            if not data:
                break
            # Accumulate raw bytes and decode per COMPLETE line (#624):
            # decoding each 4 KiB chunk independently raises
            # UnicodeDecodeError when a multi-byte UTF-8 sequence (CJK
            # paths/strings are routine) splits across a recv boundary,
            # which killed the daemon (break) and every resident plugin.
            buffer_bytes += data
            if len(buffer_bytes) > _IPC_BUFFER_LIMIT:
                sys.stderr.write(
                    "WorkerDaemon: IPC buffer exceeded 4 MiB without a complete "
                    "frame; closing\n"
                )
                break
            while b"\n" in buffer_bytes:
                raw_line, buffer_bytes = buffer_bytes.split(b"\n", 1)
                if len(raw_line) > _JSON_REPLY_BUDGET_BYTES:
                    sys.stderr.write("WorkerDaemon: dropping IPC line above 1 MiB\n")
                    continue
                # A COMPLETE line that still fails strict UTF-8 is malformed
                # input, not a boundary artifact. Dropping it (with a note)
                # replaces the old errors="replace", which silently rewrote
                # invalid bytes into U+FFFD and dispatched a corrupted
                # request as if it were legal.
                try:
                    line = raw_line.decode("utf-8", errors="strict").strip()
                except UnicodeDecodeError as ex:
                    sys.stderr.write(
                        "WorkerDaemon: dropping malformed request line "
                        f"(invalid UTF-8: {ex})\n"
                    )
                    continue
                if line:
                    buffer += line + "\n"
        except Exception as e:
            sys.stderr.write(f"WorkerDaemon loop error: {e}\n")
            break

    s.close()

if __name__ == "__main__":
    main()
