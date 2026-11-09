/* hello -- the smallest possible clean target.
 *
 * Its job in the test suite is to be boring: it makes a handful of ordinary
 * syscalls (write, exit_group, plus whatever the dynamic loader needs) and
 * nothing a reasonable policy would object to. Phase 3 uses it as the control
 * case -- if a policy kills hello, the policy is wrong, not the program.
 */
#include <stdio.h>

int main(void)
{
	puts("hello from inside the sandbox");
	return 0;
}
