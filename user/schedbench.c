// Measure how quickly an interactive process gets the CPU while
// CPU-bound processes compete for it. Compare with a SCHED=RR build.

#include "kernel/types.h"
#include "user/user.h"

#define HOGS   12
#define ROUNDS 50

int
main(void)
{
  int pid[HOGS];

  for (int i = 0; i < HOGS; i++) {
    if ((pid[i] = fork()) == 0)
      for (;;)
        ;
  }
  pause(10); // let the hogs sink to the bottom level

  // Each round should take 1 tick; the rest is time spent waiting
  // for a CPU after waking up.
  int worst = 0, start = uptime();
  for (int i = 0; i < ROUNDS; i++) {
    int t = uptime();
    pause(1);
    t = uptime() - t - 1;
    if (t > worst)
      worst = t;
  }
  int total = uptime() - start - ROUNDS;

  for (int i = 0; i < HOGS; i++)
    kill(pid[i]);
  while (wait(0) >= 0)
    ;
  printf("%d wakeups against %d CPU hogs\n", ROUNDS, HOGS);
  printf("total delay %d ticks, worst delay %d ticks\n", total, worst);
  exit(0);
}
