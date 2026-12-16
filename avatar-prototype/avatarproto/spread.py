"""Work on many independent points, spread over the processor's cores.

The tools that lay a texture on the head ask the same of some millions of texels, each on its own (what lies nearest on
the model, what colour is there). NumPy and SciPy do that on one core, but let go of Python's lock while they do it, so
pieces of the points run side by side in threads. A point's answer does not depend on the piece it is in: what comes
out is the same, to the bit, as from one piece after the other.
"""
from __future__ import annotations

import collections
import os
from concurrent.futures import ThreadPoolExecutor

WORKERS = max(2, min(12, (os.cpu_count() or 4) - 2))


def over(count: int, piece: int, work) -> None:
    """work(slice) for every stretch of `piece` of the `count` points. It writes its answers itself."""
    pieces = [slice(a, min(a + piece, count)) for a in range(0, count, piece)]
    if len(pieces) < 2:
        for s in pieces:
            work(s)
        return
    with ThreadPoolExecutor(WORKERS) as pool:
        for _ in pool.map(work, pieces):            # (an exception in a piece comes out here)
            pass


def each(items, work, workers: int = WORKERS) -> list:
    """[work(x) for x in items], side by side, in the items' order."""
    with ThreadPoolExecutor(workers) as pool:
        return list(pool.map(work, items))


def stream(items, work, workers: int = WORKERS):
    """(x, work(x)) for x of a long row of items (a video's frames), in their order, no more than a few in hand at a time."""
    with ThreadPoolExecutor(workers) as pool:
        waiting = collections.deque()
        for x in items:
            waiting.append((x, pool.submit(work, x)))
            if len(waiting) > 2 * workers:
                x, answer = waiting.popleft()
                yield x, answer.result()
        for x, answer in waiting:
            yield x, answer.result()
