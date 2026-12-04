CIS 345 Project: Page Access Monitoring in xv6 By Gabriel Gomez 

# Overview 

I added a pgaccess system call to xv6 that reports which pages in a range a process has accessed since the last scan. It passed every required test, and the experiment matched the expected results exactly: 2 distinct pages per interval for concentrated access and 16 for spread-out access. 

pgaccess(void *base, int npages, uint *mask) checks up to 32 pages starting at a 

page-aligned base . It sets bit i of *mask if page i's hardware accessed bit was set. After a successful scan, it clears those accessed bits and flushes the pages' cached translations, so the next call measures a new interval. 

# Implementation 

The system call lives in a new file, kernel/syspgaccess.c . It checks every argument before changing anything, so an invalid call returns -1 and leaves both the output buffer and the page-table entries untouched. 

## Files added and changed 

|File|Change|
|---|---|
|kernel/syspgaccess.c(new)|sys_pgaccess()and the helperuserpte()|
|user/pgaccesstest.c(new)|Required tests and the experiment|
|kernel/syscall.h|#define SYS_pgaccess 26|
|kernel/syscall.c|extern uint64 sys_pgaccess(void);and the[SYS_pgaccess]table<br>entry|
|user/user.h|int pgaccess(void*, int, uint*);|
|user/usys.pl|entry("pgaccess");to generate the user stub|
|Makefile|$K/syspgaccess.oinOBJS,$U/_pgaccesstestin<br>UPROGS|



Page 1 of 6 

## How sys_pgaccess works 

1. **Read the arguments** with argaddr() and argint() . 

2. **Check the range.** The count must be 1 to 32 and base must be page-aligned. The end address base + npages × PGSIZE must not wrap around and must be at most p>sz , the process's memory size. 

3. **Check every scanned page.** userpte() looks up each page with walk() . The entry must exist and have PTE_V (present) and PTE_U (user-accessible) set. It also rejects addresses at or above MAXVA , where walk() would panic. 

4. **Check all 4 bytes of the output buffer.** The buffer must not wrap, must be inside p>sz , and must not overlap the scanned range. Its page must have PTE_V , PTE_U and 

PTE_W (writable). If the 4 bytes cross a page boundary, the second page is checked too. 

5. **Build the mask** by reading PTE_A from each page's entry. The mask is a uint and each bit is set with 1U << i , so bit 31 works. 

6. **Copy the mask out** with copyout() . If that fails, the call returns -1 before any entry is changed. 

7. **Clear the accessed bits and flush the TLB.** For each page, *pte &= ~PTE_A clears only the accessed bit and keeps the physical address and every other flag. Then sfence.vma with the page's address invalidates that page's cached translation. 

The page-table entries are only changed in step 7, after every check and the copy-out have succeeded. That's what makes a failed call harmless: in the retry test, page 3's accessed bit is still set afterward, so the retry reports 0x08. 

## Why both clearing and flushing are needed 

**Clearing PTE_A** resets the measurement. The hardware only ever sets the bit; nothing turns it off unless the kernel does. 

**Flushing the TLB** makes sure the hardware sees the cleared bit. The CPU caches translations in the TLB. A page whose translation is still cached can be accessed without the page table being walked, so the accessed bit would never be set again and the next scan would report 0 for a page that was used. 

# Required tests 

All 12 checks in pgaccesstest passed ("ALL TESTS PASSED (0 failures)"), and xv6 kept running after every invalid call. 

The program grows the heap to a page boundary with sbrk and takes a 32-page region, at 0x5000 in this run. It writes to every page once so all of them are present. The result mask is a separate global variable, 

Page 2 of 6 

outside the scanned region. Each independent test starts with a clearing call, and the measured accesses go through a volatile pointer so the compiler can't skip them. 

|Test|Expected|Actual|Result|
|---|---|---|---|
|8 pages: read page 0, write pages 3 and 7|0x89|0x89|Pass|
|Rescan the same 8 pages without touching them|0x00|0x0|Pass|
|Touch page 3 again and rescan|0x08|0x8|Pass|
|32 pages: touch only page 31|0x80000000|0x80000000|Pass|
|Unaligned base (base + 1)|-1|-1|Pass|
|Count of 0|-1|-1|Pass|
|Count of 33|-1|-1|Pass|
||-1|-1|Pass|
|Output pointer past the end of the process's memory||||
|Output pointer inside the scanned range|-1|-1|Pass|
|Output pointer to read-only code (main)|-1|-1|Pass|
|Touch page 3, then call with a bad output pointer|-1|-1|Pass|
|Retry with a valid pointer|0x08|0x8|Pass|



