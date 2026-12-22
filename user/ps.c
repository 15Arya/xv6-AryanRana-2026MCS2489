// List processes.
#include "kernel/types.h"
#include "kernel/param.h"
#include "kernel/pstat.h"
#include "user/user.h"

static char *states[] = {"unused", "used", "sleep", "ready", "run", "zombie"};
static struct pstat ps[NPROC];

int
main(void)
{
  int n = pstat(ps, NPROC);

  if (n < 0) {
    fprintf(2, "ps: pstat failed\n");
    exit(1);
  }
  printf("PID\tPPID\tSTATE\tQUEUE\tTICKS\tMEM(KB)\tCOW\tNAME\n");
  for (int i = 0; i < n; i++)
    printf("%d\t%d\t%s\t%d\t%d\t%d\t%d\t%s\n", ps[i].pid, ps[i].ppid,
           states[ps[i].state], ps[i].queue, ps[i].cputicks,
           (int)(ps[i].sz / 1024), ps[i].cowfaults, ps[i].name);
  exit(0);
}
