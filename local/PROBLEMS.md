# Problems: what was seen, why, and what the driver does now

Code comments, tests and commits cite these numbers ("problem #15", "#16").
Each entry: **Problem** (what the user saw), **Cause** (what was found),
**Fix** (what the code does now, with the commits). #1-#13 were fixed in the
615 branch; on `local/vidmem-620` they live inside the port commit d2a4dd7f
(the hashes below are the 615 originals, reachable with `git log --all`).
#14 was dropped. The rules (R) and ideas (I) cited in the code are in
`README.md`.

## #1 Policy step under the locks

- **Problem:** WebGPU micro-stutter: Chrome and kwin lost 2-4 frames every ~2 s.
- **Cause:** each policy step held the RM locks ~20 ms. It walked all clients
  twice, and for every buffer shared with kwin scanned every client again for
  the other holders (quadratic).
- **Fix:** a holder index sorted by memdesc, a second walk only if the step
  moved something (0e53e939; p50 3.9 ms on the host); the index built once per
  locked operation (64419546); only processes whose memory changed walked
  again (61917519); FIFO's channel list instead of every object (d251bfa7).

## #2 The recorder stalled the driver

- **Problem:** a stutter in every gamerec recording.
- **Cause:** gamerec read `evict.sh status` every 10 s; each read held the RM
  locks 9-14 ms.
- **Fix:** status only at the start, the end and at marks; the rest from the
  vidmem_proc trace events (d5ce6c31).

## #3 Channel group leaked on GSP

- **Problem:** plasmashell crashed; no new GPU application could start until a
  reboot.
- **Cause:** NVIDIA's kchangrpapiConstruct_IMPL: the channel group was
  allocated on GSP, then ctxBufPoolReserve failed with vidmem full, and the
  failure path sent no RPC_FREE; later allocations got STATE_IN_USE.
- **Fix:** NV_RM_RPC_FREE_ON_ERROR on that path, as kchannelConstruct does
  (708f92bb). Test: nvtest `ctxroom`.

## #4 "can't update VA space"

