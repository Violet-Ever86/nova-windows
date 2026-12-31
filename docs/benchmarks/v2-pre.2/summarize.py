"""Recompute the tables from the sanitized samples (Python 3.8+)."""
import csv
from pathlib import Path
from statistics import mean, median, quantiles

BASE = Path(__file__).resolve().parent
THEMES = ("plain", "static", "motion")


def rows(name):
    with (BASE / name).open(encoding="utf-8", newline="") as src:
        return list(csv.DictReader(src))


def pick(data, **fields):
    return [r for r in data if all(r[k] == v for k, v in fields.items())]


def values(group, key):
    return [float(r[key]) for r in group]


def latency(group, field):
    times = values(group, field)
    p95 = quantiles(times, n=20, method="inclusive")[-1]
    return f"n={len(group)}  {median(times):.2f} / {p95:.2f} ms"


def desktop():
    data = rows("desktop.csv")
    assert len(data) == 150
    print("Desktop window visible, P50 / P95")
    for theme in THEMES:
        group = pick(data, theme=theme)
        for app in ("edge", "notepad"):
            assert len(pick(group, app=app)) == 25
        cpu = sum(values(group, "cpu_ms")) * 100 / (32 * sum(values(group, "window_ms")))
        gpu = mean(values(group, "gpu_pct"))
        ws = median(values(group, "ws_peak"))
        print(theme, latency(group, "visible_ms"),
              f"CPU {cpu:.2f}%  3D {gpu:.2f}%  WS {ws:.1f} MiB")
    motion = pick(data, theme="motion")
    for short in (True, False):
        group = [r for r in motion if (float(r["quiet_ms"]) < 750) == short]
        print("gap < 750" if short else "gap >= 750", latency(group, "visible_ms"))


def frames():
    data = rows("frames.csv")
    assert len(data) == 450
    print("Complete offscreen frame, P50 / P95")
    for theme in THEMES:
        for mode in ("cold", "preload", "resume"):
            group = pick(data, theme=theme, mode=mode)
            assert sorted(values(group, "cycle")) == list(range(1, 51))
            assert all(0 < float(r["first_paint_ms"]) <= float(r["full_ms"]) for r in group)
            assert all((float(r["hidden_ms"]) >= 1000 if mode != "preload"
                        else float(r["hidden_ms"]) == 0) for r in group)
            print(theme, mode, latency(group, "full_ms"),
                  "input jobs", int(sum(values(group, "input_jobs"))),
                  "preload jobs", int(sum(values(group, "preload_jobs"))))
    group = pick(data, theme="motion", mode="preload")
    times = [float(r["preload_cpu_assets_ms"]) + float(r["prepare_device_ms"])
             + float(r["full_ms"]) for r in group]
    print("Motion P50 including preparation", f"{median(times):.2f} ms")
    for key in ("preload_cpu_assets_ms", "prepare_device_ms"):
        print(key, f"{median(values(group, key)):.2f} ms")
    cold = pick(data, theme="motion", mode="cold")
    print("Motion first paint before assets, P50", f"{median(values(cold, 'first_paint_ms')):.2f} ms")


if __name__ == "__main__":
    desktop()
    frames()
