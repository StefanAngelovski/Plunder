#include "SiteRequests.h"

#include "../scraper/Archive/include/ArchiveAccount.h"
#include "../scraper/Vimm/include/VimmAccount.h"

namespace Downloads {
void PrepareRequest(Http::Request& request) {
    request.userAgent = "Mozilla/5.0 (X11; Linux x86_64)";
    if (VimmAccount::IsVimmUrl(request.url)) {
        request.referer = "https://vimm.net/";   // Vimm's download server refuses other referers
        request.cookieFile = VimmAccount::CookieFileFor(request.url);
    } else {
        request.referer = "https://hexrom.com/";
        request.cookieFile = ArchiveAccount::CookieFileFor(request.url);   // Internet Archive login, archive.org only
    }
}
}  // namespace Downloads
