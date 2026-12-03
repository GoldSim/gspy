#pragma once
#include <string>

// Gets the directory containing the DLL
std::string GetBaseDirectory();

// Gets the config filename (e.g., gspy.json)
std::string GetConfigFilename();

// Use this config file instead of the DLL-name / gspy.json lookup (set by the gspy.dll loader)
void SetConfigFilenameOverride(const std::string& path);

// Gets the log filename (e.g., gspy_log.txt)
std::string GetLogFilename();

// Get the log level from config (0=ERROR, 1=WARNING, 2=INFO, 3=DEBUG)
int GetLogLevel();
