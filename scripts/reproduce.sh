#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/.."
cli=${KERNELSCOPE_BIN:-./build/kernelscope}
mkdir -p results

# Compare fresh outputs without changing the checked-in measurements.
check() {
    local file=$1
    diff -u "experiments/$file.csv" "results/$file.csv"
    printf '%s matched (%d configurations)\n' "$file" "$(($(wc -l < "results/$file.csv") - 1))"
}

"$cli" cpu examples/workloads/process5.txt --algorithm all --cores 2 --quantum 2 --boost 10 \
    --csv > results/schedulers.csv
check schedulers

"$cli" system examples/contention.txt --refs examples/contention.refs --algorithm fcfs,rr \
    --frames 4,6 --tlb 4,8 --disk-ticks 3 --csv > results/contention.csv
check contention

"$cli" system examples/workloads/process5.txt --algorithm all --policy all --frames 4,16,64 \
    --tlb 0,8,32 --cores 2 --quantum 2 --boost 10 --seed 42 --disk-ticks 4 \
    --switch-ticks 1 --csv > results/integrated.csv
check integrated

"$cli" system examples/studio.txt --frames 2,4,6,8,12,16 --algorithm fcfs,rr,stcf \
    --cores 2 --quantum 4 --boost 10 --policy lru --tlb 4 --disk-ticks 2 --regions 4 \
    --locality 80 --seed 42 --csv > results/studio.csv
check studio

# Keep the trace and frame capacity fixed while varying translation cache size.
for size in 0 1 2 4 8; do
    "$cli" memory examples/belady.csv --policy lru --frames 5 --levels 2 --tlb "$size" --csv
done | awk 'NR == 1 || $1 !~ /^policy,/' > results/translation.csv
check translation

# The original large traces stay outside the repository.
if [[ -n ${TRACE_DIR:-} ]]; then
    for trace in fotonik3d gcc x264; do
        file="$TRACE_DIR/${trace}_memoryTrace.txt"
        for size in 0 8 32 128 256; do
            "$cli" memory "$file" --policy lru --frames 256 --levels 2 --tlb "$size" --csv |
                awk -v name="$trace" 'NR==1 {if (name=="fotonik3d") print "trace," $0; next} {print name "," $0}'
        done
    done | awk '!/^trace,/ || NR==1' > results/tlb.csv
    check tlb
fi
