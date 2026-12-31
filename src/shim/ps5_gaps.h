#pragma once
/* Survey stand-ins only: lets the compiler get past gaps so all of them can be listed. */
#include <pthread.h>
#include <pthread_np.h>
#define pthread_getattr_np(t, a) (pthread_attr_init(a) || pthread_attr_get_np((t), (a)))
/* <ctype.h> without the inline tables the console does not export: its functions come from libc. */
#include <runetype.h>
