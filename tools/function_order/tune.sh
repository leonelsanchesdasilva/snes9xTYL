#!/bin/bash
# Finds a new src/psp/function_order.txt, see README.md
set -eu -o pipefail

usage()
{
	echo "usage: $0 [-c] [-s seconds] [-n] game.smc [game.smc ...]"
	echo "  -c  for the build without the Media Engine: function_order_cm.txt"
	echo "  -s  how long to search, 60 seconds by default"
	echo "  -n  only show the result, don't change the order file"
	exit 1
}

seconds=60 install=1 order=src/psp/function_order.txt sound=0
while getopts cs:n option; do
	case $option in
		c) order=src/psp/function_order_cm.txt; sound=1;;
		s) seconds=$OPTARG;;
		n) install=0;;
		*) usage;;
	esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || usage

here=$(cd "$(dirname "$0")" && pwd)
games=()
for game in "$@"; do
	[ -f "$game" ] || { echo "$game does not exist"; exit 1; }
	games+=("$(realpath "$game")")
done

[ -z "${PSPDEV:-}" ] || PATH=$PSPDEV/bin:$PATH
command -v psp-config > /dev/null || { echo "psp-config not found: set PSPDEV or PATH"; exit 1; }
export PSPDEV=${PSPDEV:-$(psp-config --pspdev-path)}
sdk=$(psp-config --pspsdk-path)
psp=$(psp-config --psp-prefix)

cd "$here/../.."
B=${BUILD:-out/function_order}
jobs=${JOBS:-$(( ($(nproc) + 1) / 2 ))}
mkdir -p "$B/runs"
rm -f "$B"/runs/*

# measured frames: name, first, last, seed of the input (0: none, or minus the
# only frame that presses Start, 1000: Start and B in turns), and the search
# sees one in how many. It sees none of the last one, so that shows whether a
# result also holds for other frames.
windows="intro:340:400:0:20 title:860:900:-500:20 early:500:600:1:30 late:800:900:1:30 demo:1900:1960:0:30 menus:1880:1940:1000:30 check:930:1010:2:0"

die() { echo "$1"; exit 1; }

echo "== Building the simulator and the emulator (logs in $B)"
g++ -O2 -march=native -Wall -o "$B/sim" "$here/sim.cpp"
g++ -O3 -march=native -Wall -pthread -o "$B/order" "$here/order.cpp"

# The real build has the function sizes and addresses that matter
[ $sound = 1 ] || make -f makefile_multi ME_ACTIVE=1 OUT_DIR="$B/me" RELEASE_DIR="$B/me" -j$jobs "$B/me/snes9xTYL.elf" > "$B/me.log" 2>&1 \
	|| die "The build failed, see $B/me.log"

# The simulator runs the core of the build without the Media Engine
real="$B/me/snes9xTYL.elf" objects= elf=
[ $sound = 0 ] || real="$B/core/snes9xTYL.elf" elf=$real
for name in bml bsx c4 c4emu cheats cheats2 clip conffile controls cpu cpuexec cpuops crosshairs data debug dma \
	dsp dsp1 dsp2 dsp3 dsp4 fscompat fxdbg fxemu fxinst gfx gfx_mode7 gfx_psp globals memmap msu1 obc1 ppu raster_psp \
	sa1 sa1cpu screenshot sdd1 sdd1emu seta seta010 seta011 seta018 sha256 snapshot snes9x spc7110 srtc stream \
	tile tile_psp tileimpl-h2x1 tileimpl-n1x1 tileimpl-n2x1 apu/apu apu/bapu/dsp/sdsp apu/bapu/smp/smp \
	apu/bapu/smp/smp_state psp/ge_queue psp/blitter psp/pg; do
	objects="$objects $B/core/$name.o"
done
make -f makefile_multi USE_ADHOC=1 FAT_SUPPORT=1 OUT_DIR="$B/core" RELEASE_DIR="$B/core" -j$jobs $objects $elf > "$B/core.log" 2>&1 \
	|| die "The build failed, see $B/core.log"

psp-g++ -march=allegrex -O2 -G0 -w -std=gnu++17 -fno-exceptions -fno-rtti -fsingle-precision-constant \
	-Isrc -Isrc/psp -Isrc/apu -I"$psp/include" -I"$sdk/include" \
	-DFW3X -DPSP -D__PSP__ -DHAVE_STDINT_H -DHAVE_STRINGS_H -DUSE_ADHOC -DFAT_SUPPORT -DNOKERNEL \
	-c "$here/harness.cpp" -o "$B/harness.o"
psp-gcc -march=allegrex -G0 -c "$here/harness.S" -o "$B/harness_start.o"

# link <order file> <result>
link()
{
	local script=$2.ld
	psp-ld --verbose | sed '1,/^====/d;/^====/,$d' | awk -v order="$1" '
		/\*\(\.text\.unlikely/ {
			print "    . = ALIGN(64);"
			while ((getline name < order) > 0) {
				sub(/\r$/, "", name)
				if (sub(/^sa1cpu:/, "", name)) print "    *sa1cpu.o(.text." name ")"
				else if (name != "") print "    *(EXCLUDE_FILE(*sa1cpu.o) .text." name ")"
			}
		}
		{ print }' > "$script"
	psp-g++ -nostdlib -static -Wl,-T,"$script" -Wl,-Ttext=0x08900000 -Wl,-e,_start -Wl,--allow-multiple-definition \
		"$B/harness_start.o" "$B/harness.o" $objects $(sed 's/\r$//; s/.*/-Wl,--defsym=&=stub0/' "$here/stubs.txt") \
		-L"$psp/lib" -L"$sdk/lib" -Wl,--start-group -lpspgu -lstdc++ -lz -lm -lc -lgcc -Wl,--end-group \
		-o "$2" > "$2.log" 2>&1 || { cat "$2.log"; exit 1; }
}

