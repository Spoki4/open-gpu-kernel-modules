/*
 * Local patch (not upstream): tracepoints of the vidmem reserve / eviction
 * patch, system "nvidia_vidmem". RM side: src/nvidia/inc/kernel/mem_mgr/
 * vidmem_trace.h (event types, argument order); recorder and report:
 * local/trace/nvtrace.py. Fields are key=value so the text trace parses
 * without the format files. Times in microseconds, sizes in KB or MB as
 * named.
 */

#include "conftest.h"

#undef TRACE_SYSTEM
#define TRACE_SYSTEM nvidia_vidmem

#if !defined(_TRACE_NV_VIDMEM_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_NV_VIDMEM_H

#include <linux/tracepoint.h>

#define NV_VMT_ARGS 14

#define NV_VMT_WHY                                                           \
    { 0, "manual" }, { 1, "auto" }, { 2, "pressure" }, { 3, "alloc" },       \
    { 4, "restore" }, { 5, "room" }, { 6, "idle-back" }, { 7, "hot" },       \
    { 8, "access" }, { 9, "born" }, { 10, "compact" }

#define NV_VMT_HINT { 0, "-" }, { 1, "h" }, { 2, "v" }, { 3, "f" }

// One evict (op=evict) or restore (op=restore) batch of process pid.
// a: op(1 evict, 2 restore), why, bytes, allocs, failed, shared, channels,
//    total ns, quiesce, sysmem alloc, copy, remap, pma, sysmem free, and of
//    pma the allocation of new vidmem pages (ns; problem #21)
TRACE_EVENT(vidmem_move,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u32, op)
        __field(u32, why)
        __field(u64, kb)
        __field(u32, allocs)
        __field(u32, failed)
        __field(u32, shared)
        __field(u32, channels)
        __field(u64, total_us)
        __field(u64, quiesce_us)
        __field(u64, sysalloc_us)
        __field(u64, copy_us)
        __field(u64, remap_us)
        __field(u64, pma_us)
        __field(u64, sysfree_us)
        __field(u64, pmanew_us)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->op = a[0];
        __entry->why = a[1];
        __entry->kb = a[2] >> 10;
        __entry->allocs = a[3];
        __entry->failed = a[4];
        __entry->shared = a[5];
        __entry->channels = a[6];
        __entry->total_us = a[7] / 1000;
        __entry->quiesce_us = a[8] / 1000;
        __entry->sysalloc_us = a[9] / 1000;
        __entry->copy_us = a[10] / 1000;
        __entry->remap_us = a[11] / 1000;
        __entry->pma_us = a[12] / 1000;
        __entry->sysfree_us = a[13] / 1000;
        __entry->pmanew_us = a[14] / 1000;
    ),
    TP_printk("op=%s pid=%u comm=%s why=%s kb=%llu allocs=%u failed=%u shared=%u channels=%u "
              "total_us=%llu quiesce_us=%llu sysalloc_us=%llu copy_us=%llu remap_us=%llu "
              "pma_us=%llu sysfree_us=%llu pmanew_us=%llu",
              (__entry->op == 1) ? "evict" : ((__entry->op == 2) ? "restore" : "move"), __entry->pid, __entry->comm,
              __print_symbolic(__entry->why, NV_VMT_WHY), __entry->kb, __entry->allocs,
              __entry->failed, __entry->shared, __entry->channels, __entry->total_us,
              __entry->quiesce_us, __entry->sysalloc_us, __entry->copy_us, __entry->remap_us,
              __entry->pma_us, __entry->sysfree_us, __entry->pmanew_us)
);

// Channels of process pid were off for paused_us (its GPU work stood still).
// a: quiesce mode, channels, tsgs, preempt ok, preempt refused, stop ns,
//    paused ns, status
TRACE_EVENT(vidmem_pause,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u32, mode)
        __field(u32, channels)
        __field(u32, tsgs)
        __field(u32, preempt_ok)
        __field(u32, preempt_refused)
        __field(u64, stop_us)
        __field(u64, paused_us)
        __field(u32, status)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->mode = a[0];
        __entry->channels = a[1];
        __entry->tsgs = a[2];
        __entry->preempt_ok = a[3];
        __entry->preempt_refused = a[4];
        __entry->stop_us = a[5] / 1000;
        __entry->paused_us = a[6] / 1000;
        __entry->status = a[7];
    ),
    TP_printk("pid=%u comm=%s mode=%u channels=%u tsgs=%u preempt_ok=%u preempt_refused=%u "
              "stop_us=%llu paused_us=%llu status=0x%x",
              __entry->pid, __entry->comm, __entry->mode, __entry->channels, __entry->tsgs,
              __entry->preempt_ok, __entry->preempt_refused, __entry->stop_us,
              __entry->paused_us, __entry->status)
);

