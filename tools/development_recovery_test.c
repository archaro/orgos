#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include "console_commands.h"
#include "el0_context.h"
static unsigned int starts, resumes, resets;
static el0_workload_t workload=EL0_WORKLOAD_APPLICATION;
void console_puts(const char *s) {(void)s;}
void console_printf(const char *format, ...) {(void)format;}
bool el0_context_start_application(unsigned int id) {assert(id<2);starts++;return true;}
bool el0_context_reset(unsigned int id) {assert(id<2);resets++;return true;}
bool el0_context_get_info(unsigned int id,el0_context_info_t *info) {
  assert(id<2);*info=(el0_context_info_t){.workload=workload};return true;
}
bool syscall_resume(unsigned int id) {assert(id<2);resumes++;return true;}
int main(void) {
  const char *invalid[]={"", "start 0", "start 0 fault", "application resume 0",
    "application reset 0", "application start 2", "application start 0 x",
    "resume 2", "resume 0 x", "reset 0 x", "reset -1"};
  for (unsigned int i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++)
    cmd_el0ctx(invalid[i]);
  assert(!starts && !resumes && !resets);
  cmd_el0ctx("application start 0");cmd_el0ctx("resume 0");cmd_el0ctx("reset 0");
  assert(starts==1 && resumes==1 && resets==1);
  workload=EL0_WORKLOAD_DIAGNOSTIC;cmd_el0ctx("resume 1");assert(resumes==1);
  puts("Temporary recovery: malformed inputs and diagnostic resume denied PASS");
}
