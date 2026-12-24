#!/usr/bin/env bash
# Run from the isolated project root after the USB ROM has been linked.
set -euo pipefail
usb=player/experiments/usb
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" "$usb"/arm7/uac.c player/tests/test_usb.c -o test_usb
./test_usb
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" "$usb"/arm7/uac.c player/tests/test_usb_out.c -o test_usb_out
./test_usb_out
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -DUAC_TEST_DATA -I"$usb" -Iplayer/tests "$usb"/arm7/uac.c player/tests/test_usb_link.c -o test_usb_link
./test_usb_link
./test_usb_link 20261223 app
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" -Iplayer/tests -Iplayer/arm9/source "$usb"/arm9/song.twl.c player/tests/test_usb_song.c -o test_usb_song
./test_usb_song
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" "$usb"/arm9/volume.twl.c player/tests/test_usb_volume.c -lm -o test_usb_volume
./test_usb_volume
gcc -std=gnu11 -O1 -Wall -Werror -Wextra -g -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" "$usb"/arm7/knob.c player/tests/test_usb_knob.c -o test_usb_knob
./test_usb_knob

usb=player/experiments/usb
cc=(-std=gnu11 -O2 -fno-omit-frame-pointer -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -Iplayer/tests/pico_mock -Iplayer/common -I"$usb" -Iplayer/build)
gcc "${cc[@]}" player/tests/test_usb_gate.c -o usb_gate
./usb_gate
gcc -Iplayer/tests/session_mock "${cc[@]}" -Iplayer/tests "$usb"/arm9/{gate,volume.twl,song.twl}.c -Wl,--wrap=pc_song_open,--wrap=pc_song_close player/tests/test_usb_session.c -lm -o usb_session
./usb_session
gcc "${cc[@]}" -DARM7 -no-pie -Wl,--section-start=.test_audio=0x02200000 "$usb"/arm7/*.c player/tests/test_usb_slot.c -o test_slot
for mode in {0..13};do timeout 8 ./test_slot "$mode" || { echo "slot fault $mode";exit 1; }; done
echo 'USB fault PASS: DMA in use, removal, timeout, frozen clock, transfer conflict, recovery, firmware pace'
gcc -std=gnu11 -O2 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I"$usb" -Iplayer/engine -Iplayer/arm9/source -Iplayer/common "$usb"/arm9/receiver.c player/engine/{resampler,src_design.twl,src_tables,eq,eq_tables,tone}.c player/tests/test_usb_receiver.c -lm -o ./test_receiver
./test_receiver

usb=player/experiments/usb
ccargs=(-O2 -Wall -Wextra -std=gnu11 -I"$usb" -Iplayer/build "$usb"/arm7/mirror.arm.c)
gcc "${ccargs[@]}" -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all player/tests/test_mirror.c -lm -o test_mirror
./test_mirror

usb=player/experiments/usb
bin="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi"
qemu="${QEMU:-$HOME/qemu/root/usr/bin/qemu-arm}"
opts=(-O2 -Wall -Wextra -std=gnu11 -I"$usb" -Iplayer/build "$usb"/arm7/mirror.arm.c player/tests/test_mirror_arm.c)
arm=(-marm -mcpu=arm7tdmi -nostdlib -ffreestanding -Wl,-z,noexecstack -Wl,-Ttext=0x10000)
gcc "${opts[@]}" -o mirror_host
obj=player/build/arm7/experiments/usb/arm7
real=(-O2 -std=gnu11 -I"$usb" player/tests/test_mirror_arm.c "$obj"/{mirror.arm.c,mirror_fir.s}.o)
"$bin"-gcc "${real[@]}" "${arm[@]}" -o mirror_arm -lgcc
./mirror_host >host.raw
"$qemu" -cpu arm926 ./mirror_arm >arm.raw
test "$(wc -c <host.raw)" -eq $((2048*192+65536*204))
cmp host.raw arm.raw
echo "ARM7 filter PASS $(wc -c <arm.raw) bytes, all 65536 starting phases and 8192 ring offsets"
"$bin"-gcc "${real[@]}" "${arm[@]}" -DMEASURE -o mirror_trace -lgcc
"$bin"-nm -S mirror_trace | grep ' T mirror_render'
"$bin"-objdump -d -M reg-names-raw ./mirror_trace >trace-obj.txt
"$qemu" -cpu arm926 -one-insn-per-tb -d cpu,exec,nochain -D trace-full.txt ./mirror_trace >/dev/null
python3 player/tests/arm7_cost.py trace-obj.txt trace-full.txt

# Startup robustness of the receiver (prior case: test_receiver above).
bash player/tests/usb/test_receiver_start.sh
