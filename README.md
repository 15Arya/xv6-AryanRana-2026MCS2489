# xv6-aryan

By **Aryan Rana** (Entry No. 2026MCS2489). A set of kernel features built on top of MIT's
[xv6-riscv](https://github.com/mit-pdos/xv6-riscv) teaching operating system:
copy-on-write fork, an MLFQ scheduler, `mmap`, a system call tracer and
process monitoring tools.

## What I added

| Feature | What it does | Main code |
|---|---|---|
| Copy-on-write `fork` | Parent and child share memory; a page is copied only when one of them writes to it | `kernel/vm.c`, `kernel/kalloc.c` |
| MLFQ scheduler | Three priority levels. CPU-heavy processes sink, interactive ones stay on top, and a regular boost prevents starvation | `kernel/proc.c` |
| `mmap` / `munmap` | Map a file or zeroed memory, shared or private. Changed pages of a shared file are written back | `kernel/mmap.c` |
| `strace` | Prints every system call a command makes, with arguments and result | `kernel/syscall.c` |
| `ps`, `top` | Show state, priority level, CPU use, memory and COW copies per process | `user/ps.c`, `user/top.c` |

## Run it

On macOS:

```sh
brew install riscv64-elf-gcc qemu
make qemu
```

Quit with `Ctrl-A` then `X`. Things to try at the xv6 prompt:

```
xtest            tests for all the features above
forkbench        memory saved by copy-on-write
schedbench       wakeup delay under CPU load
strace echo hi   trace a command
top 5            live view, 5 updates
usertests -q     MIT's own test suite
```

## Results

Measured in QEMU with 3 CPUs. A tick is about 0.1 s.

**Fork of a process with 4096 pages (16 MB)**

| | Physical pages used |
|---|---|
| Copying everything (original xv6) | at least 4096 |
| Copy-on-write, right after fork | 15 |
| Copy-on-write, after the child writes 1024 pages | 1039 |

**50 wakeups of an interactive process against 12 CPU-bound processes**

| Scheduler | Total delay | Worst delay |
|---|---|---|
| Round robin (`make clean; make qemu SCHED=RR`) | 150 ticks | 3 ticks |
| MLFQ | 2 ticks | 2 ticks |

## How it works

**Copy-on-write.** `fork` maps the parent's pages into the child, makes them
read-only in both, and sets a software COW bit. A write then faults, and the
kernel copies that one page. Each physical page has a reference count, so it is
freed only when its last user is gone. If only one user is left, it gets the
page back without a copy.

**MLFQ.** The scheduler runs the highest non-empty level, and round robin
within a level. A process that uses up its quantum (1, 2 or 4 ticks) moves down
one level. Sleeping doesn't reset the quantum, so a process can't cheat by
sleeping just before the tick. Every 50 ticks everyone returns to the top.

**mmap.** Each process has 8 slots of up to 1 MB below its trapframe. Pages are
loaded when `mmap` is called: the kernel sometimes copies user memory while
holding a lock, and a page fault that reads the disk there could deadlock. The
hardware dirty bit tells `munmap` which pages to write back.

## Limits

- `munmap` removes a whole region, not part of one.
- A mapping can't make a file longer.
- Separate `mmap` calls on the same file don't share pages; a region is shared
  through `fork`.

## Credits

The base operating system is xv6 by Frans Kaashoek, Robert Morris, Russ Cox and
contributors (MIT license, see `LICENSE` and `README`). Lazy `sbrk` allocation
was already part of it. `git log` separates their commits from mine.
