"""Python interface to libtmpltr.

    import tmpltr

    with tmpltr.Templater(cluster=True) as t:
        t.process_file("/var/log/messages")
        for record in t.templates():
            print(record.count, record.clustered)

The shared library must be installed. Set TMPLTR_LIBRARY to the full path of
the library to use one that is not in the normal search path.

Text is converted with surrogateescape, so log data that is not UTF-8 is kept.
"""

import ctypes
import ctypes.util
import os
from collections import namedtuple

__all__ = ["Templater", "Template", "Field", "Parsed", "TmpltrError", "Cancelled", "version",
           "EMPTY", "NEW", "KNOWN", "IGNORED", "MATCH", "NO_MATCH",
           "LIMIT"]

# results of Templater.process_line()
EMPTY, NEW, KNOWN, IGNORED, MATCH, NO_MATCH, LIMIT = range(7)

_ERR_CANCELLED = -4

Template = namedtuple("Template", "pattern clustered sample count")
Field = namedtuple("Field", "type value")
Parsed = namedtuple("Parsed", "pattern fields")


class TmpltrError(Exception):
    """A library call failed, code is the TMPLTR_ERR_ value."""

    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


class Cancelled(TmpltrError):
    """The progress callback stopped the work."""


class _Record(ctypes.Structure):
    _fields_ = [("pattern", ctypes.c_char_p), ("clustered", ctypes.c_char_p),
                ("sample", ctypes.c_char_p), ("count", ctypes.c_uint64)]


_LOG_FN = ctypes.CFUNCTYPE(None, ctypes.c_int, ctypes.c_char_p, ctypes.c_void_p)
_MATCH_FN = ctypes.CFUNCTYPE(None, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p)
_PROGRESS_FN = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_uint64, ctypes.c_uint64, ctypes.c_void_p)
_TEMPLATE_FN = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.POINTER(_Record), ctypes.c_void_p)


def _load():
    path = os.environ.get("TMPLTR_LIBRARY") or ctypes.util.find_library("tmpltr")
    if not path:
        raise ImportError("libtmpltr was not found, install it or set TMPLTR_LIBRARY")
    lib = ctypes.CDLL(path)
    ptr, text, num = ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int
    for name, result, args in (
            ("version", text, []),
            ("new", ptr, []),
            ("free", None, [ptr]),
            ("last_error", text, [ptr]),
            ("set_cluster", num, [ptr, num]),
            ("set_cluster_depth", num, [ptr, num]),
            ("set_greedy", num, [ptr, num]),
            ("set_max_templates", num, [ptr, ctypes.c_uint64]),
            ("set_max_memory", num, [ptr, ctypes.c_uint64]),
            ("set_debug", num, [ptr, num]),
            ("set_log_callback", num, [ptr, _LOG_FN, ptr]),
            ("set_match_callback", num, [ptr, _MATCH_FN, ptr]),
            ("set_progress_callback", num, [ptr, _PROGRESS_FN, ctypes.c_uint, ptr]),
            ("ignore_template", num, [ptr, text]),
            ("ignore_template_file", num, [ptr, text]),
            ("match_template", num, [ptr, text]),
            ("match_template_file", num, [ptr, text]),
            ("match_line", num, [ptr, text]),
            ("match_line_file", num, [ptr, text]),
            ("process_line", num, [ptr, text, ctypes.c_size_t]),
            ("process_file", num, [ptr, text]),
            ("process_fd", num, [ptr, num]),
            ("foreach", num, [ptr, _TEMPLATE_FN, ptr]),
            ("line_count", ctypes.c_uint64, [ptr]),
            ("match_count", ctypes.c_uint64, [ptr]),
            ("template_count", ctypes.c_uint64, [ptr]),
            ("dropped_count", ctypes.c_uint64, [ptr]),
            ("memory_used", ctypes.c_uint64, [ptr]),
            ("parse_line", num, [ptr, text, ctypes.c_size_t]),
            ("parsed_template", text, [ptr]),
            ("parsed_field", text, [ptr, ctypes.c_uint, text])):
        function = getattr(lib, "tmpltr_" + name)
        function.restype = result
        function.argtypes = args
    return lib


_lib = _load()


def _encode(value):
    return value if isinstance(value, bytes) else value.encode("utf-8", "surrogateescape")


def _decode(value):
    return None if value is None else value.decode("utf-8", "surrogateescape")


def version():
    """Return the version of the library."""
    return _decode(_lib.tmpltr_version())


