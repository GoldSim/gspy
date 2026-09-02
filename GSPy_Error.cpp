#include "GSPy_Error.h"
#include "Logger.h"
#include <cstring>
#include <Windows.h>

// Static buffer to ensure error string memory persists after function returns
static char errorMessageBuffer[1024];

void SendErrorToGoldSim(const std::string& message, int* status, double* outargs)
{
    // Log the full error message to gspy_log.txt
    LogError("Fatal error to report to GoldSim: " + message);
    
    // Copy into static buffer (null-terminated)
    strncpy_s(errorMessageBuffer, sizeof(errorMessageBuffer), message.c_str(), _TRUNCATE);
    
    // Pass pointer to error message in outargs[0] as required by GoldSim Appendix C
    if (outargs != nullptr) {
        const char* pMsg = errorMessageBuffer;
        memcpy(&outargs[0], &pMsg, sizeof(const char*));
    }
    
    // Status -1 instructs GoldSim to read and display the error message from outargs[0]
    *status = -1;
    
    LogDebug("Status set to: " + std::to_string(*status));
}