// Run a command and print its system calls: strace command [args]

#include "kernel/types.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if (argc < 2) {
    fprintf(2, "usage: strace command [args]\n");
    exit(1);
  }
  strace(~0UL);
  exec(argv[1], &argv[1]);
  fprintf(2, "strace: cannot run %s\n", argv[1]);
  exit(1);
}