// The user reserve turned away an allocation of pid (the RM client's process).
// a: bytes, free bytes, of it in the reserve block, outcome, kernel client
TRACE_EVENT(vidmem_reserve,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u64, kb)
        __field(u64, free_mb)
        __field(u64, block_free_mb)
        __field(u32, outcome)
        __field(u32, kernel)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->kb = a[0] >> 10;
        __entry->free_mb = a[1] >> 20;
        __entry->block_free_mb = a[2] >> 20;
        __entry->outcome = a[3];
        __entry->kernel = a[4];
    ),
    TP_printk("pid=%u comm=%s kb=%llu free_mb=%llu block_free_mb=%llu outcome=%s kernel=%u",
              __entry->pid, __entry->comm, __entry->kb, __entry->free_mb, __entry->block_free_mb,
              __print_symbolic(__entry->outcome, { 0, "denied" }, { 1, "room" }, { 2, "sysmem" }),
              __entry->kernel)
);

// vidmemEvictMakeRoom() for an allocation of pid: the allocating thread
// waited us for it. a: bytes, wanted MB, avail MB after, ok, ns, level
TRACE_EVENT(vidmem_makeroom,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u64, kb)
        __field(u64, want_mb)
        __field(u64, avail_mb)
        __field(u32, ok)
        __field(u64, us)
        __field(u32, level)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->kb = a[0] >> 10;
        __entry->want_mb = a[1];
        __entry->avail_mb = a[2];
        __entry->ok = a[3];
        __entry->us = a[4] / 1000;
        __entry->level = a[5];
    ),
    TP_printk("pid=%u comm=%s kb=%llu want_mb=%llu avail_mb=%llu ok=%u us=%llu level=%u",
              __entry->pid, __entry->comm, __entry->kb, __entry->want_mb, __entry->avail_mb,
              __entry->ok, __entry->us, __entry->level)
);

// One vidmem allocation that took the lock-trace threshold or more (evict.sh
// trace-lock), the allocating thread holding the API lock throughout; where
// its time went. a: bytes, contiguous, total ns, before PMA ns (the reserve
// and cushion checks, make-room for a denial, the headroom request), the
// first PMA allocation ns (with any wait for pages still being scrubbed),
// make-room after a PMA failure and the retry ns, waiting for the GPU lock
// ns, the rest ns (memory descriptor, the RPC to GSP, mappings), status,
// created in sysmem
TRACE_EVENT(vidmem_alloc,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u64, kb)
        __field(u32, contig)
        __field(u64, total_us)
        __field(u64, check_us)
        __field(u64, pma_us)
        __field(u64, room_us)
        __field(u64, lockwait_us)
        __field(u64, rest_us)
        __field(u32, status)
        __field(u32, born)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->kb = a[0] >> 10;
        __entry->contig = a[1];
        __entry->total_us = a[2] / 1000;
        __entry->check_us = a[3] / 1000;
        __entry->pma_us = a[4] / 1000;
        __entry->room_us = a[5] / 1000;
        __entry->lockwait_us = a[6] / 1000;
        __entry->rest_us = a[7] / 1000;
        __entry->status = a[8];
        __entry->born = a[9];
    ),
    TP_printk("pid=%u comm=%s kb=%llu contig=%u total_us=%llu check_us=%llu pma_us=%llu room_us=%llu "
              "lockwait_us=%llu rest_us=%llu status=0x%x born=%u",
              __entry->pid, __entry->comm, __entry->kb, __entry->contig, __entry->total_us, __entry->check_us,
              __entry->pma_us, __entry->room_us, __entry->lockwait_us, __entry->rest_us, __entry->status,
              __entry->born)
);

