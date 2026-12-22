#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "defs.h"

// Fetch the uint64 at addr from the current process.
int
fetchaddr(uint64 addr, uint64 *ip)
{
  struct proc *p = myproc();
  if (addr >= p->sz ||
      addr + sizeof(uint64) > p->sz) // both tests needed, in case of overflow
    return -1;
  if (copyin(p->pagetable, p->sz, (char *)ip, addr, sizeof(*ip)) != 0)
    return -1;
  return 0;
}

// Fetch the nul-terminated string at addr from the current process.
// Returns length of string, not including nul, or -1 for error.
int
fetchstr(uint64 addr, char *buf, int max)
{
  struct proc *p = myproc();
  if (copyinstr(p->pagetable, p->sz, buf, addr, max) < 0)
    return -1;
  return strlen(buf);
}

static uint64
argraw(int n)
{
  struct proc *p = myproc();
  switch (n) {
  case 0:
    return p->trapframe->a0;
  case 1:
    return p->trapframe->a1;
  case 2:
    return p->trapframe->a2;
  case 3:
    return p->trapframe->a3;
  case 4:
    return p->trapframe->a4;
  case 5:
    return p->trapframe->a5;
  }
  panic("argraw");
  return -1;
}

// Fetch the nth 32-bit system call argument.
void
argint(int n, int *ip)
{
  *ip = argraw(n);
}

// Retrieve an argument as a pointer.
// Doesn't check for legality, since
// copyin/copyout will do that.
void
argaddr(int n, uint64 *ip)
{
  *ip = argraw(n);
}

// Fetch the nth word-sized system call argument as a null-terminated string.
// Copies into buf, at most max.
// Returns string length if OK (not including nul), -1 if error.
int
argstr(int n, char *buf, int max)
{
  uint64 addr;
  argaddr(n, &addr);
  return fetchstr(addr, buf, max);
}

// Prototypes for the functions that handle system calls.
extern uint64 sys_fork(void);
extern uint64 sys_exit(void);
extern uint64 sys_wait(void);
extern uint64 sys_pipe(void);
extern uint64 sys_read(void);
extern uint64 sys_kill(void);
extern uint64 sys_exec(void);
extern uint64 sys_fstat(void);
extern uint64 sys_chdir(void);
extern uint64 sys_dup(void);
extern uint64 sys_getpid(void);
extern uint64 sys_sbrk(void);
extern uint64 sys_pause(void);
extern uint64 sys_uptime(void);
extern uint64 sys_open(void);
extern uint64 sys_write(void);
extern uint64 sys_mknod(void);
extern uint64 sys_unlink(void);
extern uint64 sys_link(void);
extern uint64 sys_mkdir(void);
extern uint64 sys_close(void);
extern uint64 sys_sync(void);
extern uint64 sys_mmap(void);
extern uint64 sys_munmap(void);
extern uint64 sys_strace(void);
extern uint64 sys_pstat(void);
extern uint64 sys_sysinfo(void);

// An array mapping syscall numbers from syscall.h
// to the function that handles the system call.
static uint64 (*syscalls[])(void) = {
  // clang-format off
  [SYS_fork]    = sys_fork,
  [SYS_exit]    = sys_exit,
  [SYS_wait]    = sys_wait,
  [SYS_pipe]    = sys_pipe,
  [SYS_read]    = sys_read,
  [SYS_kill]    = sys_kill,
  [SYS_exec]    = sys_exec,
  [SYS_fstat]   = sys_fstat,
  [SYS_chdir]   = sys_chdir,
  [SYS_dup]     = sys_dup,
  [SYS_getpid]  = sys_getpid,
  [SYS_sbrk]    = sys_sbrk,
  [SYS_pause]   = sys_pause,
  [SYS_uptime]  = sys_uptime,
  [SYS_open]    = sys_open,
  [SYS_write]   = sys_write,
  [SYS_mknod]   = sys_mknod,
  [SYS_unlink]  = sys_unlink,
  [SYS_link]    = sys_link,
  [SYS_mkdir]   = sys_mkdir,
  [SYS_close]   = sys_close,
  [SYS_sync]    = sys_sync,
  [SYS_mmap]    = sys_mmap,
  [SYS_munmap]  = sys_munmap,
  [SYS_strace]  = sys_strace,
  [SYS_pstat]   = sys_pstat,
  [SYS_sysinfo] = sys_sysinfo,
  // clang-format on
};

// How strace prints each call. One letter per argument:
// d = integer, p = pointer, s = string.
static struct {
  char *name;
  char *args;
} callinfo[] = {
  // clang-format off
  [SYS_fork]    = {"fork", ""},
  [SYS_exit]    = {"exit", "d"},
  [SYS_wait]    = {"wait", "p"},
  [SYS_pipe]    = {"pipe", "p"},
  [SYS_read]    = {"read", "dpd"},
  [SYS_kill]    = {"kill", "d"},
  [SYS_exec]    = {"exec", "sp"},
  [SYS_fstat]   = {"fstat", "dp"},
  [SYS_chdir]   = {"chdir", "s"},
  [SYS_dup]     = {"dup", "d"},
  [SYS_getpid]  = {"getpid", ""},
  [SYS_sbrk]    = {"sbrk", "dd"},
  [SYS_pause]   = {"pause", "d"},
  [SYS_uptime]  = {"uptime", ""},
  [SYS_open]    = {"open", "sd"},
  [SYS_write]   = {"write", "dpd"},
  [SYS_mknod]   = {"mknod", "sdd"},
  [SYS_unlink]  = {"unlink", "s"},
  [SYS_link]    = {"link", "ss"},
  [SYS_mkdir]   = {"mkdir", "s"},
  [SYS_close]   = {"close", "d"},
  [SYS_sync]    = {"sync", ""},
  [SYS_mmap]    = {"mmap", "pddddd"},
  [SYS_munmap]  = {"munmap", "p"},
  [SYS_strace]  = {"strace", "p"},
  [SYS_pstat]   = {"pstat", "pd"},
  [SYS_sysinfo] = {"sysinfo", "p"},
  // clang-format on
};

// Print "[pid name] call(args)". Runs before the call, while the
// arguments are still intact; exec() replaces the memory they are in.
static void
tracecall(struct proc *p, int num)
{
  char str[32];
  char *args = callinfo[num].args;

  printk("[%d %s] %s(", p->pid, p->name, callinfo[num].name);
  for (int i = 0; args[i]; i++) {
    uint64 a = argraw(i);
    if (i > 0)
      printk(", ");
    if (args[i] == 'd')
      printk("%d", (int)a);
    else if (args[i] == 's' && fetchstr(a, str, sizeof(str)) >= 0)
      printk("\"%s\"", str);
    else
      printk("0x%lx", a);
  }
  printk(")\n");
}

void
syscall(void)
{
  int num;
  struct proc *p = myproc();

  num = p->trapframe->a7;
  if (num > 0 && num < NELEM(syscalls) && syscalls[num]) {
    // Use num to lookup the system call function for num, call it,
    // and store its return value in p->trapframe->a0
    int trace = (p->tracemask >> num) & 1;
    if (trace)
      tracecall(p, num);
    p->trapframe->a0 = syscalls[num]();
    if (trace)
      printk("[%d %s] %s = %ld\n", p->pid, p->name, callinfo[num].name,
             (long)p->trapframe->a0);
  } else {
    printk("%d %s: unknown sys call %d\n", p->pid, p->name, num);
    p->trapframe->a0 = -1;
  }
}
