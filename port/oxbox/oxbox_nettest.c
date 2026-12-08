/*
OXBOX_NETTEST.C

What's left of the online branch's first test (v1.283: the test itself, its DNS, STUN, broker and PC checks at
start-up, its lines on the main menu and opence.ini's net_test settings, is gone): the log lines the network code
still sends here. The lwIP stack's statistics are logged with oxbox_net.c's 10-second report.
*/

#include "platform.h"

#include <string.h>

#if defined(OXBOX_NET_TEST)

void platform_log(const char *format, ...);

#if defined(OXBOX_CROSSPLAY)
/* what the last join refused said (the crossplay experiment: network_client_manager.c,
network_client_message_handler.c), where the Xbox shows no message box: logged when it changes */
void oxbox_net_test_notice(const char *line)
{
	static char last[64];

	if (strncmp(last, line, sizeof(last) - 1))
	{
		platform_log("nettest: %s", line);
		strncpy(last, line, sizeof(last) - 1);
	}
}
#endif

/* transport_initialize's, when the network didn't start (no address in 10 seconds, or none to be had) */
void oxbox_net_test_no_network(unsigned long status)
{
	platform_log("nettest: no network (status %lu): the cable, or the dashboard's network settings?", status);
}

#endif