// One policy step; its phases at the end (a[10..13]): the GPU's engine samples
// (an RPC to GSP), the work-submission check of every channel, the walks
// over every client's allocations, the moves (evict, restore, compaction,
// windows), then of that a compaction step and the moves it made (the rest
// of it is its look at every allocation). a: ns, queue ns (1 Hz timer to start: waiting for the API
// lock), avail MB (free outside the block), block free MB, block largest
// contiguous free MB, evicted MB, busiest pid, hints active, processes,
// trigger (0 timer, 1 hints)
TRACE_EVENT(vidmem_tick,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u64, us)
        __field(u64, queue_us)
        __field(u64, avail_mb)
        __field(u64, block_free_mb)
        __field(u64, block_largest_mb)
        __field(u64, evicted_mb)
        __field(u32, busiest)
        __field(u32, hints)
        __field(u32, procs)
        __field(u32, trigger)
        __field(u64, sample_us)
        __field(u64, submit_us)
        __field(u64, walk_us)
        __field(u64, move_us)
        __field(u64, compact_us)
        __field(u64, compact_move_us)
    ),
    TP_fast_assign(
        __entry->us = a[0] / 1000;
        __entry->queue_us = a[1] / 1000;
        __entry->avail_mb = a[2];
        __entry->block_free_mb = a[3];
        __entry->block_largest_mb = a[4];
        __entry->evicted_mb = a[5];
        __entry->busiest = a[6];
        __entry->hints = a[7];
        __entry->procs = a[8];
        __entry->trigger = a[9];
        __entry->sample_us = a[10] / 1000;
        __entry->submit_us = a[11] / 1000;
        __entry->walk_us = a[12] / 1000;
        __entry->move_us = a[13] / 1000;
        __entry->compact_us = a[14] / 1000;
        __entry->compact_move_us = a[15] / 1000;
    ),
    TP_printk("us=%llu queue_us=%llu avail_mb=%llu block_free_mb=%llu block_largest_mb=%llu "
              "evicted_mb=%llu busiest=%u hints=%u procs=%u trigger=%s sample_us=%llu submit_us=%llu "
              "walk_us=%llu move_us=%llu compact_us=%llu compact_move_us=%llu",
              __entry->us, __entry->queue_us, __entry->avail_mb, __entry->block_free_mb,
              __entry->block_largest_mb, __entry->evicted_mb, __entry->busiest, __entry->hints,
              __entry->procs, __entry->trigger ? "hints" : "timer", __entry->sample_us, __entry->submit_us,
              __entry->walk_us, __entry->move_us, __entry->compact_us, __entry->compact_move_us)
);

// A process with GPU memory at a policy step. a: vidmem bytes, evicted bytes,
// eligible bytes, hint, idle s (GPU samples, ~0 = busy), recent samples,
// s since last work submission, never-evict. inherited: bits of the hint
// above the state, 1 from an ancestor, 2 of another name, 4 fullscreen
// window, 8 started by Steam (rule R4)
TRACE_EVENT(vidmem_proc,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u64, vram_mb)
        __field(u64, ram_mb)
        __field(u64, eligible_mb)
        __field(u32, hint)
        __field(u32, inherited)
        __field(u32, idle_s)
        __field(u32, samples)
        __field(u32, submit_s)
        __field(u32, never)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->vram_mb = a[0] >> 20;
        __entry->ram_mb = a[1] >> 20;
        __entry->eligible_mb = a[2] >> 20;
        __entry->hint = a[3] & 0xff;
        __entry->inherited = (a[3] >> 8) & 0xf;
        __entry->idle_s = a[4];
        __entry->samples = a[5];
        __entry->submit_s = a[6];
        __entry->never = a[7];
    ),
    TP_printk("pid=%u comm=%s vram_mb=%llu ram_mb=%llu eligible_mb=%llu hint=%s inherited=%u "
              "idle_s=%u samples=%u submit_s=%u never=%u",
              __entry->pid, __entry->comm, __entry->vram_mb, __entry->ram_mb, __entry->eligible_mb,
              __print_symbolic(__entry->hint, NV_VMT_HINT), __entry->inherited, __entry->idle_s,
              __entry->samples, __entry->submit_s, __entry->never)
);

