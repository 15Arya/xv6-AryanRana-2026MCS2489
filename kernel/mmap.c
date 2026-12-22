// mmap: map files or zeroed memory into a process.
//
// A process has NVMA fixed slots of MMAPMAX bytes just below its trapframe.
// Pages are filled in when mmap() is called, not on first use: copyin()
// and copyout() may run while holding locks, where a page fault that has
// to read the disk could deadlock.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "fcntl.h"
#include "proc.h"
#include "defs.h"

// First address the heap may not grow into.
uint64
usertop(struct proc *p)
{
  uint64 top = TRAPFRAME;

  for (int i = 0; i < NVMA; i++)
    if (p->vma[i].used)
      top = MMAPSLOT(i); // slots go downward, so the last one is lowest
  return top;
}

// Write the modified pages of a shared file mapping back to the file.
// Never makes the file longer.
static void
writeback(struct vma *v, pagetable_t pagetable, uint64 va)
{
  struct inode *ip = v->f->ip;
  // keep each transaction small, as filewrite() does.
  uint max = ((MAXOPBLOCKS - 1 - 1 - 2) / 2) * BSIZE;

  for (int i = 0; i < v->npages; i++) {
    pte_t *pte = walk(pagetable, va + i * PGSIZE, 0);
    if (pte == 0 || (*pte & PTE_V) == 0 || (*pte & PTE_D) == 0)
      continue;
    uint64 pa = PTE2PA(*pte);
    for (uint done = 0; done < PGSIZE;) {
      uint off = v->off + i * PGSIZE + done;
      uint n = PGSIZE - done;
      if (n > max)
        n = max;
      begin_op();
      ilock(ip);
      if (off >= ip->size)
        n = 0;
      else if (n > ip->size - off)
        n = ip->size - off;
      int r = n ? writei(ip, 0, pa + done, off, n) : 0;
      iunlock(ip);
      end_op();
      if (n == 0 || r != n)
        break;
      done += n;
    }
  }
}

// Remove region i, writing it back first if needed. May sleep.
static void
vmafree(struct proc *p, pagetable_t pagetable, int i)
{
  struct vma *v = &p->vma[i];
  uint64 va = MMAPSLOT(i);

  if (v->f && (v->flags & MAP_SHARED) && (v->prot & PROT_WRITE))
    writeback(v, pagetable, va);
  uvmunmap(pagetable, va, v->npages, 1);
  if (v->f)
    fileclose(v->f);
  memset(v, 0, sizeof(*v));
}

void
vmafreeall(struct proc *p, pagetable_t pagetable)
{
  for (int i = 0; i < NVMA; i++)
    if (p->vma[i].used)
      vmafree(p, pagetable, i);
}

// Give child np the regions of p. Shared regions use the same physical
// pages; private ones become copy-on-write.
// np->lock is held, so this must not sleep.
int
vmafork(struct proc *p, struct proc *np)
{
  int i;

  for (i = 0; i < NVMA; i++) {
    struct vma *v = &p->vma[i];
    uint64 va = MMAPSLOT(i);
    if (v->used &&
        uvmshare(p->pagetable, np->pagetable, va, va + v->npages * PGSIZE,
                 v->flags & MAP_PRIVATE) < 0)
      goto bad;
  }
  for (i = 0; i < NVMA; i++) {
    np->vma[i] = p->vma[i];
    if (np->vma[i].f)
      filedup(np->vma[i].f);
  }
  return 0;

bad:
  while (--i >= 0)
    if (p->vma[i].used)
      uvmunmap(np->pagetable, MMAPSLOT(i), p->vma[i].npages, 1);
  return -1;
}

// void *mmap(void *addr, int len, int prot, int flags, int fd, int off)
// addr must be 0: the kernel picks the address.
uint64
sys_mmap(void)
{
  struct proc *p = myproc();
  struct file *f = 0;
  uint64 addr, va, sz;
  int len, prot, flags, fd, off, i;

  argaddr(0, &addr);
  argint(1, &len);
  argint(2, &prot);
  argint(3, &flags);
  argint(4, &fd);
  argint(5, &off);

  int kind = flags & (MAP_SHARED | MAP_PRIVATE);
  if (addr != 0 || len <= 0 || len > MMAPMAX || off < 0 || off % PGSIZE != 0)
    return -1;
  if (kind != MAP_SHARED && kind != MAP_PRIVATE)
    return -1;
  if ((prot & (PROT_READ | PROT_WRITE)) == 0)
    return -1;

  if ((flags & MAP_ANONYMOUS) == 0) {
    if (fd < 0 || fd >= NOFILE || (f = p->ofile[fd]) == 0)
      return -1;
    if (f->type != FD_INODE || !f->readable)
      return -1;
    if (kind == MAP_SHARED && (prot & PROT_WRITE) && !f->writable)
      return -1;
  }

  for (i = 0; i < NVMA && p->vma[i].used; i++)
    ;
  if (i == NVMA || MMAPSLOT(i) < PGROUNDUP(p->sz))
    return -1;
  va = MMAPSLOT(i);
  sz = PGROUNDUP(len);

  // RISC-V has no write-only pages, so every region is readable.
  if (uvmalloc(p->pagetable, va, va + sz, (prot & PROT_WRITE) ? PTE_W : 0) == 0)
    return -1;

  if (f) {
    ilock(f->ip);
    for (uint64 a = 0; a < sz; a += PGSIZE) {
      // past the end of the file readi() returns 0 and the page stays zero.
      if (readi(f->ip, 0, walkaddr(p->pagetable, va + a), off + a, PGSIZE) <
          0) {
        iunlock(f->ip);
        uvmunmap(p->pagetable, va, sz / PGSIZE, 1);
        return -1;
      }
    }
    iunlock(f->ip);
    filedup(f);
  }

  struct vma *v = &p->vma[i];
  v->used = 1;
  v->npages = sz / PGSIZE;
  v->prot = prot;
  v->flags = flags;
  v->f = f;
  v->off = off;
  return va;
}

// int munmap(void *addr): removes the whole region that starts at addr.
uint64
sys_munmap(void)
{
  struct proc *p = myproc();
  uint64 addr;

  argaddr(0, &addr);
  for (int i = 0; i < NVMA; i++) {
    if (p->vma[i].used && MMAPSLOT(i) == addr) {
      vmafree(p, p->pagetable, i);
      return 0;
    }
  }
  return -1;
}
