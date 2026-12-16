// ramfrag: leaves system RAM free but in pieces, as a long session does
// (problem #18): takes all but --leave-mb of the available memory in 4 KB
// pages, then gives every second page back. Half of what it took is free
// again, and no 2 MB block is. With --lock the pages it keeps are locked, and
// with /proc/sys/vm/compact_unevictable_allowed at 0 the kernel cannot
// compact around them: 2 MB allocations then fail after trying. Holds until
// SIGINT or SIGTERM. With --whole it keeps every page: RAM simply nearly
// full, so that a new allocation needs reclaim (with swap: pages swapped out).
//   ramfrag [--leave-mb MB=768] [--lock] [--whole]
// Prints "RAMFRAG took=MB kept=MB" when ready.
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static volatile sig_atomic_t stop;
static void on_signal(int sig) { (void)sig; stop = 1; }

static long mem_available_mb(void)
{
    FILE *f = fopen("/proc/meminfo", "r");
    char line[256];
    long kb = -1;

    if (f == NULL)
        return -1;
    while (fgets(line, sizeof(line), f) != NULL)
        if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1)
            break;
    fclose(f);
    return kb < 0 ? -1 : kb / 1024;
}

int main(int argc, char **argv)
{
    long leave = 768, avail, mb;
    int lock = 0, whole = 0;
    size_t page = (size_t)sysconf(_SC_PAGESIZE), len, off;
    char *p;

    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--leave-mb") && i + 1 < argc)
            leave = atol(argv[++i]);
        else if (!strcmp(argv[i], "--lock"))
            lock = 1;
        else if (!strcmp(argv[i], "--whole"))
            whole = 1;
        else
        {
            fprintf(stderr, "usage: ramfrag [--leave-mb MB] [--lock] [--whole]\n");
            return 2;
        }
    }
    avail = mem_available_mb();
    mb = avail - leave;
    if (mb < 256)
    {
        printf("FATAL only %ld MB available\n", avail);
        return 1;
    }
    len = (size_t)mb << 20;
    p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED)
    {
        perror("FATAL mmap");
        return 1;
    }
    madvise(p, len, MADV_NOHUGEPAGE);
    // Data a swap on zram squeezes about 3:1, as the host's (26 GB in 8 GB):
    // a quarter of each page random, the rest zero. Random pages would gain
    // nothing there (zram keeps what it swaps in RAM).
    {
        unsigned long long x = 0x9e3779b97f4a7c15ULL;

        for (off = 0; off < len; off += page)
        {
            unsigned long long *q = (unsigned long long *)(p + off);

            for (size_t i = 0; i < page / sizeof(*q) / 4; i++)
            {
                x ^= x << 13; x ^= x >> 7; x ^= x << 17;
                q[i] = x;
            }
        }
    }
    // Every second page back: the kept ones hold every 2 MB block.
    if (!whole)
        for (off = page; off < len; off += 2 * page)
            madvise(p + off, page, MADV_DONTNEED);
    if (lock)
        for (off = 0; off < len; off += 2 * page)
            if (mlock(p + off, page) != 0)
            {
                perror("FATAL mlock");
                return 1;
            }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    printf("RAMFRAG took=%ld kept=%ld lock=%d\n", mb, whole ? mb : mb / 2, lock);
    fflush(stdout);
    while (!stop)
        pause();
    return 0;
}
