#include "hw_map.h"
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static bool prefix(const char* s, const char* p, const char** rest) {
  while (*p) {
    if (toupper((unsigned char)*s) != *p) return false;
    ++s; ++p;
  }
  *rest = s;
  return true;
}

static int num(const char* s) {
  if (!*s) return -1;
  for (const char* p = s; *p; ++p) if (!isdigit((unsigned char)*p)) return -1;
  return atoi(s);
}

uint8_t parseInput(const char* s) {
  if (!s) return IN_NONE;
  const char* r;
  int n;
  if (prefix(s, "IN", &r) && (n = num(r)) >= 1 && n <= N_IN) return n - 1;
  return IN_NONE;
}

uint8_t parseOutput(const char* s) {
  if (!s) return OUT_NONE;
  const char* r;
  if (prefix(s, "MOS", &r) && !*r) return OUT_MOS;
  if (prefix(s, "PIX", &r) && !*r) return OUT_PIX;
  return OUT_NONE;
}

const char* inputName(uint8_t lin, char* buf, size_t n) {
  if (lin < N_IN) snprintf(buf, n, "IN%u", lin + 1);
  else snprintf(buf, n, "?");
  return buf;
}

const char* outputName(uint8_t lin, char* buf, size_t n) {
  snprintf(buf, n, "%s", lin == OUT_MOS ? "MOS" : lin == OUT_PIX ? "PIX" : "?");
  return buf;
}