// An RM lock waited for or held long (>= the evict.sh trace-lock threshold),
// by the current thread. a: lock (0 api, 1 gpu), write, wait ns, hold ns,
// where it was taken, thread holding it when the wait began, where that one
// took it
TRACE_EVENT(rm_lock,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, lock)
        __field(u32, write)
        __field(u64, wait_us)
        __field(u64, hold_us)
        __field(void *, at)
        __field(u32, holder)
        __field(void *, holder_at)
    ),
    TP_fast_assign(
        __entry->lock = a[0];
        __entry->write = a[1];
        __entry->wait_us = a[2] / 1000;
        __entry->hold_us = a[3] / 1000;
        __entry->at = (void *)(uintptr_t)a[4];
        __entry->holder = a[5];
        __entry->holder_at = (void *)(uintptr_t)a[6];
    ),
    TP_printk("lock=%s mode=%s wait_us=%llu hold_us=%llu at=%pS holder=%u holder_at=%pS",
              __entry->lock ? "gpu" : "api", __entry->write ? "w" : "r", __entry->wait_us,
              __entry->hold_us, __entry->at, __entry->holder, __entry->holder_at)
);

// Free vidmem reported to process pid (NV2080 FB_INFO HEAP_FREE: what its
// Vulkan/DXGI budget and its GL driver's placement are based on).
// a: real free bytes, of it in the reserve block, reclaimable from others
//    (window hints) added for it, reported bytes
TRACE_EVENT(vidmem_budget,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u64, free_mb)
        __field(u64, block_free_mb)
        __field(u64, reclaim_mb)
        __field(u64, reported_mb)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->free_mb = a[0] >> 20;
        __entry->block_free_mb = a[1] >> 20;
        __entry->reclaim_mb = a[2] >> 20;
        __entry->reported_mb = a[3] >> 20;
    ),
    TP_printk("pid=%u comm=%s free_mb=%llu block_free_mb=%llu reclaim_mb=%llu reported_mb=%llu",
              __entry->pid, __entry->comm, __entry->free_mb, __entry->block_free_mb,
              __entry->reclaim_mb, __entry->reported_mb)
);

// How fragmented free vidmem is (the PMA region the user allocations come
// from), problem #16. at=tick: every few policy steps; at=evict/restore:
// after a batch of process pid (its why), with the longest free run and the
// free chunks just before it. A 2 MB chunk is free when all its 64 KB frames
// are; a run is free chunks in a row (what a contiguous or a 2 MB-page
// allocation can use); holes_mb is free memory in chunks partly in use,
// partial the number of those chunks, partial_used_mb what is in use in them
// (what moving would cost to make them whole).
// a: at(0 tick, 1 evict, 2 restore), why, total, free, free in chunks,
//    longest run, runs, runs >= 32 MB, runs >= 128 MB, partial chunks,
//    used in partial chunks, longest run before, free in chunks before,
//    scan ns (bytes unless named)
TRACE_EVENT(vidmem_frag,
    TP_PROTO(u32 pid, const char *comm, const u64 *a),
    TP_ARGS(pid, comm, a),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u32, at)
        __field(u32, why)
        __field(u64, total_mb)
        __field(u64, free_mb)
        __field(u64, chunk_mb)
        __field(u64, longest_mb)
        __field(u32, runs)
        __field(u32, runs32)
        __field(u32, runs128)
        __field(u32, partial)
        __field(u64, partial_used_mb)
        __field(u64, longest_before_mb)
        __field(u64, chunk_before_mb)
        __field(u64, scan_us)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->at = a[0];
        __entry->why = a[1];
        __entry->total_mb = a[2] >> 20;
        __entry->free_mb = a[3] >> 20;
        __entry->chunk_mb = a[4] >> 20;
        __entry->longest_mb = a[5] >> 20;
        __entry->runs = a[6];
        __entry->runs32 = a[7];
        __entry->runs128 = a[8];
        __entry->partial = a[9];
        __entry->partial_used_mb = a[10] >> 20;
        __entry->longest_before_mb = a[11] >> 20;
        __entry->chunk_before_mb = a[12] >> 20;
        __entry->scan_us = a[13] / 1000;
    ),
    TP_printk("at=%s pid=%u comm=%s why=%s total_mb=%llu free_mb=%llu chunk_mb=%llu holes_mb=%llu "
              "longest_mb=%llu runs=%u runs32=%u runs128=%u partial=%u partial_used_mb=%llu "
              "longest_before_mb=%llu chunk_before_mb=%llu scan_us=%llu",
              (__entry->at == 0) ? "tick" : ((__entry->at == 1) ? "evict" : ((__entry->at == 2) ? "restore" : "move")),
              __entry->pid, __entry->comm, __print_symbolic(__entry->why, NV_VMT_WHY),
              __entry->total_mb, __entry->free_mb, __entry->chunk_mb,
              __entry->free_mb - __entry->chunk_mb, __entry->longest_mb, __entry->runs,
              __entry->runs32, __entry->runs128, __entry->partial, __entry->partial_used_mb,
              __entry->longest_before_mb, __entry->chunk_before_mb, __entry->scan_us)
);

