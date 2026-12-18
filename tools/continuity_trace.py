"""Replay STAT lines from the single-session digital 48 kHz continuity fixture."""
import argparse
import json

FRAMES = 48_000 * 1800


def require(ok, stamp, reason):
    if not ok:
        raise ValueError(f"{stamp} ms: {reason}")


def audit(lines, frames=FRAMES):
    last_ms = rows = depth = peak = 0
    blocks = {"in": 0, "out": 0}
    lead = {}
    phase = 0
    for raw in lines:
        if not raw.startswith("STAT "):
            continue
        _, time, *fields = raw.split()
        ms = int(time)
        row = {key: int(value) for key, value in (f.split("=") for f in fields)}
        require(len(row) == len(fields) and all(v >= 0 for v in row.values()), ms, "bad fields")
        require(0 < ms-last_ms <= 500 if rows else ms == 0, ms, "report gap")
        last_ms = ms
        rows += 1
        state = row["state"]
        require(state in (0, 1, 14, 20) and state >= phase, ms, "state transition")
        phase = state
        require(row["starts"] == int(state != 0), ms, "restart or no start")
        require(not any(row[k] for k in ("silent", "drop", "preset", "events")), ms, "stream fault")
        peak = max(peak, row["peak"])
        require(peak <= 80, ms, "phase error")
        for side, counter in (("in", "rx"), ("out", "dma")):
            n = row[side+"Frames"]
            tail = row[side+"Tail"]
            require(row[side+"Errors"] == row[side+"Silence"] == 0, ms,
                    f"{side} expected {row[side+'Expected']}, saw {row[side+'Seen']}")
            require(0 <= row[counter] < 65536 and n == row[side+"Next"] <= frames, ms, side)
            step = (row[counter]-blocks[side]) % 65536
            require(step <= 550, ms, "counter jump")
            blocks[side] += step
            # Once the first payload arrives, every later frame must be accounted for.
            offset = blocks[side]*48 - n - tail
            require(not tail or n == frames, ms, "early silence")
            if n or side in lead:
                require(offset > 0 and lead.setdefault(side, offset) == offset, ms, "alignment")
            if state == 1 and 0 < n < frames:
                require(row["gain"] == row["target"] == 32768, ms, "gain changed")
            if state >= 14:
                require(n == frames and tail > 0, ms, "truncated payload")
        require(0 <= blocks["in"]-blocks["out"] <= 4, ms, "DMA depth")
        depth = max(depth, blocks["in"]-blocks["out"])
    require(phase == 20 and lead.get("in") == lead.get("out"), last_ms, "closure or alignment")
    return {"frames_per_side": frames, "reports": rows, "last_ms": last_ms,
            "blocks": blocks, "max_pending_blocks": depth, "peak_halfwords": peak,
            "leading_frames": lead["in"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=argparse.FileType("r"))
    print(json.dumps(audit(parser.parse_args().trace), indent=2))
