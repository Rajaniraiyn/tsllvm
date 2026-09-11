#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
time_bin=${TIME_BIN:-/usr/bin/time}
compiler=${TSLLVM:-"$root/target/release/tsllvm"}
source_file=${1:-"$root/benchmarks/numeric.ts"}
output_dir=${OUTPUT_DIR:-"$root/target/baseline"}
binary="$output_dir/$(basename "${source_file%.*}")"

mkdir -p "$output_dir"

if [[ ! -x "$compiler" ]]; then
  cargo build --manifest-path "$root/Cargo.toml" --release --quiet
fi

measure() {
  local metrics=$1
  shift
  if [[ -x "$time_bin" ]]; then
    "$time_bin" -f '%e,%M' -o "$metrics" "$@"
    return
  fi

  local start end seconds
  start=$(date +%s%N)
  "$@"
  end=$(date +%s%N)
  seconds=$(awk -v start="$start" -v end="$end" 'BEGIN { printf "%.6f", (end-start)/1000000000 }')
  printf '%s,NA\n' "$seconds" > "$metrics"
}

compile_metrics=$(mktemp)
runtime_metrics=$(mktemp)
trap 'rm -f "$compile_metrics" "$runtime_metrics"' EXIT

measure "$compile_metrics" \
  "$compiler" build "$source_file" -o "$binary" -O3 >/dev/null 2>&1
measure "$runtime_metrics" "$binary" >/dev/null

IFS=, read -r compile_seconds compile_peak_kib < "$compile_metrics"
IFS=, read -r runtime_seconds runtime_peak_kib < "$runtime_metrics"
binary_bytes=$(stat -c '%s' "$binary")

printf 'source,compile_seconds,compile_peak_kib,binary_bytes,runtime_seconds,runtime_peak_kib\n'
printf '%s,%s,%s,%s,%s,%s\n' \
  "${source_file#"$root/"}" \
  "$compile_seconds" \
  "$compile_peak_kib" \
  "$binary_bytes" \
  "$runtime_seconds" \
  "$runtime_peak_kib"
