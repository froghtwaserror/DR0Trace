#!/usr/bin/env python3
import json, sys, argparse
import pyarrow as pa
import pyarrow.parquet as pq

def convert(src, dst):
    rows = []
    with open(src, "r", encoding="utf-8") as f:
        for line in f:
            if not line.strip(): continue
            rows.append(json.loads(line))
    # simple schema mapping
    tbl = pa.Table.from_pylist(rows)
    pq.write_table(tbl, dst, compression="zstd")
    print(f"Wrote {dst} ({len(rows)} rows)")

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("src"), ap.add_argument("dst")
    a = ap.parse_args()
    convert(a.src, a.dst)
