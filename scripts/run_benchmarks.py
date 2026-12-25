import argparse
import csv
import filecmp
import io
import subprocess
import tempfile
from pathlib import Path
from statistics import median

PARSER_FIELDS = ["mode", "pages", "offers", "failed_pages", "seconds", "peak_bytes"]

ANALYTICS_FIELDS = ["mode", "groups", "changed_groups", "offers", "seconds", "peak_bytes"]

def run_once(command, mode, fields):
    process = subprocess.run(command, stdout=subprocess.PIPE, text=True)
    if process.returncode != 0:
        raise ValueError(f"Benchmark failed in mode {mode} (exit {process.returncode})")
    reader = csv.DictReader(io.StringIO(process.stdout))
    rows = list(reader)
    if reader.fieldnames != fields or len(rows) != 1 or None in rows[0]:
        raise ValueError("Unexpected benchmark CSV format")
    row = rows[0]
    if row["mode"] != mode or not row["peak_bytes"]:
        raise ValueError(f"Invalid mode or missing peak memory for {mode}")
    if int(row["peak_bytes"]) < 0 or not 0 <= float(row["seconds"]) < float("inf"):
        raise ValueError("Invalid benchmark measurement")
    return row

def verify_offers(binary, directory, modes):
    with tempfile.TemporaryDirectory() as folder:
        paths = [Path(folder) / "first", Path(folder) / "second"]
        for mode, path in zip(modes, paths):
            with path.open("wb") as file:
                subprocess.run([binary, directory, mode, "--verify"], stdout=file, check=True)
            if path.stat().st_size == 0:
                raise ValueError("No verification data")
        if not filecmp.cmp(paths[0], paths[1], shallow=False):
            raise ValueError("Parser results differ between modes")

def main():
    parser = argparse.ArgumentParser(description="Compare parser batches or synthetic analytics snapshots")
    parser.add_argument("directory", nargs="?", type=Path, help="Directory with saved .html pages")
    parser.add_argument("--groups", type=int, help="Run synthetic analytics with this many groups")
    parser.add_argument("--changed", type=int, help="Number of synthetic groups to modify before comparing snapshots")
    parser.add_argument("--binary", type=Path, help="Path to the benchmark executable")
    parser.add_argument("--output", type=Path, help="CSV output path")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--batch", type=int, default=1)
    args = parser.parse_args()
    if args.runs < 1 or args.batch < 1:
        parser.error("Runs and batch size must be positive")
    if (args.directory is None) == (args.groups is None):
        parser.error("Provide either an HTML directory or --groups")
    if args.directory is not None:
        if args.changed is not None:
            parser.error("--changed requires --groups")
        modes = ["all", str(args.batch)]
        fields = PARSER_FIELDS
        name = "parser-benchmark"
        output = args.output or Path("var/benchmarks.csv")
    else:
        if args.groups < 1 or args.changed is None or not 0 <= args.changed <= args.groups:
            parser.error("Expected groups > 0 and 0 <= changed <= groups")
        modes = ["full", "partial"]
        fields = ANALYTICS_FIELDS
        name = "analytics-benchmark"
        output = args.output or Path("var/analytics.csv")
    binary = (args.binary or Path("build/src/modules/benchmarks") / name).resolve()
    results = []
    try:
        for run in range(1, args.runs + 1):
            for mode in modes:
                if args.directory is not None:
                    command = [binary, args.directory, mode]
                else:
                    command = [binary, mode, str(args.groups), str(args.changed)]
                row = run_once(command, mode, fields)
                counts = tuple(row[key] for key in fields[1:4])
                if not results:
                    expected = counts
                if counts != expected:
                    raise ValueError(f"Run {run}, mode {mode}: expected {expected}, got {counts}")
                results.append({"run": run, **row})
            modes.reverse()
        if args.directory is not None:
            verify_offers(binary, args.directory, modes)
        output.parent.mkdir(parents=True, exist_ok=True)
        with output.open("w", newline="", encoding="utf-8") as file:
            writer = csv.DictWriter(file, fieldnames=["run", *fields])
            writer.writeheader()
            writer.writerows(results)
    except (OSError, ValueError, csv.Error, subprocess.CalledProcessError) as error:
        parser.error(str(error))
    print(", ".join(f"{key}: {value}" for key, value in zip(fields[1:4], expected)))
    for mode in sorted(modes):
        rows = [row for row in results if row["mode"] == mode]
        seconds = median(float(row["seconds"]) for row in rows)
        memory = median(int(row["peak_bytes"]) for row in rows)
        print(f"{mode}: median time {seconds * 1000:.2f} ms, median peak {memory / 1048576:.2f} MiB")
    print(f"CSV: {output}")

if __name__ == "__main__":
    main()