# simulate <build> <0|1: write traces>: all games and windows, several at a time
simulate()
{
	local i window name first last seed every run options
	for i in "${!games[@]}"; do
		for window in $windows; do
			IFS=: read -r name first last seed every <<< "$window"
			run=$B/runs/$1.$i.$name
			options=(--sound $sound)
			if [ "$2" = 1 ] && [ "$every" != 0 ]; then
				options+=(--trace "$B/runs/$i.$name.trace" --every "$every")
			fi
			while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do wait -n || true; done
			{ "$B/sim" "${options[@]}" "$B/$1.elf" "${games[$i]}" "$last" "$seed" "$first" > "$run.out" 2> "$run.err" \
				&& touch "$run.ok"; } &
		done
	done
	wait
	for i in "${!games[@]}"; do
		for window in $windows; do
			run=$B/runs/$1.$i.${window%%:*}
			[ -f "$run.ok" ] || { cat "$run.out" "$run.err"; die "The simulation of ${games[$i]} failed"; }
		done
	done
}

echo "== Simulating the current order"
link "$order" "$B/before.elf"
simulate before 1

echo "== Searching for $seconds seconds"
psp-objdump -h $objects | awk '/file format/ { prefix = /sa1cpu\.o:/ ? "sa1cpu:" : "" }
	$2 ~ /^\.text\./ { print prefix substr($2, 7) }' | sort -u > "$B/movable.txt"
psp-readelf -sW "$real" | awk '
	$4 == "FILE" { prefix = $8 == "sa1cpu.cpp" ? "sa1cpu:" : "" }
	$4 == "FUNC" && $3 > 0 { printf "%s %x %s\n", $2, $3, ($5 == "LOCAL" ? prefix : "") $8 }' | sort > "$B/sizes.txt"
"$B/order" "$seconds" "$jobs" "$B/movable.txt" "$B/sizes.txt" "$order" "$B"/runs/*.trace > "$B/function_order.txt"

echo "== Simulating the new order"
link "$B/function_order.txt" "$B/after.elf"
simulate after 0

echo "== Result: million cycles and instruction cache misses per frame"
result() { sed -n "s/^RESULT.* $2=\([0-9.]*\).*/\1/p" "$1"; }
printf '%-32s %-6s %9s %9s %7s %9s %9s\n' game frames before after change misses after
for i in "${!games[@]}"; do
	for window in $windows; do
		name=${window%%:*}
		old=$B/runs/before.$i.$name new=$B/runs/after.$i.$name
		grep -q " PC " "$old.out" || die "$old.out has no hashes to compare"
		cmp -s "$old.out" "$new.out" || die "The order changed what the emulator does: compare $old.out and $new.out"
		a=$(result "$old.err" mcycles) b=$(result "$new.err" mcycles)
		printf '%-32.32s %-6s %9s %9s %6s%% %9s %9s\n' "$(basename "${games[$i]}")" "$name" "$a" "$b" \
			"$(awk "BEGIN { printf \"%+.1f\", ($b / $a - 1) * 100 }")" "$(result "$old.err" icache)" "$(result "$new.err" icache)"
	done
done

total() { sed -n 's/^RESULT.* mcycles=\([0-9.]*\).*/\1/p' "$B"/runs/$1.*.err | awk '{ sum += $1 } END { print sum }'; }
if ! awk "BEGIN { exit !($(total after) < $(total before)) }"; then
	echo "The new order is not faster: $order stays as it is."
elif [ $install = 1 ]; then
	cp "$B/function_order.txt" "$order"
	echo "Wrote $order. Build the emulator again to use it."
else
	echo "The new order is in $B/function_order.txt"
fi
