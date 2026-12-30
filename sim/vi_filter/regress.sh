#!/bin/bash
# The scan-out against its model (tb_vi.cpp): the filters at 320 (doubled to 640), the VI's scales (440 x 330, 384 in a
# 597-clock window, other pitches and steps), the hi-res pictures (filters off), the crop options, PAL, and the TV system
# changing between fields; 32-bit pictures; and the Picture options (Deblur, 32-bit).
#   ./regress.sh      (builds obj_vi first)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; cd "$HERE"
./build.sh >/dev/null || exit 1
T=./obj_vi/tb_vi; fail=0; n=0
run() { out=$("$@" 2>&1); n=$((n+1)); case "$out" in *": PASS ("*) ;; *) echo "FAIL: $* -> $(echo "$out" | tail -2)"; fail=$((fail+1));; esac; }
run $T 1 0 30 320; run $T 2 1 40 320; run $T 5 1 30 320 1
run $T 1 0 30 440; run $T 3 1 30 440 1                 # 440 x 330: X_SCALE 0x2C0, Y_SCALE 0x580
run $T 7 1 30 384; run $T 9 0 30 384 1                 # 384 wide: 0x20E in a 597 clock window, 222 lines from line 9
run $T 3 0 30 640; run $T 4 0 30 640p                  # hi-res: 640 x 480 (its even rows) and 640 x 240, filters off
TB_PX0=28 TB_PW=584 TB_Y0=12 TB_ROWS=216 run $T 3 1 30 292   # 292 x 216, a pixel two clocks, centred
TB_XS=0x200 TB_YS=0x400 run $T 2 0 30 352              # a 1:1 window of a wider buffer
TB_XS=0x333 TB_YS=0x7FF run $T 4 1 30 500
TB_XS=0x100 TB_YS=0x300 run $T 5 0 30 360              # (an enlargement)
TB_XS=0x3F0 TB_YS=0x400 run $T 6 1 30 480
TB_PX0=100 TB_PW=400 TB_Y0=20 TB_ROWS=150 run $T 8 1 30 320   # a window inside the field
TB_PX0=0 TB_PW=1 run $T 8 0 30 320
TB_CROPV=3 TB_CROPR=2 run $T 8 1 30 320
TB_CROPV=5 TB_CROPR=1 run $T 8 0 30 440
TB_CROPL=2 TB_CROPR=2 run $T 8 1 30 320
TB_CROPL=1 run $T 8 0 30 440
TB_CROPL=3 TB_CROPR=3 run $T 8 1 30 320
TB_PAL=1 run $T 6 1 30 320; TB_PAL=1 run $T 6 0 30 440
TB_SEQ=0,1,1,0,0 run $T 2 1 30 320
# serrated pictures (VI_CTRL SERRATE, hi-res), sent woven: the picture's 640 x 480 rows in order, a progressive frame of 528 lines
# (PAL 626) each field, its slot word -- libultra's modes (WIDTH 640, Y_SCALE 2.0), a 1280 pitch (WIDTH 1280, Y_SCALE 1.0, 237 lines), a
# window, the crop, PAL, the TV system changing; a serrated 240-row buffer (640ps), or another pitch (704s): not a pair of fields, as it is
run $T 3 0 30 640s; run $T 4 1 30 1280s; run $T 5 0 30 640ps; run $T 6 0 30 704s
TB_NOWEAVE=1 run $T 3 0 30 640s; TB_NOWEAVE=1 run $T 4 1 30 1280s    # no_weave (an analog 15 kHz output): a serrated picture is never woven
TB_ROWS=237 TB_Y0=1 run $T 2 0 30 1280s; TB_ROWS=237 TB_Y0=1 run $T 6 0 30 640s
TB_PX0=100 TB_PW=400 TB_Y0=20 TB_ROWS=150 run $T 8 0 30 640s
TB_CROPV=5 TB_CROPR=1 run $T 8 0 30 1280s
TB_PAL=1 run $T 6 0 30 640s; TB_PAL=1 run $T 7 0 30 1280s
TB_SEQ=0,1,1,0,0 run $T 2 0 30 640s
# a serrated picture the VI scales (WIDTH 640, Y_SCALE under 2.0): the frame's line 2 j + p the field p's line j, as the VI has it
TB_YS=6AA run $T 3 0 30 640s; TB_YS=600 TB_PX0=32 TB_PW=584 TB_Y0=4 TB_ROWS=230 run $T 4 0 30 640s; TB_YS=7FF TB_LOAD=5 run $T 5 0 30 640s
# the SDRAM loaded: the scan-out granted 16 words in each round of n + 1 masters (the arbiter's round robin: 6 ports, so 5 is its worst case, 16.7 %); a serrated
# woven frame reads twice what a hi-res field does (153,600 words: 14.7 % of the SDRAM's cycles)
TB_LOAD=2 run $T 3 0 30 640s; TB_LOAD=5 run $T 3 0 30 1280s; TB_LOAD=5 run $T 4 0 30 640s; TB_LOAD=5 TB_PAL=1 run $T 5 0 30 1280s
TB_RDY=25 run $T 6 0 30 640s
# PAL: libultra's mode (V_SYNC 0x271, V_START 0x5F0239: 237 lines from the field's first line, Y_SCALE 1.0) and a wide one: V_START 0x2F0269 = 285 lines from before the
# field's first (47 against 95), Y_SCALE 0x35C on a 240-row buffer, which the runtime fits to the 240-line field (lang/n64rt/n64rt_vifit.h: 240 lines, Y_SCALE 0x3FD:
# the last line the buffer's row 238 as the VI's 285th is) -- so that none of the buffer's rows is cut, as the 240-line scan-out before the VI's window showed it
TB_PAL=1 TB_Y0=0 TB_ROWS=237 run $T 3 0 30 320
TB_PAL=1 TB_Y0=0 TB_ROWS=240 TB_YS=3FD run $T 4 1 30 320
TB_PAL=1 TB_Y0=0 TB_ROWS=240 TB_YS=3FD TB_CROPV=3 run $T 5 0 30 320
TB_SEQ=0,1,1,0,0 TB_Y0=0 TB_ROWS=240 TB_YS=3FD run $T 6 0 30 320       # (NTSC <-> PAL with the fitted window)
# 32-bit pictures (VI_STATUS type 3: RGBA8888, a pixel a word, the coverage in the alpha byte's top bits): the filters on each
# channel's top five bits, a row of twice the words, no hidden plane read; scaled, hi-res, woven, and under the SDRAM's load
TB_PX32=1 run $T 1 0 30 320; TB_PX32=1 run $T 2 1 40 320; TB_PX32=1 run $T 5 1 30 320 1; TB_PX32=1 run $T 3 1 30 440 1
TB_PX32=1 run $T 3 0 30 640p; TB_PX32=1 run $T 4 0 30 640s; TB_PX32=1 TB_CROPV=3 TB_CROPR=2 TB_PAL=1 run $T 8 1 30 320
TB_PX32=1 TB_LOAD=5 run $T 6 1 30 320 1; TB_PX32=1 TB_LOAD=5 run $T 7 0 30 640p; TB_PX32=1 TB_LOAD=2 run $T 4 0 30 640s
# the core's "Picture" options (docs/video_options.md). Deblur: the anti-alias and divot filters are bypassed (the dedither stays as the game
# asked); 32-bit: no dedither, a 16-bit picture to the full range, a 32-bit picture with its own low three bits (the anti-alias centre's too);
# both: scaled, windowed, hi-res, woven, PAL, cropped, the SDRAM loaded
TB_DEBLUR=1 run $T 1 0 30 320; TB_DEBLUR=1 run $T 2 1 40 320 1; TB_DEBLUR=1 run $T 3 1 30 440 1; TB_DEBLUR=1 run $T 7 1 30 384; TB_DEBLUR=1 run $T 3 1 30 640p
TB_DEBLUR=1 run $T 4 1 30 640s; TB_DEBLUR=1 TB_PAL=1 TB_CROPV=3 TB_CROPR=2 run $T 5 1 30 320 1; TB_DEBLUR=1 TB_PX32=1 run $T 3 1 30 440 1
TB_OUT32=1 run $T 1 0 30 320; TB_OUT32=1 run $T 2 1 40 320 1; TB_OUT32=1 run $T 3 1 30 440 1; TB_OUT32=1 run $T 7 1 30 384; TB_OUT32=1 run $T 3 0 30 640p
TB_OUT32=1 run $T 4 1 30 640s; TB_OUT32=1 TB_PAL=1 TB_CROPV=3 TB_CROPR=2 run $T 5 1 30 320 1; TB_OUT32=1 TB_LOAD=5 run $T 6 1 30 320 1
TB_OUT32=1 TB_PX32=1 run $T 1 0 30 320; TB_OUT32=1 TB_PX32=1 run $T 2 1 40 320 1; TB_OUT32=1 TB_PX32=1 run $T 3 1 30 440 1; TB_OUT32=1 TB_PX32=1 run $T 3 0 30 640p
TB_OUT32=1 TB_PX32=1 run $T 4 0 30 640s; TB_OUT32=1 TB_PX32=1 TB_PAL=1 TB_CROPV=3 run $T 8 1 30 320 1; TB_OUT32=1 TB_PX32=1 TB_LOAD=5 run $T 6 1 30 320 1
TB_OUT32=1 TB_DEBLUR=1 run $T 2 1 30 320 1; TB_OUT32=1 TB_DEBLUR=1 TB_PX32=1 run $T 3 1 30 440 1; TB_OUT32=1 TB_DEBLUR=1 run $T 4 1 30 640s
# the shadow plane of a 16-bit picture (the RDP writes it with the 32-bit setting: docs/video_options.md): each colour word read after its
# shadow word, a pixel's low bits taken from it where its check is the pixel's, else the top bits again; scaled, windowed, hi-res, under
# the SDRAM's load. (A woven frame is shown without it: the run checks that it reads none.)
TB_OUT32=1 TB_SHADOW=1 run $T 1 0 30 320; TB_OUT32=1 TB_SHADOW=1 run $T 2 1 40 320 1; TB_OUT32=1 TB_SHADOW=1 run $T 3 1 30 440 1; TB_OUT32=1 TB_SHADOW=1 run $T 7 1 30 384
TB_OUT32=1 TB_SHADOW=1 run $T 3 0 30 640p; TB_OUT32=1 TB_SHADOW=1 run $T 4 1 30 640s; TB_OUT32=1 TB_SHADOW=1 run $T 5 0 30 1280s
TB_OUT32=1 TB_SHADOW=1 TB_PAL=1 TB_CROPV=3 TB_CROPR=2 run $T 5 1 30 320 1; TB_OUT32=1 TB_SHADOW=1 TB_DEBLUR=1 run $T 2 1 30 320 1
TB_OUT32=1 TB_SHADOW=1 TB_LOAD=5 run $T 6 1 30 320 1; TB_OUT32=1 TB_SHADOW=1 TB_LOAD=5 run $T 7 0 30 640p; TB_OUT32=1 TB_SHADOW=1 TB_LOAD=5 run $T 4 0 30 640s
TB_OUT32=1 TB_SHADOW=1 TB_RDY=25 run $T 6 1 30 320 1; TB_OUT32=1 TB_SHADOW=1 TB_RDY=25 run $T 3 0 30 640p
TB_OUT32=1 TB_SHADOW=1 TB_SEQ=0,1,1,0,0 run $T 2 1 30 320
# the VI blanked (H_START 0, an origin out of the RDRAM: the DMA reads nothing) after a picture: black, not the last row read on every line
TB_BLANK=1 run $T 1 0 30 320; TB_BLANK=1 run $T 3 0 30 640p; TB_BLANK=1 run $T 3 0 30 640s
# Smooth 2x: doubled pixels and both ends of a cropped, offset window. Other scales and woven frames pass through.
TB_SMOOTH=1 run $T 1 1 35 320 1
TB_SMOOTH=1 TB_PX0=17 TB_PW=600 TB_CROPL=2 TB_CROPR=1 TB_CROPV=4 run $T 3 1 30 320
TB_SMOOTH=1 TB_OUT32=1 TB_SHADOW=1 TB_LOAD=5 run $T 5 0 30 320
TB_SMOOTH=1 TB_DEBLUR=1 TB_BLANK=1 run $T 7 1 30 320 1
TB_SMOOTH=1 TB_DEBLUR=1 TB_OUT32=1 TB_PX32=1 TB_PAL=1 run $T 2 1 30 320
TB_SMOOTH=1 run $T 3 1 30 440 1
TB_SMOOTH=1 run $T 4 0 30 640p
TB_SMOOTH=1 TB_XS=200 run $T 5 1 30 640s
# A right crop can cover a narrow picture, with or without Smooth 2x.
TB_PW=3 TB_ROWS=8 TB_CROPR=2 run $T 8 0 30 320
TB_SMOOTH=1 TB_PW=3 TB_ROWS=8 TB_CROPR=2 TB_DEBLUR=1 TB_OUT32=1 TB_PX32=1 run $T 2 0 0 320
TB_SMOOTH=1 TB_PW=4 TB_ROWS=8 TB_CROPR=2 run $T 8 0 30 320
TB_SMOOTH=1 TB_PX0=7 TB_PW=3 TB_ROWS=8 TB_CROPR=2 run $T 8 0 30 320
TB_SMOOTH=1 TB_PX0=7 TB_PW=5 TB_ROWS=8 TB_CROPR=2 run $T 8 0 30 320
TB_SMOOTH=1 TB_XS=200 run $T 5 1 30 640ps  # serrated input displayed progressively
# the runtime's fit of a window taller than the field (host test of lang/n64rt/n64rt_vifit.h)
cc -O1 -o obj_vi/vifit_test vifit_test.c && n=$((n+1)) && { out=$(./obj_vi/vifit_test 2>&1); case "$out" in *"vifit: PASS"*) ;; *) echo "FAIL: vifit_test"; echo "$out" | tail -4; fail=$((fail+1));; esac; }
# the scan-out's base of a serrated picture, field by field (rcp_vi.sv): the woven pitches keep the first field's, any other the field's own
export VERILATOR_ROOT="${VERILATOR_ROOT:-$HOME/local/usr/share/verilator}"
"${VERILATOR:-$HOME/local/usr/bin/verilator}" --cc --exe --build -j 8 -O1 -Wno-fatal -Wno-lint -Wno-style --top-module rcp_vi --Mdir obj_origin \
    "$HERE/../../rtl/soc/rcp_vi.sv" tb_origin.cpp -o tb_origin > obj_origin.log 2>&1 || { grep -E "%Error" obj_origin.log | head; fail=$((fail+1)); }
n=$((n+1)); out=$(./obj_origin/tb_origin 2>&1); case "$out" in *"tb_origin: PASS"*) ;; *) echo "FAIL: tb_origin"; echo "$out" | tail -6; fail=$((fail+1));; esac
echo "vi_filter regress: $n runs, $fail failed"
exit $fail
