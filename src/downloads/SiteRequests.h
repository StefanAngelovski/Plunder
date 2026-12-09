#pragma once
#include "../net/Http.h"

namespace Downloads {
// Headers and cookies a site wants on its download requests (user agent, Vimm's
// referer and session, the Internet Archive login).
void PrepareRequest(Http::Request& request);
}  // namespace Downloads