// Window state of a process changed in the compositor's hints (vidmem_hints).
TRACE_EVENT(vidmem_hint,
    TP_PROTO(u32 pid, const char *comm, u32 old_state, u32 new_state),
    TP_ARGS(pid, comm, old_state, new_state),
    TP_STRUCT__entry(
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u32, old_state)
        __field(u32, new_state)
    ),
    TP_fast_assign(
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->old_state = old_state;
        __entry->new_state = new_state;
    ),
    TP_printk("pid=%u comm=%s old=%s new=%s", __entry->pid, __entry->comm,
              __print_symbolic(__entry->old_state, NV_VMT_HINT),
              __print_symbolic(__entry->new_state, NV_VMT_HINT))
);

// Where memory lies in vidmem, for the map of moves (local/trace/nvtrace.py
// map). Every change of the frames of the PMA region user allocations come
// from: op=alloc / op=free with the process they are for and the frames as
// runs (start, count; 64 KB frames from the region's base); inside the move
// engine mode= and why= say which move (evict: to sysmem, restore: back,
// move: to other vidmem pages) and pid= whose memory it is. A snapshot
// (`evict.sh map`): op=snap with the region (base as a frame number, frames),
// op=have per stretch of one owner (pid 1: the driver itself or not known),
// op=snapend. op=window: a compaction step's window and, if any, the free run
// it must keep. op=pin (inside a snapshot): frames background compaction
// could not move at that moment; mode= says why (compositor: its or the X
// server's; focus: of the window in focus while that is left alone; big: an
// allocation bigger than a step moves; refused: the move engine cannot move
// it, comm= has its reason; other: no user allocation holds it, the driver's
// own).
#define NV_VMT_EXT_OP                                                        \
    { 0, "free" }, { 1, "alloc" }, { 2, "snap" }, { 3, "have" },             \
    { 4, "snapend" }, { 5, "window" }, { 6, "pin" }
#define NV_VMT_EXT_MODE { 0, "-" }, { 1, "evict" }, { 2, "restore" }, { 3, "move" },   \
    { 8, "compositor" }, { 9, "focus" }, { 10, "big" }, { 11, "refused" }, { 12, "other" }

TRACE_EVENT(vidmem_ext,
    TP_PROTO(u32 op, u32 mode, u32 why, u32 pid, const char *comm, const u32 *runs, u32 n),
    TP_ARGS(op, mode, why, pid, comm, runs, n),
    TP_STRUCT__entry(
        __field(u32, op)
        __field(u32, mode)
        __field(u32, why)
        __field(u32, pid)
        __array(char, comm, TASK_COMM_LEN)
        __field(u32, n)
        __dynamic_array(u32, runs, 2 * n)
    ),
    TP_fast_assign(
        __entry->op = op;
        __entry->mode = mode;
        __entry->why = why;
        __entry->pid = pid;
        memcpy(__entry->comm, comm, TASK_COMM_LEN);
        __entry->n = n;
        memcpy(__get_dynamic_array(runs), runs, 2 * n * sizeof(u32));
    ),
    TP_printk("op=%s mode=%s why=%s pid=%u comm=%s n=%u runs=%s",
              __print_symbolic(__entry->op, NV_VMT_EXT_OP),
              __print_symbolic(__entry->mode, NV_VMT_EXT_MODE),
              __print_symbolic(__entry->why, NV_VMT_WHY, { 255, "-" }),
              __entry->pid, __entry->comm, __entry->n,
              __print_array(__get_dynamic_array(runs), 2 * __entry->n, sizeof(u32)))
);

#endif // !defined(_TRACE_NV_VIDMEM_H) || defined(TRACE_HEADER_MULTI_READ)

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#define TRACE_INCLUDE_FILE nv-vidmem-trace
#include <trace/define_trace.h>
