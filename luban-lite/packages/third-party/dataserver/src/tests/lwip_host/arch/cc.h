#ifndef LWIP_HOST_CC_H
#define LWIP_HOST_CC_H

#include <stdio.h>
#include <stdlib.h>

#define LWIP_PLATFORM_DIAG(x) do { printf x; } while (0)
#define LWIP_PLATFORM_ASSERT(x) do { printf("lwIP assertion: %s\n", x); abort(); } while (0)
#define LWIP_RAND() ((u32_t)rand())

#endif
