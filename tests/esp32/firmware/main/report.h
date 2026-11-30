// Test results go to the console as lines SimulIDE's test runner greps for:
//   TEST <name> PASS
//   TEST <name> FAIL <why>
#pragma once
#include <stdbool.h>
void test_report(const char *name, bool pass, const char *fmt, ...);
