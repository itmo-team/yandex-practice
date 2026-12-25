import argparse
import csv
import io
import subprocess
from pathlib import Path
from statistics import median

FIELDS = ["mode", "pages", "offers", "failed_pages", "seconds", "peak_bytes"]

def run_once(binary, directory, mode):
    process = subprocess.run([binary, directory, mode], stdout=subprocess.PIPE, text=True)
    if process.returncode != 0:
        raise ValueError(f"Benchmark failed in mode {mode} (exit {process.returncode})")
    reader = csv.DictReader(io.StringIO(process.stdout))
    rows = list(reader)
    if reader.fieldnames != FIELDS or len(rows) != 1 or None in rows[0]:
        raise ValueError("Unexpected benchmark CSV format")
    row = rows[0]
    if row["mode"] != mode or not row["peak_bytes"]:
        raise ValueError(f"Invalid mode or missing peak memory for {mode}")
    if int(row["peak_bytes"]) < 0 or not 0 <= float(row["seconds"]) < float("inf"):
        raise ValueError("Invalid benchmark measurement")
    return row

def main():
    parser = argparse.ArgumentParser(description="Compare parser batch sizes in separate processes")
    parser.add_argument("directory", type=Path, help="Directory with saved .html pages")
    parser.add_argument("--binary", type=Path, default=Path("build/src/modules/benchmarks/parser-benchmark"))
    parser.add_argument("--output", type=Path, default=Path("var/benchmarks.csv"))
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--batch", type=int, default=1)
    args = parser.parse_args()
    if args.runs < 1 or args.batch < 1:
        parser.error("Runs and batch size must be positive")
    modes = ["all", str(args.batch)]
    results = []
    try:
        for run in range(1, args.runs + 1):
            for mode in modes:
                row = run_once(args.binary.resolve(), args.directory, mode)
                counts = (row["pages"], row["offers"], row["failed_pages"])
                if not results:
                    expected = counts
                if counts != expected:
                    raise ValueError(f"Run {run}, mode {mode}: expected {expected}, got {counts}")
                results.append({"run": run, **row})
            modes.reverse()
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with args.output.open("w", newline="", encoding="utf-8") as file:
            writer = csv.DictWriter(file, fieldnames=["run", *FIELDS])
            writer.writeheader()
            writer.writerows(results)
    except (OSError, ValueError, csv.Error) as error:
        parser.error(str(error))
    print(f"Pages: {expected[0]}, offers: {expected[1]}, failed pages: {expected[2]}")
    for mode in ["all", str(args.batch)]:
        rows = [row for row in results if row["mode"] == mode]
        seconds = median(float(row["seconds"]) for row in rows)
        memory = median(int(row["peak_bytes"]) for row in rows)
        print(f"{mode}: median time {seconds * 1000:.2f} ms, median peak {memory / 1048576:.2f} MiB")
    print(f"CSV: {args.output}")

if __name__ == "__main__":
    main()
