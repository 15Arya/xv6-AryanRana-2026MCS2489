// Tests for the features added to xv6: COW fork, mmap, MLFQ, pstat.

#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/fcntl.h"
#include "kernel/stat.h"
#include "kernel/pstat.h"
#include "user/user.h"

#define PG 4096
#define RW (PROT_READ | PROT_WRITE)
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      printf("FAILED: line %d: %s\n", __LINE__, #x);                           \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)

static int
freepages(void)
{
  struct sysinfo si;
  CHECK(sysinfo(&si) == 0);
  return si.freepages;
}

static void
waitok(void)
{
  int st;
  CHECK(wait(&st) >= 0);
  CHECK(st == 0);
}

// parent and child must not see each other's writes.
static void
cowisolation(void)
{
  char *m = sbrk(8 * PG);
  CHECK(m != SBRK_ERROR);
  memset(m, 'p', 8 * PG);
  if (fork() == 0) {
    for (int i = 0; i < 8 * PG; i++)
      CHECK(m[i] == 'p');
    memset(m, 'c', 8 * PG);
    if (fork() == 0) { // a second level of sharing
      CHECK(m[0] == 'c');
      m[0] = 'g';
      exit(0);
    }
    waitok();
    CHECK(m[0] == 'c');
    exit(0);
  }
  m[PG] = 'P';
  waitok();
  CHECK(m[0] == 'p' && m[PG] == 'P' && m[8 * PG - 1] == 'p');
}

// a process using over half of memory can only fork with COW.
static void
cowbig(void)
{
  int n = freepages() / 3 * 2;
  char *m = sbrk(n * PG);
  CHECK(m != SBRK_ERROR);
  for (int i = 0; i < n; i++)
    m[i * PG] = i;
  int pid = fork();
  CHECK(pid >= 0);
  if (pid == 0) {
    for (int i = 0; i < n; i++)
      CHECK(m[i * PG] == (char)i);
    exit(0);
  }
  waitok();
}

// the kernel must also copy before writing to a COW page.
static void
cowkernelwrite(void)
{
  int fds[2];
  char *m = sbrk(PG);
  CHECK(m != SBRK_ERROR && pipe(fds) == 0);
  m[0] = 'a';
  if (fork() == 0) {
    CHECK(write(fds[1], "z", 1) == 1);
    CHECK(read(fds[0], m, 1) == 1);
    CHECK(m[0] == 'z');
    exit(0);
  }
  waitok();
  CHECK(m[0] == 'a');
}

static void
makefile(char *name, int size)
{
  char buf[512];
  int fd = open(name, O_CREATE | O_RDWR | O_TRUNC);
  CHECK(fd >= 0);
  memset(buf, 'f', sizeof(buf));
  for (int n; size > 0; size -= n) {
    n = size < sizeof(buf) ? size : sizeof(buf);
    CHECK(write(fd, buf, n) == n);
  }
  close(fd);
}

static char
byteat(char *name, int off)
{
  char c = 0;
  int fd = open(name, O_RDONLY);
  CHECK(fd >= 0);
  for (int i = 0; i <= off; i++)
    CHECK(read(fd, &c, 1) == 1);
  close(fd);
  return c;
}

static void
mmapfile(void)
{
  struct stat st;
  makefile("mm", PG + 100);

  // private: readable, zero past the end, never written back.
  int fd = open("mm", O_RDONLY);
  char *m = mmap(0, 2 * PG, RW, MAP_PRIVATE, fd, 0);
  CHECK(m != MAP_FAILED);
  CHECK(mmap(0, PG, RW, MAP_SHARED, fd, 0) == MAP_FAILED); // read-only file
  close(fd); // the mapping keeps the file open
  CHECK(m[0] == 'f' && m[PG + 99] == 'f' && m[PG + 100] == 0);
  m[0] = 'X';
  CHECK(munmap(m) == 0);
  CHECK(byteat("mm", 0) == 'f');

  // shared: written back, both user writes and writes by the kernel.
  fd = open("mm", O_RDWR);
  m = mmap(0, 2 * PG, RW, MAP_SHARED, fd, 0);
  CHECK(m != MAP_FAILED);
  m[5] = 'Y';
  m[PG + 100] = 'Z'; // past the end of the file, must be dropped
  CHECK(munmap(m) == 0);
  CHECK(byteat("mm", 5) == 'Y');
  CHECK(stat("mm", &st) == 0 && st.size == PG + 100);

  m = mmap(0, PG, RW, MAP_SHARED, fd, PG); // second page only
  CHECK(m != MAP_FAILED);
  int fds[2];
  CHECK(pipe(fds) == 0 && write(fds[1], "K", 1) == 1);
  CHECK(read(fds[0], m, 1) == 1);
  CHECK(munmap(m) == 0);
  CHECK(byteat("mm", PG) == 'K');

  // exit without munmap also writes back.
  if (fork() == 0) {
    m = mmap(0, PG, RW, MAP_SHARED, fd, 0);
    CHECK(m != MAP_FAILED);
    m[7] = 'E';
    exit(0);
  }
  waitok();
  CHECK(byteat("mm", 7) == 'E');
  close(fd);
  unlink("mm");
}

static void
mmapfork(void)
{
  char *s = mmap(0, PG, RW, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  char *p = mmap(0, PG, RW, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  CHECK(s != MAP_FAILED && p != MAP_FAILED);
  CHECK(s[0] == 0 && p[0] == 0);
  if (fork() == 0) {
    s[0] = 'c';
    p[0] = 'c';
    exit(0);
  }
  waitok();
  CHECK(s[0] == 'c'); // shared memory is visible to the parent
  CHECK(p[0] == 0);   // private memory is not
  CHECK(munmap(s) == 0 && munmap(p) == 0 && munmap(p) == -1);
}

static void
mmapbad(void)
{
  int anon = MAP_PRIVATE | MAP_ANONYMOUS;
  CHECK(mmap(0, 0, RW, anon, -1, 0) == MAP_FAILED);
  CHECK(mmap(0, 2 * 1024 * 1024, RW, anon, -1, 0) == MAP_FAILED);
  CHECK(mmap(0, PG, RW, MAP_ANONYMOUS, -1, 0) == MAP_FAILED);
  CHECK(mmap(0, PG, RW, MAP_PRIVATE, 99, 0) == MAP_FAILED);
  CHECK(mmap((void *)PG, PG, RW, anon, -1, 0) == MAP_FAILED);

  for (int i = 0; i < NVMA; i++)
    CHECK(mmap(0, PG, RW, anon, -1, 0) != MAP_FAILED);
  CHECK(mmap(0, PG, RW, anon, -1, 0) == MAP_FAILED); // no slots left

  // a child inherits all the regions, so it has no free slot either.
  if (fork() == 0) {
    CHECK(mmap(0, PG, RW, anon, -1, 0) == MAP_FAILED);
    exit(0);
  }
  waitok();
}

// writing to a read-only mapping kills the process.
static void
mmapreadonly(void)
{
  int st;
  if (fork() == 0) {
    char *m = mmap(0, PG, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(m != MAP_FAILED && m[0] == 0);
    m[0] = 1; // should not survive this
    exit(0);
  }
  wait(&st);
  CHECK(st == -1);
}

// a CPU-bound process sinks to the bottom level, a sleeping one doesn't.
static void
mlfq(void)
{
  static struct pstat ps[NPROC];
  int hog = fork();
  if (hog == 0)
    for (;;)
      ;
  int low = 0;
  for (int i = 0; i < 40 && !low; i++) {
    pause(1);
    int n = pstat(ps, NPROC);
    for (int j = 0; j < n; j++)
      if (ps[j].pid == hog && ps[j].queue == NQUEUE - 1)
        low = 1;
  }
  kill(hog);
  wait(0);
  CHECK(low);
}

static void
badpointers(void)
{
  CHECK(sysinfo((struct sysinfo *)0xffffffffffUL) == -1);
  CHECK(pstat((struct pstat *)0xffffffffffUL, 5) == -1);
}

static struct {
  char *name;
  void (*fn)(void);
} tests[] = {
  {"cowisolation", cowisolation},
  {"cowbig", cowbig},
  {"cowkernelwrite", cowkernelwrite},
  {"mmapfile", mmapfile},
  {"mmapfork", mmapfork},
  {"mmapbad", mmapbad},
  {"mmapreadonly", mmapreadonly},
  {"mlfq", mlfq},
  {"badpointers", badpointers},
};

int
main(void)
{
  int failed = 0;

  for (int i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
    int st, before = freepages();
    printf("%s: ", tests[i].name);
    if (fork() == 0) {
      tests[i].fn();
      exit(0);
    }
    wait(&st);
    int leaked = before - freepages();
    if (st == 0 && leaked == 0) {
      printf("OK\n");
    } else {
      printf("FAILED (status %d, %d pages leaked)\n", st, leaked);
      failed++;
    }
  }
  printf(failed ? "xtest: SOME TESTS FAILED\n" : "xtest: ALL TESTS PASSED\n");
  exit(failed != 0);
}
