#include "include/HttpUtils.h"
#include "include/Process.h"

// All requests run curl (wget as a fallback) directly via Process::Run, with
// the URL as a separate argument: never through a shell, so URLs scraped from
// websites can't inject commands.
namespace HttpUtils {

namespace {
const char* kCaBundle = "/etc/ssl/certs/ca-certificates.crt";

bool fetchTo(const std::string& url, std::string* body, const std::string* outPath, int timeoutSecs,
             const std::string& cookieFile = "") {
    std::vector<std::string> curl = {"curl", "--globoff", "--cacert", kCaBundle, "-fsSL"};
    if (!cookieFile.empty()) { curl.push_back("-b"); curl.push_back(cookieFile); }
    if (timeoutSecs > 0) { curl.push_back("--max-time"); curl.push_back(std::to_string(timeoutSecs)); }
    if (outPath) { curl.push_back("-o"); curl.push_back(*outPath); }
    curl.push_back("--");
    curl.push_back(url);
    if (Process::Run(curl, body) == 0 && (outPath || !body->empty())) return true;

    // Fallback: wget (some firmwares ship an older curl without our CA bundle).
    if (body) body->clear();
    std::vector<std::string> wget = {"wget", "-q", "--timeout=" + std::to_string(timeoutSecs > 0 ? timeoutSecs : 60),
                                     "-O", outPath ? *outPath : "-"};
    if (!cookieFile.empty()) { wget.push_back("--load-cookies"); wget.push_back(cookieFile); }
    wget.push_back("--");
    wget.push_back(url);
    return Process::Run(wget, body) == 0 && (outPath || !body->empty());
}
}  // namespace

std::string fetchWebContent(const std::string& url, const std::string& cookieFile) {
    std::string body;
    fetchTo(url, &body, nullptr, 15, cookieFile);
    return body;
}

std::string postForm(const std::string& url, const std::string& formFile) {
    std::string body;
    Process::Run({"curl", "--globoff", "--cacert", kCaBundle, "-sS", "--max-time", "20", "--data", "@" + formFile, "--", url}, &body);
    return body;
}

bool downloadImage(const std::string& url, const std::string& outputPath) {
    return fetchTo(url, nullptr, &outputPath, 0);
}

bool downloadFile(const std::string& url, const std::string& outputPath) {
    return downloadImage(url, outputPath);
}

bool hasInternet() {
    // generate_204 answers with an empty body: success = the tool exits cleanly.
    const std::string url = "https://www.google.com/generate_204";
    std::string ignored;
    if (Process::Run({"curl", "--globoff", "--cacert", kCaBundle, "-fsS", "--max-time", "15", "--", url}, &ignored) == 0) return true;
    return Process::Run({"wget", "-q", "--timeout=15", "-O", "-", "--", url}, &ignored) == 0;
}

}  // namespace HttpUtils
