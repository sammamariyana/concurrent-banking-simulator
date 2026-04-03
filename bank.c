
#include "bank.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "command.h"
#include "errors.h"

static int *bal = NULL;
static int acc_cnt = 0;
static int atm_cnt = 0;

int *get_accounts() { return bal; }

static int w_all(int fd, void *buf, int n) {
  char *p = (char *)buf;
  int left = n;
  while (left > 0) {
    int r = write(fd, p, left);
    if (r >= 0) { p += r; left -= r; }
    else { error_msg(ERR_PIPE_WRITE_ERR, "could not write message to atm"); return ERR_PIPE_WRITE_ERR; }
  }
  return SUCCESS;
}

static int r_all(int fd, void *buf, int n) {
  char *p = (char *)buf;
  int left = n;
  while (left > 0) {
    int r = read(fd, p, left);
    if (r > 0) { p += r; left -= r; }
    else if (r == 0) { error_msg(ERR_ATM_CLOSED, "atm pipe closed"); return ERR_ATM_CLOSED; }
    else { error_msg(ERR_PIPE_READ_ERR, "could not read message from atm"); return ERR_PIPE_READ_ERR; }
  }
  return SUCCESS;
}

static int ok_atm(int id) {
  if (id >= 0 && id < atm_cnt) return SUCCESS;
  error_msg(ERR_UNKNOWN_ATM, "message received from unknown ATM");
  return ERR_UNKNOWN_ATM;
}

static int ok_acct(int id) {
  if (id >= 0 && id < acc_cnt) return SUCCESS;
  error_msg(ERR_UNKNOWN_ACCOUNT, "message received for unknown account");
  return ERR_UNKNOWN_ACCOUNT;
}

void bank_open(int a, int b) {
  atm_cnt = a;
  acc_cnt = b;
  bal = (int *)malloc(sizeof(int) * acc_cnt);
  for (int i = 0; i < acc_cnt; ++i) bal[i] = 0;
}

void bank_close() { free(bal); }

void bank_dump() {
  for (int i = 0; i < acc_cnt; ++i) printf("Account %d: %d\n", i, bal[i]);
}

int bank(int atm_out_fd[], Command *cmd, int *atms_remaining) {
  cmd_t c;
  int i, f, t, a;
  Command reply;
  cmd_unpack(cmd, &c, &i, &f, &t, &a);

  int chk = ok_atm(i);
  if (chk != SUCCESS) return chk;

  int res = SUCCESS;

  switch (c) {
    case CONNECT:
      MSG_OK(&reply, 0, f, t, a);
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    case EXIT:
      if (atms_remaining) (*atms_remaining)--;
      MSG_OK(&reply, 0, f, t, a);
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    case DEPOSIT:
      if (ok_acct(t) != SUCCESS) {
        MSG_ACCUNKN(&reply, 0, t);
      } else {
        bal[t] += a;
        MSG_OK(&reply, 0, f, t, a);
      }
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    case WITHDRAW:
      if (ok_acct(f) != SUCCESS) {
        MSG_ACCUNKN(&reply, 0, f);
      } else if (bal[f] < a) {
        MSG_NOFUNDS(&reply, 0, f, a);
      } else {
        bal[f] -= a;
        MSG_OK(&reply, 0, f, t, a);
      }
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    case TRANSFER:
      if (ok_acct(f) != SUCCESS || ok_acct(t) != SUCCESS) {
        int bad = (ok_acct(f) != SUCCESS) ? f : t;
        MSG_ACCUNKN(&reply, 0, bad);
      } else if (bal[f] < a) {
        MSG_NOFUNDS(&reply, 0, f, a);
      } else {
        bal[f] -= a;
        bal[t] += a;
        MSG_OK(&reply, 0, f, t, a);
      }
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    case BALANCE:
      if (ok_acct(f) != SUCCESS) {
        MSG_ACCUNKN(&reply, 0, f);
      } else {
        MSG_OK(&reply, 0, f, t, bal[f]);
      }
      res = w_all(atm_out_fd[i], &reply, MESSAGE_SIZE);
      break;

    default:
      error_msg(ERR_UNKNOWN_CMD, "received unknown command at bank");
      res = ERR_UNKNOWN_CMD;
      break;
  }

  return res;
}

static int ready_idx(int bank_in_fd[]) {
  struct pollfd pf[atm_cnt];
  for (int i = 0; i < atm_cnt; ++i) {
    pf[i].fd = bank_in_fd[i];
    pf[i].events = (bank_in_fd[i] >= 0) ? POLLIN : 0;
    pf[i].revents = 0;
  }
  int r = poll(pf, atm_cnt, -1);
  if (r <= 0) return -1;
  for (int i = 0; i < atm_cnt; ++i) {
    if (pf[i].fd >= 0 && (pf[i].revents & (POLLIN | POLLHUP | POLLERR))) return i;
  }
  return -1;
}

int run_bank(int bank_in_fd[], int atm_out_fd[]) {
  int remain = atm_cnt;
  while (remain > 0) {
    int idx = ready_idx(bank_in_fd);
    if (idx < 0) continue;
    Command cmd;
    int s = r_all(bank_in_fd[idx], &cmd, MESSAGE_SIZE);
    if (s == ERR_ATM_CLOSED) { close(bank_in_fd[idx]); bank_in_fd[idx] = -1; continue; }
    if (s != SUCCESS) return s;
    s = bank(atm_out_fd, &cmd, &remain);
    if (s != SUCCESS && s != ERR_UNKNOWN_ATM) return s;
  }
  return SUCCESS;
}
