#ifndef __NETWORK_H__
#define __NETWORK_H__

#include <sys/types.h>

int launch_listener(int portnum);
int teardown_listener(void);
int dispatch_payload(int portnum, const char *dest, const char *body);
int attach_session(int portnum, const char *dest);
int listener_active(void);

#endif