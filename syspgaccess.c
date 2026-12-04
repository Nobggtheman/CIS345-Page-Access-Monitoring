// kernel/syspgaccess.c
// pgaccess(void *base, int npages, uint *mask)
// Reports which of npages consecutive pages starting at base were accessed
// since the last scan, using the hardware accessed bit (PTE_A) in each
// RISC-V page-table entry. On success it clears those bits and flushes the
// pages' cached translations (TLB) so the next call measures a new interval.

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"

#ifndef PTE_A
#define PTE_A (1L << 6)   // RISC-V Sv39 accessed bit, set by hardware
#endif

// Return the PTE for user page va if it is present (V) and user-accessible (U)
// and, when needw is set, writable (W). Otherwise return 0.
static pte_t *
userpte(pagetable_t pagetable, uint64 va, int needw)
{
  if(va >= MAXVA)                 // walk() panics on va >= MAXVA
    return 0;
  pte_t *pte = walk(pagetable, va, 0);
  if(pte == 0)
    return 0;
  if((*pte & PTE_V) == 0 || (*pte & PTE_U) == 0)
    return 0;
  if(needw && (*pte & PTE_W) == 0)
    return 0;
  return pte;
}

uint64
sys_pgaccess(void)
{
  uint64 base, maskaddr;
  int npages;
  struct proc *p = myproc();

  argaddr(0, &base);
  argint(1, &npages);
  argaddr(2, &maskaddr);

  // 1. Page count 1..32, page-aligned base.
  if(npages < 1 || npages > 32)
    return -1;
  if(base % PGSIZE != 0)
    return -1;

  // 2. Range must not wrap around and must lie inside the process's memory.
  uint64 len = (uint64)npages * PGSIZE;
  uint64 end = base + len;
  if(end < base || end > p->sz)
    return -1;

  // 3. Every scanned page must be present and user-accessible.
  for(int i = 0; i < npages; i++)
    if(userpte(p->pagetable, base + (uint64)i * PGSIZE, 0) == 0)
      return -1;

  // 4. Validate all 4 bytes of the output buffer BEFORE touching any PTE:
  //    no wrap, inside the process, outside the scanned range,
  //    and writable + user on both pages if it crosses a page boundary.
  uint64 mlast = maskaddr + sizeof(uint) - 1;
  if(mlast < maskaddr || mlast >= p->sz)
    return -1;
  if(maskaddr < end && mlast >= base)       // overlaps [base, end)
    return -1;
  if(userpte(p->pagetable, PGROUNDDOWN(maskaddr), 1) == 0)
    return -1;
  if(PGROUNDDOWN(mlast) != PGROUNDDOWN(maskaddr) &&
     userpte(p->pagetable, PGROUNDDOWN(mlast), 1) == 0)
    return -1;

  // 5. Build the mask from the accessed bits (nothing changed yet).
  uint mask = 0;
  for(int i = 0; i < npages; i++){
    pte_t *pte = walk(p->pagetable, base + (uint64)i * PGSIZE, 0);
    if(*pte & PTE_A)
      mask |= (1U << i);                   // unsigned, so bit 31 works
  }

  // 6. Write the result to user space. If that fails, PTEs are untouched.
  if(copyout(p->pagetable, p->sz, maskaddr, (char *)&mask, sizeof(mask)) < 0)
    return -1;

  // 7. Success: clear only the accessed bit (address and other flags kept),
  //    then invalidate each page's cached translation so the next access
  //    walks the page table again and the hardware sets PTE_A again.
  for(int i = 0; i < npages; i++){
    uint64 va = base + (uint64)i * PGSIZE;
    pte_t *pte = walk(p->pagetable, va, 0);
    *pte &= ~PTE_A;
    asm volatile("sfence.vma %0, zero" : : "r" (va) : "memory");
  }
  return 0;
}
