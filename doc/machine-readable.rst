Machine-readable progress
=========================

Every tool accepts two options meant for front ends:

``--machine-readable``
  Turns off the progress that rewrites itself with backspaces and adds
  lines of the form ``@f3 <event> key=value ...`` to stdout, between the
  usual text. Each line is flushed as soon as it's printed.

``--stop-from-stdin``
  A line reading ``stop`` on stdin, or the end of stdin, asks the tool to
  stop safely, exactly as Ctrl+C does. A front end that dies closes the
  pipe, so the tool still stops safely.

Values never contain spaces, and numbers are integers. Sizes are in bytes
and speeds in bytes per second, never scaled.

Events
------

========== ==============================================================
Event      Keys
========== ==============================================================
start      ``tool``, ``version``
step       ``id``, ``index`` (from 1), ``count``
progress   ``done``, ``total`` (when known), ``unit`` (``bytes``, or
           ``ms`` for f3speed's random parts), ``rate`` (bytes/s),
           ``eta`` (seconds, once known)
sample     ``dir`` (``write`` or ``read``), ``t0`` and ``t1`` (ms),
           ``bytes``: one speed reading
wait       ``what=replug``: the user must unplug and replug the drive
result     the tool's results; see below
stopped    ``unrestored``: blocks that couldn't be put back
error      ``cause`` (``device-gone``, ``access-denied``, ``windows-disk``,
           ``no-space``, ``out-of-memory``, ``io``, or ``same-drive``
           when f3brew's reset can't tell the drive from another one
           alike), ``errno``
end        ``code``: the exit code
========== ==============================================================

Exit codes don't change, except that 130 means stopped by the user.

Every event starts a line of its own: in this mode, a text line that
progress would follow, such as ``Creating file 1.h2w ...``, ends first.

Results
-------

f3write
  ``bytes`` written; ``rate``, the average; ``first`` and ``last``, the
  first and last file written (``last=0`` when none was); ``full=1`` when
  the drive filled up.

f3read
  ``ok``, ``bad``, ``changed`` and ``overwritten``, in 512-byte sectors;
  ``bytes`` read; ``rate``, the average; ``complete=1`` when every file in
  the range was there and read to its end.

f3probe
  ``verdict`` (``good``, ``bad``, ``limbo``, ``wraparound`` or ``chain``);
  the ``usable`` and ``announced`` sizes; the ``module``, ``cache`` and
  ``block`` sizes; ``last-sec``, the last usable sector, for fakes only;
  ``ms``, the probe time; ``unrestored``, blocks that couldn't be put
  back. f3probe sends steps but no ``progress``. Its steps are ``cache``,
  ``module``, ``sampling`` and, without ``--destructive``, ``restore``,
  which runs however the probe ends. A drive that goes away ends with
  ``error cause=device-gone`` and exit code 1.

f3brew
  ``good``, ``bad``, ``changed`` and ``overwritten``, in blocks;
  ``first-good`` and ``last-good``, the largest good range, when there is
  one. Its steps are ``write``, ``reset`` and ``read``, those that run; a
  manual reset of a real drive sends ``wait what=replug`` first. The result
  comes only from a read.

f3fix
  ``ok=1`` when the table was written; ``table`` and ``fs``, the types;
  ``first`` and ``last``, the partition's sectors; ``replug=1`` when the
  drive should be unplugged and plugged back in if Windows doesn't show
  the partition. Its one step is ``table``. Stop works until the table is
  being written, which then finishes.

f3speed
  One ``result`` per step, keyed by ``step``:

  - ``write`` and ``read``: ``bytes``; ``ms``, the time spent in
    requests; ``avg``, ``first10`` and ``sustained`` (0 for a step under
    40 s). Their ``sample`` events and times run on an I/O clock that
    advances only while a request is in flight, so making and checking
    data never counts.
  - ``random-write``, ``random-read`` and, with ``--queue-depth`` above 1,
    ``random-write-q<n>`` and ``random-read-q<n>``: ``qd``; ``ops``;
    ``ms``, the wall time; the request times ``avg-us``, ``p99-us``
    (slowest 1%) and ``max-us``.
  - ``all``: ``mismatch``, the bytes that came back different.

  The last step is ``delete``, unless ``--keep-file``. Exit code 2 means
  data came back different. A stopped run deletes its file.
