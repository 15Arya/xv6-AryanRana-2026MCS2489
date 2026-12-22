// Data returned to user space by pstat() and sysinfo().

struct pstat {
  int pid;
  int ppid;
  int state; // enum procstate
  int queue; // MLFQ level
  uint cputicks;
  uint nsched;
  uint cowfaults;
  uint64 sz;
  char name[16];
};

struct sysinfo {
  uint64 freepages;
  uint64 totalpages;
  uint uptime;
};
