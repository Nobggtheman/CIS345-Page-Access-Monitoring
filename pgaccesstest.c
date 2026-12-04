// user/pgaccesstest.c
// Tests and experiment for the pgaccess() system call.

#include "kernel/types.h"
#include "user/user.h"

#define PGSIZE 4096
#define NREG   32            // pages in the test region

static uint maskbuf;         // result mask, kept outside the heap region
int main(int, char **);      // used as a read-only (code) address in a test
static int failures = 0;
static char *base;           // page-aligned heap region of NREG pages

static void
check(char *name, int ok)
{
  printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
  if(!ok) failures++;
}

// Clearing call: resets the accessed bits for a range.
static void
clearbits(int npages)
{
  pgaccess(base, npages, &maskbuf);
}

static int
popcount(uint x)
{
  int n = 0;
  while(x){ n += x & 1; x >>= 1; }
  return n;
}

static void
setup(void)
{
  // Grow the heap to the next page boundary, then take NREG whole pages.
  char *cur = sbrk(0);
  uint64 pad = (PGSIZE - ((uint64)cur % PGSIZE)) % PGSIZE;
  if(pad) sbrk(pad);
  base = sbrk(NREG * PGSIZE);
  if(base == (char *)-1){
    printf("sbrk failed\n");
    exit(1);
  }
  // Touch every page once so all of them are present.
  for(int i = 0; i < NREG; i++)
    base[i * PGSIZE] = 0;
  printf("region at 0x%lx, %d pages\n", (uint64)base, NREG);
}

static void
tests(void)
{
  volatile char *b = base;
  char tmp;

  printf("\n=== Required tests ===\n");

  // 1. Read page 0, write pages 3 and 7 -> 0x89
  clearbits(8);
  tmp = b[0 * PGSIZE];
  b[3 * PGSIZE] = 1;
  b[7 * PGSIZE] = 1;
  (void)tmp;
  int r = pgaccess(base, 8, &maskbuf);
  printf("8 pages, touched 0,3,7: mask = 0x%x\n", maskbuf);
  check("mask is 0x89", r == 0 && maskbuf == 0x89);

  // 2. Scan again without touching -> 0x00
  r = pgaccess(base, 8, &maskbuf);
  printf("rescan, no touches:     mask = 0x%x\n", maskbuf);
  check("mask is 0x00 (bits were cleared)", r == 0 && maskbuf == 0x00);

  // 3. Touch page 3 again -> 0x08
  b[3 * PGSIZE] = 2;
  r = pgaccess(base, 8, &maskbuf);
  printf("touched page 3 again:   mask = 0x%x\n", maskbuf);
  check("mask is 0x08", r == 0 && maskbuf == 0x08);

  // 4. 32 pages, touch only page 31 -> 0x80000000
  clearbits(32);
  b[31 * PGSIZE] = 1;
  r = pgaccess(base, 32, &maskbuf);
  printf("32 pages, touched 31:   mask = 0x%x\n", maskbuf);
  check("mask is 0x80000000", r == 0 && maskbuf == 0x80000000);

  // 5. Invalid arguments -> -1 each, xv6 keeps running
  printf("\n--- invalid arguments ---\n");
  check("unaligned base returns -1", pgaccess(base + 1, 8, &maskbuf) == -1);
  check("count 0 returns -1",        pgaccess(base, 0, &maskbuf) == -1);
  check("count 33 returns -1",       pgaccess(base, 33, &maskbuf) == -1);
  check("output pointer past end of memory returns -1",
        pgaccess(base, 8, (uint *)0x3fffff000L) == -1);
  check("output pointer inside scanned range returns -1",
        pgaccess(base, 8, (uint *)base) == -1);
  check("output pointer to read-only code returns -1",
        pgaccess(base, 8, (uint *)main) == -1);

  // 6. Touch page 3, fail with a bad pointer, retry -> still 0x08
  printf("\n--- failed call, then retry ---\n");
  clearbits(8);
  b[3 * PGSIZE] = 3;
  r = pgaccess(base, 8, (uint *)0x3fffff000L);
  printf("bad output pointer: returned %d\n", r);
  check("failed call returns -1", r == -1);
  r = pgaccess(base, 8, &maskbuf);
  printf("retry: returned %d, mask = 0x%x\n", r, maskbuf);
  check("retry reports 0x08 (failed call cleared nothing)",
        r == 0 && maskbuf == 0x08);
}

// 16-page region, 10 intervals per workload, 16 byte writes per interval.
static void
experiment(void)
{
  volatile char *b = base;

  printf("\n=== Experiment: distinct pages per interval (16-page region) ===\n");
  printf("workload,interval,mask,distinct_pages\n");

  clearbits(16);
  for(int iv = 1; iv <= 10; iv++){
    for(int w = 0; w < 16; w++)
      b[(w % 2) * PGSIZE + w] = w;          // alternate pages 0 and 1
    pgaccess(base, 16, &maskbuf);
    printf("concentrated,%d,0x%x,%d\n", iv, maskbuf, popcount(maskbuf));
  }

  clearbits(16);
  for(int iv = 1; iv <= 10; iv++){
    for(int w = 0; w < 16; w++)
      b[w * PGSIZE + w] = w;                // each page once
    pgaccess(base, 16, &maskbuf);
    printf("spread,%d,0x%x,%d\n", iv, maskbuf, popcount(maskbuf));
  }
}

int
main(int argc, char *argv[])
{
  setup();
  tests();
  experiment();
  printf("\n%s (%d failure%s)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED",
         failures, failures == 1 ? "" : "s");
  exit(0);
}
