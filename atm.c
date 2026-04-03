
#include "atm.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "command.h"
#include "errors.h"
#include "trace.h"

static int w_all(int fd, void *data, int n) {
  char *p = (char *)data;
  int left = n;
  while (left > 0) {
    int r = write(fd, p, left);
    if (r >= 0) { p += r; left -= r; }
    else { error_msg(ERR_PIPE_WRITE_ERR, "could not write message to bank"); return ERR_PIPE_WRITE_ERR; }
  }
  return SUCCESS;
}

static int r_all(int fd, void *data, int n) {
  char *p = (char *)data;
  int left = n;
  while (left > 0) {
    int r = read(fd, p, left);
    if (r >= 0) { p += r; left -= r; }
    else { error_msg(ERR_PIPE_READ_ERR, "could not read message from bank"); return ERR_PIPE_READ_ERR; }
  }
  return SUCCESS;
}

int atm(int bank_out_fd, int atm_in_fd, int atm_id, Command *cmd) {
  byte c;
  int i, f, t, a;
  Command rep;
  cmd_unpack(cmd, &c, &i, &f, &t, &a);
  if (i != atm_id) return ERR_UNKNOWN_ATM;

  switch (c) {
    case CONNECT:
    case EXIT:
    case DEPOSIT:
    case WITHDRAW:
    case TRANSFER:
    case BALANCE: {
      int s = w_all(bank_out_fd, cmd, MESSAGE_SIZE);
      if (s != SUCCESS) return s;
      s = r_all(atm_in_fd, &rep, MESSAGE_SIZE);
      if (s != SUCCESS) return s;
      byte rc; int ri, rf, rt, ra;
      cmd_unpack(&rep, &rc, &ri, &rf, &rt, &ra);
      if (rc == OK) return SUCCESS;
      if (rc == NOFUNDS) return ERR_NOFUNDS;
      if (rc == ACCUNKN) return ERR_UNKNOWN_ACCOUNT;
      error_msg(ERR_UNKNOWN_CMD, "received unknown command from bank");
      return ERR_UNKNOWN_CMD;
    }
    default:
      error_msg(ERR_UNKNOWN_CMD, "received unknown command from trace file");
      return ERR_UNKNOWN_CMD;
  }
}

int atm_run(const char *trace_path, int bank_out_fd, int atm_in_fd, int atm_id) {
  int st = trace_open(trace_path);
  if (st == -1) {
    error_msg(ERR_BAD_TRACE_FILE, "could not open trace file");
    return ERR_BAD_TRACE_FILE;
  }
  Command cbuf;
  while (trace_read_cmd(&cbuf)) {
    int r = atm(bank_out_fd, atm_in_fd, atm_id, &cbuf);
    switch (r) {
      case ERR_UNKNOWN_ATM: break;
      case ERR_UNKNOWN_ACCOUNT: printf("ATM error: unknown account! ATM Out of service\n"); break;
      case ERR_NOFUNDS: printf("not enough funds, retry transaction\n"); break;
      default:
        if (r != SUCCESS) {
          printf("status is %d\n", r);
          trace_close();
          return r;
        }
    }
  }
  trace_close();
  return SUCCESS;
}
