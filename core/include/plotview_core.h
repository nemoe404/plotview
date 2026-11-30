#ifndef PLOTVIEW_CORE_H
#define PLOTVIEW_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns the core API version; 0 means the call failed. */
uint32_t plotview_core_version(void);

#ifdef __cplusplus
}
#endif

#endif /* PLOTVIEW_CORE_H */