What the main sequence shows: 

**0x89** = binary 1000 1001: bits 0, 3 and 7. Both reads, page 0, and writes, pages 3 and 7, set the accessed bit. 

**0x00** right after: the first successful call cleared the bits and flushed the TLB, and nothing touched the pages in between. 

**0x08** after touching page 3: the bit can be set again, which shows the TLB flush worked. 

**0x80000000** : bit 31 is reported correctly because the mask is unsigned. 

**The retry still reports 0x08** because the failed call returned before clearing anything. 

Page 3 of 6 

# Experiment 

With the same 16 writes per interval, concentrated access touched 2 distinct pages in every interval and spread-out access touched 16. All 10 intervals of each workload gave the same count. 

**Method:** both workloads use the first 16 pages of the region. Each workload starts with a clearing call and then runs 10 intervals. After each interval, pgaccess scans the 16 pages and the program counts the set bits in the mask. 

**Concentrated:** 16 byte writes per interval, alternating between pages 0 and 1. **Spread-out:** 16 byte writes per interval, one to each of the 16 pages. 

## Raw measurements 

|Interval|Concentrated mask|Concentrated pages|Spread-out mask|Spread-out pages|
|---|---|---|---|---|
|1|0x3|2|0xFFFF|16|
|2|0x3|2|0xFFFF|16|
|3|0x3|2|0xFFFF|16|
|4|0x3|2|0xFFFF|16|
|5|0x3|2|0xFFFF|16|
|6|0x3|2|0xFFFF|16|
|7|0x3|2|0xFFFF|16|
|8|0x3|2|0xFFFF|16|
|9|0x3|2|0xFFFF|16|
|Interval|Concentrated mask|Concentrated pages|Spread-out mask|Spread-out pages|
|10|0x3|2|0xFFFF|16|



0x3 is binary 11, pages 0 and 1, and 0xFFFF has all 16 low bits set, pages 0 through 15. The flat lines in the graph come from each scan clearing the bits: every interval is measured on its own, with nothing carried over from the one before. 

Page 4 of 6 

## Graph 



<!-- Start of picture text -->
Distinct pages accessed per interval (16-page region, 16 writes per interval)<br>16<br>14<br>12<br>10<br>Spread-out access (each of 16 pages once)<br>8 Concentrated access (alternating pages 0 and 1)<br>6<br>Distinct pages a c e s ed<br>4<br>2<br>0<br>1 2 3 4 5 9 7 8 6 10<br>Measurement interval<br><!-- End of picture text -->

# Interpretation 

## Why the same number of writes touches different numbers of pages 

The accessed bit records whether a page was used during an interval, not how many times. The first write to a page sets its bit, and every later write to that page in the same interval changes nothing. 

**Concentrated access** spends all 16 writes on 2 pages, 8 writes each. Only 2 bits get set, so its working set is 2 pages. 

**Spread-out access** spends 1 write on each of 16 pages, so 16 bits get set and its working set is 16 pages. 

The working set depends on how a program's accesses are spread across pages, and not on how many accesses it makes. A program with good locality only needs a few pages in memory to run well while a program with poor locality needs many. 

## How an OS could use this when choosing a page to evict 

When memory is full, the OS has to evict a page, and the best choice is one that won't be needed soon. Exact LRU would need a timestamp on every memory access, which is far too expensive. The accessed bit gives the OS a cheap approximation: 

Page 5 of 6 

**Pages with the bit set** were used in the last interval, so they're likely part of the working set and worth keeping. 

**Pages with the bit clear** haven't been used recently and are the best candidates to evict. 

This is how the clock algorithm works. The OS sweeps through pages in a circle. If a page's accessed bit is set, the OS clears it and moves on, giving the page a second chance. If the bit is already clear, the page hasn't been used since the last sweep, so the OS evicts it. Scanning repeatedly, the way pgaccess does, also lets the OS estimate each process's working set size. A process like the spread out workload needs more frames to avoid page faults than one like the concentrated workload. 

# Conclusion 

## What I learned 

How to find a virtual page's entry with a page-table walk, and how to change one flag with a bit mask while keeping the physical address and the other flags. 

Why the TLB has to be flushed after changing a page-table entry: the hardware can keep using a stale cached translation. 

How to validate user pointers in a system call, so that bad input returns an error instead of crashing the kernel. 

That a program's working set depends on its locality, and how the accessed bit lets an OS approximate LRU, as the clock algorithm does . 

Page 6 of 6 

