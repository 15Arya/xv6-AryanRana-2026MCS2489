// Live process view: top [updates]
#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/pstat.h"
#include "user/user.h"

#define INTERVAL 10 // ticks between updates, about a second

static char *states[] = {"unused", "used", "sleep", "ready", "run", "zombie"};
static struct pstat old[NPROC], now[NPROC];

// CPU ticks p has used since the last update.
static int
delta(struct pstat *p, int nold)
{
  for (int i = 0; i < nold; i++)
    if (old[i].pid == p->pid)
      return p->cputicks - old[i].cputicks;
  return p->cputicks;
}

int
main(int argc, char *argv[])
{
  int updates = argc > 1 ? atoi(argv[1]) : 10;
  struct sysinfo si;
  int nold = pstat(old, NPROC);
  int last = uptime();

  while (updates-- > 0) {
    pause(INTERVAL);
    int n = pstat(now, NPROC);
    if (n < 0 || sysinfo(&si) < 0)
      exit(1);
    int elapsed = si.uptime - last;
    if (elapsed < 1)
      elapsed = 1;
    last = si.uptime;

    printf("\033[2J\033[H"); // clear the screen
    printf("up %d ticks   procs %d   free memory %d of %d KB\n\n", si.uptime, n,
           (int)si.freepages * 4, (int)si.totalpages * 4);
    printf("PID\tCPU%%\tQUEUE\tSTATE\tMEM(KB)\tNAME\n");
    for (int i = 0; i < n; i++)
      printf("%d\t%d\t%d\t%s\t%d\t%s\n", now[i].pid,
             delta(&now[i], nold) * 100 / elapsed, now[i].queue,
             states[now[i].state], (int)(now[i].sz / 1024), now[i].name);
    memmove(old, now, sizeof(old));
    nold = n;
  }
  exit(0);
}