- **Problem:** errors in the kernel log.
- **Cause:** not established. A mapping already existed at that VA; every case
  came 1-6 s after an evict and a restore of the same app in one step (#9).
- **Fix:** none of its own; gone with #9's fix (2637d828). Test: nvtest
  `vaflip` (4d6faf31); 12 h on the host without it.

## #5 Slow copies on eviction

- **Problem:** a game frozen for 0.9-1.6 s.
- **Cause:** the game's headroom was refilled synchronously inside its own
  allocation (Battle.net's 290 MB copied out there), and our copy merging
  (_ceutilsContigRun) recomputed the run for every 64 KB piece: 0.4 GB/s
  instead of ~10.
- **Fix:** headroom refilled by a background work item in 256 MB pieces, locks
  released between them (44f2337b, vepHeadroomRequest/vepHeadroomRun); a run
  walked once (c53f6811): 16-27 GB/s.

## #6 Out and back in circles next to a game

- **Problem:** 30-40 ms hitches next to a game.
- **Cause:** hidden apps came back every 30-60 s and went out again at the
  game's next allocation.
- **Fix:** others come back only while the focused game keeps its headroom,
  with a 60 s hold (2637d828); hidden apps come back only after the window they
  made room for left the focus and there was room for 300 s
  (9a8c8c74, VIDMEM_EVICT_HIDDEN_BACK_SEC); a visible window drawing from
  sysmem comes back at once (13a352ae, e6da39f9).

## #7 The focused app refused next to a background game

- **Problem:** a WebGPU page in focus died next to a background game.
- **Cause:** the game was protected from everyone but the compositor, and PMA
  failed with enough free memory in 64 KB holes.
- **Fix:** the focus takes what it needs from visible processes and the
  previously focused window, whole chunks made free, then a retry
  (423cbf8c, vidmemEvictMakeRoomPlace); a focused non-game pays with its own
  older memory instead of a denial (beacf23e, `evict.sh fgown`); a visible
  game's blocks only move inside vidmem for a focused app (03c8392b, R5).

## #8 Make-room on every small allocation

- **Problem:** 4-11 ms under the locks.
- **Cause:** every allocation of a game near its limit tried make-room and
  walked all clients, also with nobody to move.
- **Fix:** what could move at the last walk is remembered per level; nobody to
  move, no walk (1a09e700).

## #9 Out and back in the same step

- **Problem:** hundreds of useless moves (ghostty 449 times).
- **Cause:** NvU64 underflow in "how long ago": a timestamp newer than the
  step's start wrapped to ~584 years, so the 60 s hold never applied.
- **Fix:** all such math through VE_AGO_NS, the hold in every pass, nobody
  back while the focus has memory in sysmem (2637d828).

## #10 The focused game stuck in sysmem

- **Problem:** low fps for minutes until the settings were lowered.
- **Cause:** restore was all or nothing with a 256 MB margin, and the game
  filled any room that came free (1353 failed restores).
- **Fix:** restore in pieces, whatever fits, time-limited (9c7817df); whole
  when it fits with 16 MB to spare (76b30737). Test: nvtest `fgback`.

## #11 A failed restore first moved others out

- **Problem:** useless moves and log noise.
- **Cause:** a restore moved others out before checking that it could fit.
- **Fix:** nobody moves unless free plus freeable memory makes the restore fit
  (1a09e700).

## #12 Room for the compositor took the game's memory

- **Problem:** a 0.5 s freeze: kwin's 32 MB took 284 MB of the game.
- **Cause:** the compositor needs whole free 2 MB chunks; moving 64 KB-page
  allocations freed bytes, not chunks; make-room was told "non-contiguous" for
  PHYSICALITY_DEFAULT.
- **Fix:** 2 MB-page allocations first, hidden and idle processes first, the
  game last (b61d5a5e); what is needed + 16 MB (76b30737); the real PMA request
  passed to make-room (d294cce4, 04a2088a).

## #13 New contexts failed in fragmented vidmem

- **Problem:** xdg-desktop-portal crashed.
- **Cause:** 35 MB free in 1 MB pieces; channel context buffers
  (ctxBufPoolReserve) could not make room.
- **Fix:** on failure ctxBufPoolReserve makes whole chunks free and retries
  (82739e6a, vidmemEvictMakeRoomForKernel). Test: nvtest `ctxroom`.

## #15 Chrome's contiguous buffers in a loop

- **Problem:** freezes up to 1.5 s, 75 GB of copies in an evening.
- **Cause:** Chrome asked for contiguous 130-288 MB buffers up to 30 times a
  second; the cheapest window by MB was often Chrome's own previous buffer or
  WoW's blocks (640 MB in 1.52 s).
- **Fix:** never the requester's own memory, victims by its level (b07cfc01);
  window contents moved inside vidmem first (b3041fd1); big buffers restored
  through a window (54fc1d88, 3efab90a); whole allocations charged (31701834);
  only windows whose movable memory has room (0bcbf4c9). Tests:
  `contigloop-test.sh`, `contig-test.sh`.

## #16 Fragmentation

- **Problem:** all of the above later in a session: 7 GB free, the longest
  piece under 1 GB.
- **Cause:** allocations of different lifetimes, restores and moves landing
  anywhere.
- **Fix:** moves inside vidmem (b3041fd1, `evict.sh move`); background
  compaction and best-fit placement (253b2326, `evict.sh compact`), the focus
  included (44ae109a, 0354e95b); buffers shared with the compositor
  (54fc1d88, `moveshared`); the game and the others on opposite sides
  (6fba7371, `placesides`); the game's memory moved last (0f47f0e2).

## #17 Compaction could not move a game's blocks

- **Problem:** 107 idle compaction steps in five hours; Chrome denied 8 of 17
  contiguous buffers with 1-2 GB free.
- **Cause:** compaction moved allocations of at most 32 MB; the game held
  6.3 GB in 64-256 MB blocks.
- **Fix:** step size by who pays the pause: up to 96 MB of the focus, 256 MB
  of others (e7cf3d20, `evict.sh compactbig`); compaction near a game aimed at
  buffers actually requested (bf25c75c, d829fb33, 8b56b5d8); whole allocations
  charged (a2860543).

## #18 System memory allocated under the RM locks

- **Problem:** the whole screen (game, kwin) frozen 0.2-1.1 s, several times
  an hour in Path of Exile 2 sessions (recordings 2026-12-12..15; 33 s of the
  game waiting in 225 min on 2026-12-14).
- **Cause:** moving an allocation to sysmem allocates system pages as big as
  its GPU pages (2 MB, 64 KB), with NVIDIA's `__GFP_RETRY_MAYFAIL`: with RAM
  full and in pieces (zram swap 15-38 GB in use, 60 % of the kernel's
  compactions failing) the kernel swapped out and compacted inside the call,
  0.2-0.8 s, while the RM API and GPU locks were held. 92-96 % of the time of
  moves over 50 ms; 1394 such allocations failed in the end on 2026-12-14.
- **Fix:** the evicting thread allocates without waiting
  (nv_sysalloc_nowait in `kernel-open/nvidia/nv-vm.c`: no direct reclaim or
  compaction for pages over 4 KB, kswapd woken): NVIDIA's page pool or the
  free lists, or a fast failure. What it could not get is put into the pool
  by a kernel thread of its own, outside the RM locks (nv_sysalloc_prefill,
  retrying while reclaim catches up); the move is tried again at a later
  step, and the pool's shrinker gives the pages back under memory pressure.
  Test: `sysalloc-test.sh` (RAM in pieces; RAM full with swap on zram). On a
  rented RTX 3060 Ti the old driver spent 115-594 ms per move allocating
  under the locks and never moved the 1 GB app with the swap on zram; now
  1-38 ms, and the app is moved within 8 s.
  A move put off for pages not at hand is expected, not an error: it is
  counted in the status (`system pages:` line) and leaves no line in the
  kernel log (2026-12-21: about 90 of them in a 16 min session wrote 59
  "problem" lines and four automatic marks into the recording). Other
  failures of that allocation are still logged.

## #19 Chromium apps remaking big contiguous buffers

- **Problem:** parts of a Chrome page blank and flickering next to a game; the
  game waiting 127 s in a 7 h session behind TradingView (168 waits over
  16 ms, the longest 0.68 s).
- **Cause:** Chrome and TradingView remake scanout buffers of 100-130 MB
  several times a second; NVKMS asks for them contiguous. Next to a game the
  free memory is in pieces (800-1800 MB free, the longest run 112-162 MB), so
  a new buffer either needs a window cleared or gets the run its predecessor
  just freed. (a) After any app's make-room that found nothing, everybody's
  was skipped for a second (one rest for all): on 2026-12-15 13:07-13:09
  Chrome, in focus, had 245 buffers refused untried and 35 refused after a
  try; the page part was not drawn. (b) A buffer placed in the run just
  freed waits under the RM API lock for that run to be scrubbed: 3.7-6.5 ms
  per buffer (0.02 ms when another free run holds it), and the game's RM
  calls wait behind it.
- **Fix:** (a) the rest after a fruitless make-room holds back only the app it
  was for (a table of 16 requesters, `_veFruitlessNote()` in
  `vidmem_evict_policy.c`): 200 ms for the window in focus, 5 s for any other
  window while a game is in focus, 1 s otherwise. Tests:
  `sim/scenarios/room-rest.scn`, `roomrest-test.sh` (on a rented RTX 3060 Ti
  the old driver refused the focused app's 256 MB buffers 0.3 s after
  another app's fruitless try in 2 of 3 runs; now it gets them, 5 of 5). (b) not changed: keeping a
  second free run for such buffers next to a game means compaction steps,
  i.e. pauses of the game (the 2026-11-16 choice, VIDMEM_EVICT_COMPACT_NEED_TIMES
  1), and scrubbing is the copy engine's speed.

## #20 A see-through overlay taken for the game

- **Problem:** with exiled-exchange-2 (a trade overlay for Path of Exile 2)
  running, the game was never in focus for the driver: hidden 158 of 237 min
  on 2026-12-14, its memory moved out for the windows "in front". With the
  game closed the overlay stays up, and the window in focus (Chrome) was
  "hidden" too (the live table, 2026-12-16: the overlay `f g`, every other
  window `h`).
- **Cause:** the overlay is an unmanaged (override-redirect) X11 window over
  the whole screen, above everything, transparent and taking no input. The
  hint writers took such a window for a fullscreen X11 game: it covered the
  windows under it and was the foreground when the active window did not
  show.
- **Fix:** the hint writers take an unmanaged window over a screen for an
  overlay when it has a window role (`WM_WINDOW_ROLE`; Chromium and Electron
  set it, games do not) or lies over a shown fullscreen window of another
  process: it covers nothing, is not the foreground, gets no `g`. KWin
  script, vram-hintd (X11 window managers) and the GNOME extension (only the
  second test there: mutter reads no role of override-redirect windows).
  KWin reports no input hint for unmanaged windows, so "takes no input"
  cannot be the test. vram-hintd also looked up an unmanaged window's pid in
  a cache kept by window id, which a new client reuses: a second unmanaged
  window took the first one's pid. Tests: `kwin-hints-test.sh` (a KWin of
  its own with Xwayland, no GPU: the old script made the game `h` under the
  overlay), `hint-writers-test.sh` (Openbox, xfwm4, GNOME: an overlay over a
  fullscreen window, an unmanaged game over normal windows, an overlay with a
  role).

## #21 The game paused by moves of its memory

- **Problem:** 20-67 pauses of the game per session, 5-14 of them over 16 ms,
  up to ~60 ms (eight Path of Exile 2 sessions, 2026-12-12..15).
- **Cause:** by the game's window state at the time: in focus 25 pauses in
  all, the longest 12.7 ms; visible while the user was in another window
  (Telegram, Chrome, Claude on the other monitor) 242, up to 60 ms; hidden 77,
  up to 41 ms, mostly #20 (the overlay "covered" the game). A pause is one
  move of a whole block (256-512 MB) inside vidmem with the game's channels
  stopped: compaction (the game's memory already goes last) or room for the
  focused app's contiguous buffers, which by the focus rule wins over a game
  that is not in focus. Of the game's moves over 16 ms 38-45 % was the PMA
  phase (512 MB: 24 ms copy, 26 ms PMA). On a rented RTX 3060 Ti
  (move-test, 58 allocations a batch) the PMA phase was 41 ms a batch, of
  which 22 ms was the driver's own search for the new place
  (`_vidmemBestFitRange()`: every 64 KB frame of vidmem, both avoided ranges
  tested on each, 0.38 ms a moved allocation) and 16 ms PMA's allocation.
- **Fix:** the search goes a word of 64 frames at a time, the avoided ranges
  marked taken first: 0.95 ms a batch instead of 22 (the same results, 200000
  random maps compared with the old loop); move-test's moves took 4.1 s in
  all instead of 5.0, the longest 150 ms instead of 174. Not taken:
  placing moves in already scrubbed memory first: PMA 27 -> 6 ms a batch, but
  the copy got slower by as much (the scrub then runs beside it on the copy
  engine), 7 % in all, and it splits longer free runs. The trace's
  vidmem_move has `pmanew_us` now, PMA's allocation of the new pages, so the
  next recordings tell whether the host's 26 ms are that allocation (waiting
  for a scrub) or the rest.


## #22 The whole system reset with vidmem full, on NVIDIA's stock driver

- **Problem:** 2026-12-20 19:15, Path of Exile 2 in play, the machine reset
  and booted again (RTX 3080 Ti 12 GB, kernel 7.3.9, KWin Wayland). The
  stock 620.85.02 modules were running, not this tree's: the kernel had been
  updated and ours were installed for the old one only (KWin's hint writer
  logged "device not open" the whole session). 19:12:40 and 19:14:56 KWin:
  `GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT`, "Failed to create an offscreen
  framebuffer". 19:14:30 NVRM: check failed at gpu_vaspace.c:4088,
  `NV_ERR_INVALID_ARGUMENT` from `_gvaspaceMappingInsert`,
  "dmaAllocMapping_GM107: can't update VA space for mapping"; vidmem then
  11614 of 12288 MB in use, 285 MB free (the game 4814 MB, Path of Building
  1640, Blender 1580, a Chromium app 718, plasmashell 471, kwin 334). 19:15:13
  a second Path of Building started; 19:15:16 the last line of the journal;
  19:16:25 the next boot, reset reason "software wrote 0x6 to reset control
  register 0xCF9" (the kernel runs with panic=10).
- **Cause:** not found. No panic text, Xid, OOM or MCE line was saved
  (/sys/fs/pstore not looked at). A kernel panic with the automatic reboot
  is a guess from the reset reason and panic=10; that the VA-space error or
  the full vidmem led to it is a guess too (the error is an invalid
  argument, not a lack of memory, and 46 s passed before the journal ends).
  RAM was not short (33 GB available, swap up to 10 GB, I/O pressure 37-53 %
  through the recording).
- **Fix:** none; nothing of this tree was involved. Kept as what the stock
  driver did with the same set of programs and vidmem full. After a kernel
  update the modules are to be built and installed for the new kernel
  (`build.sh`, `install.sh`), or the stock ones load. The only copy of that
  boot's journal is the recording 20261220_184730 (gamerec).
