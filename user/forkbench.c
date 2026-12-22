// Show what copy-on-write saves: fork a process with a lot of memory
// and count the physical pages the child really uses.

#include "kernel/types.h"
#include "kernel/pstat.h"
#include "user/user.h"

#define PAGES 4096 // 16 MB
#define FORKS 100

static int
freepages(void)
{
  struct sysinfo si;
  sysinfo(&si);
  return si.freepages;
}

int
main(void)
{
  int up[2], down[2];
  char c;
  char *mem = sbrk(PAGES * 4096);

  if (mem == SBRK_ERROR || pipe(up) < 0 || pipe(down) < 0) {
    fprintf(2, "forkbench: setup failed\n");
    exit(1);
  }
  for (int i = 0; i < PAGES; i++)
    mem[i * 4096] = 1;

  int before = freepages();
  if (fork() == 0) {
    write(up[1], "x", 1);
    read(down[0], &c, 1);
    for (int i = 0; i < PAGES / 4; i++)
      mem[i * 4096] = 2;
    write(up[1], "x", 1);
    read(down[0], &c, 1);
    exit(0);
  }
  read(up[0], &c, 1);
  printf("parent has %d pages\n", PAGES);
  printf("pages used by fork:                %d\n", before - freepages());
  write(down[1], "x", 1);
  read(up[0], &c, 1);
  printf("after child writes %d of them:   %d\n", PAGES / 4,
         before - freepages());
  write(down[1], "x", 1);
  wait(0);

  int start = uptime();
  for (int i = 0; i < FORKS; i++) {
    if (fork() == 0)
      exit(0);
    wait(0);
  }
  printf("%d forks of this process:         %d ticks\n", FORKS,
         uptime() - start);
  exit(0);
}
