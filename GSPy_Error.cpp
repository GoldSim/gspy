#include "GSPy_Error.h"
#include "Logger.h"
#include <cstring>
#include <Windows.h>

// The message buffer handed to GoldSim (status -1, pointer in outargs[0]).
// It is a page allocated once with VirtualAlloc and never freed, not a static array: GoldSim's
// DLLServer64 crashed (access violation in its strlen) reading a static buffer inside this DLL's
// image for some builds, while buffers outside the image worked every time (tested Dec 2026).
char* GoldSimMessageBuffer(size_t* size) {
    static char* buffer = static_cast<char*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    static char fallback[1024];
    if (buffer == nullptr) { *size = sizeof(fallback); return fallback; }
    *size = 4096;
    return buffer;
}

void SendErrorToGoldSim(const std::string& message, int* status, double* outargs)
{
    // Log the full error message to gspy_log.txt
    LogError("Fatal error to report to GoldSim: " + message);

    size_t size = 0;
    char* buffer = GoldSimMessageBuffer(&size);
    // GoldSim shows at most ~1000 characters; keep the copy null-terminated.
    strncpy_s(buffer, (size < 1024 ? size : 1024), message.c_str(), _TRUNCATE);

    // Pass pointer to error message in outargs[0] as required by GoldSim Appendix C
    if (outargs != nullptr) {
        const char* pMsg = buffer;
        memcpy(&outargs[0], &pMsg, sizeof(const char*));
    }

    // Status -1 instructs GoldSim to read and display the error message from outargs[0]
    *status = -1;

    LogDebug("Status set to: " + std::to_string(*status));
}
