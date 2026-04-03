// src/main.c
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "trace.h"
#include "atm.h"
#include "bank.h"
#include "errors.h"

int main(int argc, char *argv[]) {
  if (argc != 2) {
    printf("usage: %s trace_file\n", argv[0]);
    exit(1);
  }

  if (trace_open(argv[1]) == -1) {
    printf("%s: could not open file %s\n", argv[0], argv[1]);
    exit(1);
  }

  int n_atm = trace_atm_count();
  int n_acct = trace_account_count();
  trace_close();

  int out_to_atm[n_atm];
  int in_to_bank[n_atm];

  for (int k = 0; k < n_atm; ++k) {
    int p_to_atm[2];
    int p_to_bank[2];
    if (pipe(p_to_atm) == -1 || pipe(p_to_bank) == -1) {
      perror("pipe");
      exit(1);
    }
    out_to_atm[k] = p_to_atm[1];
    in_to_bank[k] = p_to_bank[0];

    pid_t pid = fork();
    if (pid < 0) {
      perror("fork");
      exit(1);
    }
    if (pid == 0) {
      close(p_to_atm[1]);
      close(p_to_bank[0]);
      int rv = atm_run(argv[1], p_to_bank[1], p_to_atm[0], k);
      if (rv != SUCCESS) error_print();
      close(p_to_bank[1]);
      close(p_to_atm[0]);
      _exit(0);
    } else {
      close(p_to_atm[0]);
      close(p_to_bank[1]);
    }
  }

  pid_t bpid = fork();
  if (bpid < 0) {
    perror("fork");
    exit(1);
  }
  if (bpid == 0) {
    bank_open(n_atm, n_acct);
    int rc = run_bank(in_to_bank, out_to_atm);
    if (rc != SUCCESS) error_print();
    bank_dump();
    bank_close();
    _exit(0);
  }

  for (int i = 0; i <= n_atm; ++i) wait(NULL);
  return 0;
}
