#pragma once
// The Windows SDK's EventToken.h, which MinGW-w64 lacks: WebView2.h needs only this struct.
#include <stdint.h>

#ifndef __EventRegistrationToken_DEFINED__
#define __EventRegistrationToken_DEFINED__
typedef struct EventRegistrationToken { int64_t value; } EventRegistrationToken;
#endif
