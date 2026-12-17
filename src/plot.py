import re
from pathlib import Path
import matplotlib.pyplot as plt
import numpy as np


def parse_benchmark_results(path: Path):
    text = path.read_text(encoding="utf-8")
    sections = {}
    current_section = None
    current_variant = None

    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line:
            continue

        if line.endswith("results:"):
            current_section = line.replace(" results:", "").strip()
            sections[current_section] = {}
            current_variant = None
            continue

        avg_match = re.match(r"^(\S+)\s+\(average of \d+\)\s*:\s*([0-9.eE+-]+)", line)
        if avg_match and current_section:
            variant, avg = avg_match.group(1), float(avg_match.group(2))
            sections[current_section][variant] = {"avg": avg, "runs": []}
            current_variant = variant
            continue

        run_match = re.match(r"^Run \d+:\s*([0-9.eE+-]+)", line)
        if run_match and current_section and current_variant:
            sections[current_section][current_variant]["runs"].append(float(run_match.group(1)))

    pingpong = {}
    for label in ("p50", "p90", "p99", "p99.9", "max time"):
        m = re.search(rf"^{re.escape(label)}:\s*([0-9.eE+-]+)\s*ns", text, re.MULTILINE)
        if m:
            pingpong[label] = float(m.group(1))

    return sections, pingpong


def main():
    # Look for benchmark_results.txt in CWD or repo root
    candidates = [Path("benchmark_results.txt"), Path(__file__).resolve().parent.parent / "benchmark_results.txt"]
    results_path = next((p for p in candidates if p.exists()), None)
    if results_path is None:
        raise FileNotFoundError("Could not find benchmark_results.txt. Run build/Release/spsc.exe first.")

    sections, pingpong = parse_benchmark_results(results_path)
    out_dir = results_path.parent / "docs"
    out_dir.mkdir(exist_ok=True)

    # 1. One-core vs Two-core comparison (elapsed time & throughput)
    if "one_core" in sections and "two_core" in sections:
        order = ["seq", "full", "noalign", "nocache", "seqcst", "lockcost", "mutex"]
        variants = [v for v in order if v in sections["one_core"] and v in sections["two_core"]]

        one_avgs = [sections["one_core"][v]["avg"] for v in variants]
        two_avgs = [sections["two_core"][v]["avg"] for v in variants]
        one_std = [np.std(sections["one_core"][v]["runs"]) if sections["one_core"][v]["runs"] else 0.0 for v in variants]
        two_std = [np.std(sections["two_core"][v]["runs"]) if sections["two_core"][v]["runs"] else 0.0 for v in variants]

        x = np.arange(len(variants))
        width = 0.36

        fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(14, 5))

        ax1.bar(x - width / 2, one_avgs, width, yerr=one_std, capsize=4, label="1 Core (0, 0)", color="#4C72B0")
        ax1.bar(x + width / 2, two_avgs, width, yerr=two_std, capsize=4, label="2 Cores (0, 2)", color="#DD8452")
        ax1.set_xticks(x)
        ax1.set_xticklabels(variants, rotation=20)
        ax1.set_ylabel("Elapsed Time (s) — lower is better")
        ax1.set_title("10M Items: 1 Core vs 2 Cores (Mean ± Std)")
        ax1.legend()
        ax1.grid(axis="y", linestyle="--", alpha=0.4)

        num_items_m = 10.0  # 10M items
        one_tput = [num_items_m / t for t in one_avgs]
        two_tput = [num_items_m / t for t in two_avgs]

        ax2.bar(x - width / 2, one_tput, width, label="1 Core (0, 0)", color="#4C72B0")
        ax2.bar(x + width / 2, two_tput, width, label="2 Cores (0, 2)", color="#DD8452")
        ax2.set_xticks(x)
        ax2.set_xticklabels(variants, rotation=20)
        ax2.set_ylabel("Throughput (M items/sec) — higher is better")
        ax2.set_title("Throughput: 1 Core vs 2 Cores")
        ax2.legend()
        ax2.grid(axis="y", linestyle="--", alpha=0.4)

        plt.tight_layout()
        plt.savefig(out_dir / "ablation_comparison.png", dpi=150)

    # 2. Ping-pong latency percentiles
    if pingpong:
        labels = list(pingpong.keys())
        values = [pingpong[k] for k in labels]

        fig, ax = plt.subplots(figsize=(7, 4.5))
        bars = ax.bar(labels, values, color="#55A868")
        ax.set_yscale("log")
        ax.set_ylabel("One-Way Latency (ns, log scale)")
        ax.set_title("Ping-Pong Latency Percentiles (full)")
        ax.grid(axis="y", linestyle="--", alpha=0.4)

        for bar, val in zip(bars, values):
            ax.text(bar.get_x() + bar.get_width() / 2, val * 1.12, f"{val:.0f} ns", ha="center", va="bottom", fontsize=9)

        plt.tight_layout()
        plt.savefig(out_dir / "pingpong_latency.png", dpi=150)

    plt.show()


if __name__ == "__main__":
    main()
