#include <stdarg.h>
#include <stdio.h>
#include "report.h"

void test_report(const char *name, bool pass, const char *fmt, ...)
{
    char why[160] = "";
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, sizeof(why), fmt, ap);
    va_end(ap);
    printf("TEST %s %s %s\n", name, pass ? "PASS" : "FAIL", why);
    fflush(stdout);
}
