"""Readings taken from one trace."""

import math


def crossings(values, low, high):
    """Where the signal passes the middle: [(position, rising)]."""
    middle = (low + high) / 2
    margin = max((high - low) * 0.1, 1.0)  # noise around the middle is not an edge
    out = []
    side = 0
    last = None  # latest crossing of the middle itself
    for i, v in enumerate(values):
        if i and (values[i - 1] < middle) != (v < middle):
            last = i - 1 + (middle - values[i - 1]) / (v - values[i - 1])
        now = 1 if v > middle + margin else -1 if v < middle - margin else side
        if side and now != side and last is not None:
            out.append((last, now > 0))
        side = now
    return out


def edge_time(values, low, high, at, rising):
    """Points between 10 % and 90 % of the edge at `at`."""
    lo, hi = low + (high - low) * 0.1, low + (high - low) * 0.9
    first, second = (lo, hi) if rising else (hi, lo)

    def seek(target, i, step):
        while 0 <= i < len(values) - 1:
            a, b = values[i], values[i + 1]
            if a != b and min(a, b) <= target <= max(a, b):
                return i + (target - a) / (b - a)
            i += step
        return None

    start, end = seek(first, int(at), -1), seek(second, int(at), 1)
    return end - start if start is not None and end is not None and end >= start else None


def levels(raw):
    """The flat bottom and top of the signal, or its extremes when it has none."""
    low, high = min(raw), max(raw)
    if high - low < 8:
        return low, high
    middle = (low + high) / 2
    histogram = [0] * 256
    for v in raw:
        histogram[v] += 1
    half = range(low, int(middle) + 1), range(int(middle) + 1, high + 1)
    out = []
    for side, extreme in zip(half, (low, high)):
        total = sum(histogram[v] for v in side)
        top = max(side, key=lambda v: histogram[v])
        near = sum(histogram[v] for v in range(max(top - 2, 0), min(top + 3, 256)))
        out.append(top if near * 2 > total else extreme)
    return tuple(out)


def measure(raw, scale, dt, device_hz=0):
    """`raw` are ADC codes, `scale` volts per code and `dt` seconds per point."""
    n = len(raw)
    low, high = min(raw), max(raw)
    mean = sum(raw) / n - 128
    square = sum((v - 128) * (v - 128) for v in raw) / n
    m = {
        "vpp": (high - low) * scale, "vmax": (high - 128) * scale, "vmin": (low - 128) * scale,
        "vavg": mean * scale, "vrms": math.sqrt(square) * scale,
        "vac": math.sqrt(max(square - mean * mean, 0)) * scale,
        "freq": None, "period": None, "duty": None, "rise": None, "fall": None,
        "clip": low == 0 or high == 255,
    }
    if high - low < 6:  # noise only
        return m
    base, top = levels(raw)
    edges = crossings(raw, base, top)
    rising = [p for p, up in edges if up]
    falling = [p for p, up in edges if not up]
    series = rising if len(rising) >= len(falling) else falling
    period = (series[-1] - series[0]) / (len(series) - 1) if len(series) > 1 else None
    if period:
        inside = [(p, up) for p, up in edges if series[0] <= p <= series[-1]]
        time_high = 0.0
        since, state = series[0], series is rising
        for p, up in inside:
            if state and not up:
                time_high += p - since
            if up:
                since = p
            state = up
        m["duty"] = 100 * time_high / (series[-1] - series[0])
    # The device counts over its whole record, but reports whole hertz.
    if device_hz and (not period or 0.5 / device_hz < 0.3 / (series[-1] - series[0])):
        m["freq"] = float(device_hz)
    elif period:
        m["freq"] = 1 / (period * dt)
    if m["freq"]:
        m["period"] = 1 / m["freq"]
    for name, up in (("rise", True), ("fall", False)):
        times = [edge_time(raw, base, top, p, u) for p, u in edges if u == up]
        times = [t for t in times if t is not None]
        if times:
            m[name] = sum(times) / len(times) * dt
    return m