class Templater:
    """Collects the templates of log lines, or finds the lines that match.

    on_match(line) is called for each matching line in match mode.
    on_log(level, message) gets the messages of the library.
    on_progress(lines, bytes) is called every progress_interval lines while a
    file is processed. Return True to stop, which raises Cancelled.

    After max_templates templates, lines with a new template are only counted,
    see dropped_count. max_memory is the same for the bytes that the templates
    use, see memory_used. 0 is no limit, None is the default of the library.

    An exception in a callback is raised again by the method that caused it.
    Do not use one object in two threads at the same time.
    """

    def __init__(self, cluster=False, cluster_depth=None, greedy=False, debug=0,
                 on_match=None, on_log=None, on_progress=None, progress_interval=10000,
                 max_templates=None, max_memory=None):
        self._ctx = None
        self._raised = None
        self._callbacks = []
        self._ctx = _lib.tmpltr_new()
        if not self._ctx:
            raise MemoryError("tmpltr_new() failed")
        self._call("set_cluster", bool(cluster))
        self._call("set_greedy", bool(greedy))
        self._call("set_debug", debug)
        if cluster_depth is not None:
            self._call("set_cluster_depth", cluster_depth)
        if max_templates is not None:
            if max_templates < 0:
                raise ValueError("max_templates must be 0 or more")
            self._call("set_max_templates", max_templates)
        if max_memory is not None:
            if max_memory < 0:
                raise ValueError("max_memory must be 0 or more")
            self._call("set_max_memory", max_memory)
        if on_match:
            self._callback("set_match_callback", _MATCH_FN(
                lambda line, size, user: self._guard(on_match, _decode(line))))
        if on_log:
            self._callback("set_log_callback", _LOG_FN(
                lambda level, message, user: self._guard(on_log, level, _decode(message))))
        if on_progress or on_match:
            # also stops soon after an exception in on_match
            self._callback("set_progress_callback", _PROGRESS_FN(
                lambda lines, size, user: self._progress(on_progress, lines, size)),
                progress_interval)

    def close(self):
        """Free the memory of the library, the object cannot be used after."""
        if self._ctx:
            _lib.tmpltr_free(self._ctx)
            self._ctx = None

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()

    def __del__(self):
        if getattr(self, "_ctx", None) and _lib is not None:
            self.close()

    def _callback(self, name, function, *args):
        # ctypes needs a reference for as long as the library can call it
        self._callbacks.append(function)
        self._call(name, function, *args, None)

    def _guard(self, function, *args):
        # an exception cannot go through C code, keep the first one
        if self._raised is None:
            try:
                return function(*args)
            except BaseException as error:  # pylint: disable=broad-except
                self._raised = error
        return None

    def _progress(self, function, lines, size):
        stop = self._guard(function, lines, size) if function else False
        return 1 if stop or self._raised is not None else 0

    def _call(self, name, *args):
        if not self._ctx:
            raise ValueError("Templater is closed")
        result = getattr(_lib, "tmpltr_" + name)(self._ctx, *args)
        if self._raised is not None:
            error, self._raised = self._raised, None
            raise error
        if result < 0:
            kind = Cancelled if result == _ERR_CANCELLED else TmpltrError
            raise kind(result, _decode(_lib.tmpltr_last_error(self._ctx)))
        return result

    def ignore_template(self, pattern):
        """Do not collect lines that have this template."""
        self._call("ignore_template", _encode(pattern))

    def ignore_template_file(self, path):
        """Ignore the templates in a file, one for each line."""
        self._call("ignore_template_file", os.fsencode(path))

    def match_template(self, pattern):
        """Turn on match mode and add a template to look for."""
        self._call("match_template", _encode(pattern))

    def match_template_file(self, path):
        """Turn on match mode and add the templates in a file."""
        self._call("match_template_file", os.fsencode(path))

    def match_line(self, line):
        """Turn on match mode and add the template of a log line."""
        self._call("match_line", _encode(line))

    def match_line_file(self, path):
        """Turn on match mode and add the templates of the lines in a file."""
        self._call("match_line_file", os.fsencode(path))

    def process_line(self, line):
        """Process one line (str or bytes), returns NEW, KNOWN, MATCH, ..."""
        data = _encode(line)
        return self._call("process_line", data, len(data))

    def process_file(self, path):
        """Process a file."""
        self._call("process_file", os.fsencode(path))

    def process_fd(self, fd):
        """Process an open file descriptor, for example a pipe."""
        self._call("process_fd", fd)

    def parse(self, line):
        """Return the template and the fields of a line, without collecting."""
        data = _encode(line)
        count = self._call("parse_line", data, len(data))
        kind = ctypes.create_string_buffer(1)
        fields = []
        for index in range(count):
            value = _decode(_lib.tmpltr_parsed_field(self._ctx, index, kind))
            fields.append(Field(kind.raw.decode("ascii"), value))
        return Parsed(_decode(_lib.tmpltr_parsed_template(self._ctx)) or "", fields)

    def templates(self):
        """Return a list with the collected templates, most frequent first."""
        found = []

        def add(record):
            item = record.contents
            found.append(Template(_decode(item.pattern), _decode(item.clustered),
                                  _decode(item.sample), item.count))

        def visit(record, user):
            self._guard(add, record)
            return self._raised is not None

        self._call("foreach", _TEMPLATE_FN(visit), None)
        found.sort(key=lambda item: (-item.count, item.pattern))
        return found

    @property
    def line_count(self):
        """Number of lines processed."""
        return self._call("line_count")

    @property
    def match_count(self):
        """Number of lines that matched."""
        return self._call("match_count")

    @property
    def template_count(self):
        """Number of templates collected."""
        return self._call("template_count")

    @property
    def dropped_count(self):
        """Number of lines not collected because of max_templates or max_memory."""
        return self._call("dropped_count")

    @property
    def memory_used(self):
        """Bytes that the collected templates use."""
        return self._call("memory_used")
