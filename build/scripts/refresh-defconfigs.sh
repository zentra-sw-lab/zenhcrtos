#!/bin/bash

set -u

script_name=$(basename "$0")

usage()
{
	cat <<EOF
Usage: ${script_name} [options] [sdk-dir]

Refresh SDK defconfig files by loading each defconfig through Kconfig and
copying output/.config back to configs/<defconfig>.

Options:
  -h, --help              Show this help
  -c, --configs-dir DIR   Config directory, relative to sdk-dir by default
                           (default: configs)
  -o, --output DIR        Build output directory used by make O=<DIR>
                           (default: output)
  -p, --pattern GLOB      Defconfig filename pattern
                           (default: *defconfig)
  -n, --dry-run           Print matched defconfigs without modifying files
  -k, --keep-going        Continue after a failed defconfig
      --include-bl        Also process *_bl_defconfig files

Examples:
  ${script_name}
  ${script_name} /path/to/other/sdk
  ${script_name} --dry-run /path/to/other/sdk
  ${script_name} --include-bl --output output-refresh /path/to/other/sdk
EOF
}

die()
{
	echo "error: $*" >&2
	exit 1
}

log()
{
	echo "$*"
}

configs_dir=configs
output_dir=output
pattern='*defconfig'
sdk_dir=
dry_run=0
keep_going=0
skip_bl=1

while [ "$#" -gt 0 ]; do
	case "$1" in
		-h|--help)
			usage
			exit 0
			;;
		-c|--configs-dir)
			[ "$#" -ge 2 ] || die "$1 needs an argument"
			configs_dir=$2
			shift 2
			;;
		-o|--output)
			[ "$#" -ge 2 ] || die "$1 needs an argument"
			output_dir=$2
			shift 2
			;;
		-p|--pattern)
			[ "$#" -ge 2 ] || die "$1 needs an argument"
			pattern=$2
			shift 2
			;;
		-n|--dry-run)
			dry_run=1
			shift
			;;
		-k|--keep-going)
			keep_going=1
			shift
			;;
		--include-bl)
			skip_bl=0
			shift
			;;
		--)
			shift
			[ "$#" -le 1 ] || die "too many arguments after --"
			[ "$#" -eq 0 ] || sdk_dir=$1
			break
			;;
		-*)
			die "unknown option: $1"
			;;
		*)
			[ -z "$sdk_dir" ] || die "unexpected argument: $1"
			sdk_dir=$1
			shift
			;;
	esac
done

[ -n "$sdk_dir" ] || sdk_dir=.

cd "$sdk_dir" || die "cannot enter sdk dir: $sdk_dir"
sdk_dir=$(pwd -P)

[ -f Makefile ] || die "Makefile not found in $sdk_dir"
[ -d "$configs_dir" ] || die "config directory not found: $configs_dir"

export TERM=${TERM:-dumb}

configs=()
skipped=0

while IFS= read -r -d '' cfg; do
	base=$(basename "$cfg")

	if [ "$skip_bl" -eq 1 ] && [[ "$base" == *_bl_defconfig ]]; then
		skipped=$((skipped + 1))
		continue
	fi

	configs+=("$cfg")
done < <(find "$configs_dir" -maxdepth 1 -type f -name "$pattern" -print0 | sort -z)

total=${#configs[@]}

log "SDK: $sdk_dir"
log "Configs: $configs_dir"
log "Output: $output_dir"
log "Matched: $total, skipped: $skipped"

[ "$total" -gt 0 ] || die "no defconfig files matched"

if [ "$dry_run" -eq 1 ]; then
	for cfg in "${configs[@]}"; do
		echo "$(basename "$cfg")"
	done
	exit 0
fi

failed=0

for i in "${!configs[@]}"; do
	cfg=${configs[$i]}
	base=$(basename "$cfg")
	step=$((i + 1))

	log "[$step/$total] make $base"

	if make O="$output_dir" "$base"; then
		if [ ! -f "$output_dir/.config" ]; then
			echo "error: $output_dir/.config was not generated for $base" >&2
			failed=$((failed + 1))
			[ "$keep_going" -eq 1 ] || exit 1
			continue
		fi

		cp -f "$output_dir/.config" "$cfg"
	else
		echo "error: make $base failed" >&2
		failed=$((failed + 1))
		[ "$keep_going" -eq 1 ] || exit 1
	fi
done

if [ "$failed" -ne 0 ]; then
	echo "finished with $failed failed defconfig(s)" >&2
	exit 1
fi

log "finished: refreshed $total defconfig file(s)"
