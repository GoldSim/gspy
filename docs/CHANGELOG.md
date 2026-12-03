# Changelog

All notable changes to this project will be documented in this file.

## [1.9.3] - 2026-12-03

### Fixed
- **Loader messages name the Python problem.** When `gspy_core.dll` would not load, the loader said only "Windows error 126: a DLL it needs is missing". It now reads which `python3XX.dll` the bridge imports and compares it with `python_path`. It reports:
  - another Python version, naming both (e.g. 3.12 found, 3.14 needed);
  - a virtual environment, naming the installation it was made from (`pyvenv.cfg` `home`);
  - a 32-bit Python;
  - a Python DLL that is present but is missing its own dependencies (usually the Visual C++ runtime).

  The bridge's own check, which applies when the right Python is also on `PATH`, now also names the Python DLL or venv it found.
- **Docs:** extract the release into a short path (under about 120 characters). Files in the bundled Python sit deep enough to pass Windows' 260-character limit from very deep folders.
- **`gspy_log.txt` is no longer cut short.** Each process truncated the log when it first opened it, so with "Run in separate process" the DLL server wiped what GoldSim's own process had logged, or the other way round. The log now starts fresh only when it was last written more than 60 s ago or is over 5 MB; otherwise it is appended to. The header records the start time and process id.

### Added
- `tests/error_scenarios.ps1`: scenarios for a `python_path` that holds another Python version, a venv, or a 32-bit Python (24 in all).

## [1.9.2] - 2026-12-02

### Fixed
- **Returned values are checked before they reach GoldSim.** In 1.9.1:
  - `None` or a list for a scalar or vector became `-1`;
  - an array shorter than `dimensions`, or an integer array, was copied byte for byte, so GoldSim received stray memory or meaningless numbers;
  - returning more values than outputs gave a cryptic `json.exception.type_error.305`.

  Now the count must match `outputs`, and each value must convert to float64 numbers of the configured shape. Length-1 axes are ignored, so `(3, 1)` fits `[3]`. A mismatch stops the run with a message naming the output. Integer arrays and lists are converted correctly.
- **Time series outputs:**
  - `data` must have shape `(points,)`, `(rows, points)` or `(rows, cols, points)` to match `dimensions`;
  - the number of points must not exceed `max_points`;
  - `timestamps` must have one value per point.

  Previously the buffer was copied unchecked and could overrun the space GoldSim reserved. Removed a leftover debug log line that read fixed offsets of the data.
- **Lookup table outputs:**
  - `data` must match the label sizes;
  - the table must fit in `max_elements`;
  - failures that used to return no message now do.

  Also fixed reference leaks on error paths.
- **Python tracebacks are logged.** Errors were printed with `PyErr_Print()` to a stderr that does not exist when GoldSim runs the DLL, so "see log for details" pointed to nothing. Tracebacks now go to `gspy_log.txt`. GoldSim shows the exception and line, e.g. `ZeroDivisionError: division by zero (model.py, line 12)`. This applies to script load failures, uncaught exceptions in the function, and NumPy import failures.
- **Start-up retries:** after a failed start (e.g. a missing function), the next call reported a false "NumPy failed" error because a Python exception was left pending. Exceptions are now always cleared. NumPy is initialized once, and the start-up error is repeated on later calls.
- **Message buffer for GoldSim:** the status `-1` message is now kept in a separately allocated page in both DLLs, instead of a static array in the DLL image. With a static array, GoldSim's DLLServer64 crashed (access violation in its `strlen`) for some builds, and GoldSim showed only "An exception was caught during the function-list update".

### Added
- **Configuration checks at start-up**, each with a message naming the file, item and problem:
  - `python_path` and `script_path` must be present;
  - `script_path` must be a file name in the DLL's folder;
  - `inputs` and `outputs` must be lists;
  - each `type` must be one of scalar / vector / matrix / timeseries / table (tables are outputs only);
  - `dimensions` must agree with the type;
  - time series outputs need `max_points`, and table outputs need `max_elements`.
- `function_name` defaults to `process_data` when omitted (as documented). Types are case-insensitive.
- `tests/error_scenarios.ps1`: calls the built DLLs the way GoldSim does, with Python removed from `PATH`, for 21 working and broken configurations, and checks each result or message.

### Changed
- The bridge no longer shows `MessageBoxA` pop-ups for a missing or mismatched Python. These blocked GoldSim's DLL server and unattended runs; the problem is now reported in GoldSim's error dialog.
- Configurations that worked in 1.9.1 keep working. Two kinds of model that "worked" by accident now stop with a message:
  - models returning wrongly shaped or non-numeric values;
  - time series / table outputs without `max_points` / `max_elements` (previously defaulted to 1).

## [1.9.1] - 2026-12-02

### Fixed
- **Zero-install now works without Python on `PATH`.** In 1.9.0 the bridge DLL imported `python314.dll` directly, and Windows resolves that import (from the application folder, system folders and `PATH`) before any GSPy code can read `python_path`. The bundled `python_runtime/` was therefore only used on PCs where Python 3.14 was already on `PATH`; elsewhere GoldSim could not load the DLL. See *Loader* below.
- **Release binaries are built from the published source.** The `gspy.dll` in the 1.9.0 release zip was not a build of the 1.9.0 source (it used the NumPy 1.x C-API and a different C runtime), and with it `gspy.error()` messages reached GoldSim only as "Unknown exception!". The 1.9.1 zip is produced by `tools/make_release.ps1`, and `gspy.error()` messages appear in GoldSim's dialog as intended.
- **No Visual C++ redistributable needed.** Both DLLs link the C++ runtime statically and use the Universal CRT that is part of Windows 10/11 (the "hybrid CRT": `/MT` with `/NODEFAULTLIB:libucrt.lib ucrt.lib`). The 1.9.0 DLL needed `MSVCP140.dll`, which the bundled runtime does not include. A fully static `/MT` build was tried and rejected: GoldSim's DLLServer could then no longer display status `-1` messages.
- The scripts of examples 01, 02, 04 and 05 pointed `python_path` to `../../../python_runtime`, one level above the release folder; they now use `../../python_runtime` like example 03.
- The script's folder (the DLL's folder) is added to `sys.path`, so the script is found when GoldSim's working directory is elsewhere (as it is with *Run in separate process*). Fixed reference counting when adding entries to `sys.path`.

### Added
- **Loader (`gspy.dll`):** a new project, `Loader/GSPyLoader.vcxproj`, built with the solution. It imports only `KERNEL32.dll` and the Universal CRT. On the first call it:
  1. finds its configuration (`<its own name>.json`, else `gspy.json`, in its folder);
  2. resolves `python_path` (relative to its folder);
  3. loads `gspy_core.dll` from its folder, with `python_path` added to the DLL search path for that load only;
  4. forwards every `GSPy()` call to it.
- Setup problems are returned to GoldSim as messages (status `-1`), e.g. `GSPy loader: python_path folder not found: <full path> (set in <json>)`, instead of a load failure with no explanation.
- **`core_dll`** (optional) in the JSON names the bridge DLL the loader loads; the default is `gspy_core.dll`.
- **`GSPy_SetConfigPath`** export in the bridge, so the bridge reads the same configuration file the loader found (needed when the loader is renamed, e.g. `pump.dll` + `pump.json`).
- **`tools/make_release.ps1`:** builds the solution and assembles `dist/gspy_v<version>_portable.zip` (python_runtime, examples with both DLLs, docs).

### Changed
- The release ships two DLLs per model folder: `gspy.dll` (loader, the file the External element points to) and `gspy_core.dll` (the bridge, `GSPy_Release_314.dll` renamed).
- The 1.9.0 zip's stray `gspy.dll`/`gspy.json` at the top level and `examples/05_time_series/GSPy_Plus_314.dll` are no longer shipped; a generated `GoldSim Run Log.txt` was removed from `examples/02_lookup_tables`.
- `GSPy.vcxproj` no longer imports `python_314.props` unconditionally for Release|x64 (it was imported twice, and it also applied to `PYTHON_VERSION=311` builds).
- Documentation updated for the loader and the bundled runtime; removed the instructions to add Python to `PATH` and the statement that error messages cannot appear in GoldSim's dialog.

### Compatibility
- Python scripts and `gspy.json` files are unchanged.
- To upgrade a model folder, replace `gspy.dll` with the 1.9.1 `gspy.dll` and add `gspy_core.dll` beside it. For a renamed DLL (e.g. `GSPy_314.dll` + `GSPy_314.json`), copy the 1.9.1 `gspy.dll` to `GSPy_314.dll` and add `gspy_core.dll`.
- The bridge still works on its own, as in 1.9.0, when its Python is on `PATH`: rename `gspy_core.dll` to your DLL name and it reads `<name>.json`.

## [1.9.0] - 2026-09-01

### Added
- **Native GoldSim error dialogs:** `gspy.error(msg)` text now appears in GoldSim's Fatal Error dialog ("DLL returned the following error message during call XF_CALCULATION: ..."), also with *Run in separate process*. `SendErrorToGoldSim` passes a pointer to a static 1024-byte message buffer in `outargs[0]` and returns status `-1`, as described in GoldSim's External DLL interface (Appendix C). Previously the message was only logged and GoldSim showed a generic error (status `1`).
- **Portable Python runtime support:** a relative `python_path` is resolved against the DLL's folder (e.g. `"./python_runtime"` or `"../../python_runtime"`), so a bundled, zero-install Python can ship with a model.
- **Python environment checks:** before starting the interpreter, GSPy confirms that `python_path` exists and contains the `python3XX.dll` it was built for. Otherwise it logs the problem and shows a "Python Missing" or "Version Mismatch" message box instead of failing silently.
- **`gspy.json` fallback:** if no `<DllName>.json` exists, GSPy reads `gspy.json` from the DLL's folder, so one `gspy.dll` + `gspy.json` pair needs no renaming. Matching-name configs still take priority.
- **`gspy.schema.json`:** a JSON Schema for the configuration file.
- **Time series output options:**
  * Python may return a bare NumPy array instead of the `timestamps`/`data`/`time_basis`/`data_type` dictionary.
  * When `timestamps` is omitted, GSPy generates daily calendar dates from 1/1/1970, or elapsed steps 0, 1, 2, ...
  * `time_basis` and `data_type` can be set per output in `gspy.json`, as numbers or words (`"elapsed"`, `"instantaneous"`, `"change"`, `"discrete"`, ...). Values returned in the dictionary still win.
  * Arrays are read through the Python buffer protocol (`PyObject_GetBuffer`) rather than by casting to `PyArrayObject*`.
- **Examples restructured:** `01_simple_scalar` through `05_time_series`, each with its GoldSim model, `gspy.json` and README. New are `04_error_handling` (warnings vs fatal errors) and `05_time_series` (scalar, vector and matrix series; calendar and elapsed time; all 5 data types; automated result verification).

### Changed
- **Python stays loaded across realizations:** `FinalizePython()` (method 99, called after every realization) no longer calls `Py_Finalize()`, so the interpreter, the imported module and any module-level cache survive. `InitializePython()` returns immediately when already initialized. This removes per-realization start-up cost in Monte Carlo runs.
- **Default log file:** `gspy_log.txt` in the DLL's folder (or `<script_name>_log.txt` when `script_name` is set).
- **Logging:** removed routine debug lines (config read, module and function lookup, version report); messages now name the configuration file.
- `python_314.props` links `user32.lib` (needed for the message boxes).
- `GSPy.vcxproj` builds as C++17 (`<LanguageStandard>stdcpp17</LanguageStandard>`), required by the `std::filesystem` path handling.

### Compatibility
- Existing models that use a renamed DLL with a matching JSON (e.g. `GSPy_314.dll` + `GSPy_314.json`) work unchanged.
- Python scripts are unchanged; the time series dictionary format is still accepted.
- The log file name no longer follows the DLL name: a renamed `GSPy_314.dll` now writes `gspy_log.txt`, not `GSPy_314_log.txt`.

## [1.8.9] - 2026-01-22

### Added
- **Third-Party License Compliance:** Added comprehensive `THIRD_PARTY_LICENSES.md` file documenting all third-party dependencies
  * **Python Software Foundation License** - Full PSF license text for Python C API
  * **NumPy BSD 3-Clause License** - Complete BSD license text with copyright notices
  * **nlohmann/json MIT License** - MIT license text for JSON parsing library
  * Ensures full compliance with all open-source license requirements
  * Provides clear attribution to all third-party library authors
  * Documents runtime dependencies and their respective licenses

### Changed
- **License Documentation:** Enhanced legal compliance for public distribution
  * All required copyright notices now properly included
  * License texts provided in full as required by BSD 3-Clause and other licenses
  * Clear separation between GSPy's MIT license and third-party licenses

### Technical Details
- Added `docs/THIRD_PARTY_LICENSES.md` with complete license texts for Python, NumPy, and nlohmann/json
- Ensures compliance with permissive license requirements (attribution and notice retention)
- No functional changes to code - purely documentation enhancement for legal compliance

## [1.8.8] - 2025-11-18

### Added
- **Fatal Error Signaling:** New `gspy.error()` function allows Python code to signal critical errors and stop GoldSim simulations
  * **Function:** `gspy.error(message)` - Signals a fatal error and terminates the simulation
  * **Use Case:** Critical errors where results would be invalid (division by zero, missing required data, invalid configuration)
  * **Behavior:** Raises Python RuntimeError, C++ catches it, logs detailed error, sets status = 1, simulation stops
  * **Error Details:** Full error message and Python traceback written to log file
  * **GoldSim Display:** Shows "Error in external function. Return code 1." (generic message due to process separation)
  * **Architecture Note:** 32-bit GoldSim / 64-bit DLL run in separate processes, preventing direct error message passing

### Improved
- **Exception Handling:** Added comprehensive try-catch blocks in main GSPy function
  * Catches and logs C++ exceptions with detailed error messages
  * Prevents crashes and provides better error diagnostics
  * Ensures clean error reporting to GoldSim

- **Python Exception Detection:** Enhanced ExecuteCalculation to properly handle Python exceptions
  * Detects when Python raises exceptions (including from gspy.error())
  * Retrieves stored error messages for detailed logging
  * Provides fallback error handling for unexpected exceptions

### Technical Details
- **Implementation:** 
  * Added `PythonError()` function that raises Python RuntimeError
  * Added global error message storage (`g_python_error_message`)
  * Modified `ExecuteCalculation()` to detect Python exceptions and retrieve stored messages
  * Updated `SendErrorToGoldSim()` to use status = 1 (compatible with separate process architecture)
  * Added exception handling wrapper in main `GSPy()` function
  * Added cleanup in `FinalizePython()` for error message pointer

- **Error Handling Flow:**
  1. Python calls `gspy.error(message)`
  2. Message stored in C++ and Python RuntimeError raised
  3. C++ detects NULL return from Python
  4. C++ retrieves stored message and logs it
  5. C++ sets status = 1 (failure)
  6. GoldSim detects failure and stops simulation
  7. User checks log file for detailed error information

- **Process Architecture:** Solution accounts for 32-bit GoldSim / 64-bit DLL separate process requirement
  * Memory pointers cannot be shared across process boundaries
  * Error messages written to log file instead of passed via pointers
  * This is the correct approach for the 32-bit/64-bit architecture

### Comparison: Error Handling Approaches

| Approach | Function | Simulation | GoldSim Message | Details Location |
|----------|----------|------------|-----------------|------------------|
| **Graceful Degradation** | `gspy.log()` only | Continues | None | Log file |
| **Fatal Error** | `gspy.error()` | **Stops** | "Return code 1" | Log file |

### Migration Guide
- **No breaking changes** - Existing code continues to work unchanged
- **Optional enhancement** - Add `gspy.error()` for critical error handling
- **Recommended pattern:**
  ```python
  try:
      result = calculate(args)
      return (result,)
  except ValueError as e:
      # Recoverable - use graceful degradation
      gspy.log(f"Warning: {e}", 1)
      return (default_value,)
  except Exception as e:
      # Critical - stop simulation
      gspy.log(traceback.format_exc(), 0)
      gspy.error(f"Fatal: {e}")
      return (0.0,)
  ```

## [1.8.7] - 2025-11-15

### Fixed
- **3D Lookup Table Data Ordering Bug:** Fixed critical data mapping issue in `LookupTableManager.cpp`
  * **Issue:** 3D lookup table values were incorrectly mapped when passed from Python to GoldSim due to array ordering mismatch
  * **Root Cause:** NumPy stores 3D arrays with shape `(rows, cols, layers)` in C-order (row-major), while GoldSim expects layer-major ordering
  * **Solution:** Replaced direct `memcpy` with explicit reordering loops to properly convert from NumPy's (row, col, layer) format to GoldSim's layer-major format
  * **Impact:** All 3D lookup table values now correctly correspond to their intended row, column, and layer indices
  * **Verification:** Confirmed correct data mapping with test cases showing proper value alignment across all dimensions
  * **Note:** 1D and 2D lookup tables were unaffected as their data layouts naturally aligned with GoldSim's expected format

## [1.8.6] - 2025-11-07

### Changed
- **Simplified Log File Format:** Cleaned up log output with minimal, consistent header
  * Removed build date from header for cleaner appearance
  * Removed diagnostic clutter (config file, Python version, script path) from always-logged output
  * Log now shows only version header followed by timestamped entries based on log level
  * Provides cleaner output especially for production use with log level 0 (ERROR only)

### Improved
- **Documentation Examples:** Updated all Python code examples in README.md to follow best practices
  * Replaced all `print()` statements with `gspy.log()` calls
  * Added appropriate log levels: 0 (ERROR), 2 (INFO), 3 (DEBUG)
  * Ensures examples demonstrate proper logging integration
  * Added `import gspy` to all example scripts
- **README Enhancements:** Improved documentation structure and accessibility
  * Added comprehensive Table of Contents with anchor links to all major sections
  * Added "Downloading GSPy" section with step-by-step GitHub download instructions for new users
  * Improved navigation and discoverability of documentation content

### Technical Details
- Log format now consistently uses timestamped entries for all log levels
- LogAlways() function simplified to remove timestamp formatting
- Removed redundant diagnostic logging that cluttered output at higher log levels
- Version number updated to 1.8.6 in GSPy.h and README.md

## [1.8.3] - 2025-10-30
### Fixed
* **Time Series Array Dimension Bug:** Fixed array dimension ordering inconsistency in `MarshalGoldSimTimeSeriesToPython` function.
  * **Issue:** Matrix time series were created with incorrect shape `(num_cols, num_rows, num_time_points)` instead of expected `(num_rows, num_cols, num_time_points)`
  * **Solution:** Corrected dimension insertion order to ensure consistent array shapes between GoldSim-to-Python and Python-to-GoldSim marshalling
  * **Impact:** Ensures proper data integrity for matrix time series and prevents confusion in complex simulations
  * **Compatibility:** Scalar and vector time series remain unchanged; only matrix time series affected

### Enhanced
* **Complete Lookup Table Support:** Enhanced and verified full 1D, 2D, and 3D lookup table functionality.
  * **1D Tables:** Simple row labels with dependent values for basic interpolation
  * **2D Tables:** Row and column labels with matrix data for surface interpolation  
  * **3D Tables:** Row, column, and layer labels with 3D data arrays for volume interpolation
  * **Verification:** All table types successfully tested and verified to work with GoldSim
  * **Format Compliance:** Implementation follows GoldSim DLL specification for table data marshalling

* **Calendar Date Time Series Support:** 
  * **Automatic Detection:** GSPy automatically handles `time_basis` field (0=elapsed time, 1=calendar dates)
  * **Metadata Preservation:** Fix for `time_basis` and `data_type` values are preserved from inputs to outputs
  * **Error Prevention:** Prevents "First entry in input history data occurs after start of simulation" errors
  * **Julian Day Support:** Proper handling of Julian day numbers for calendar-based simulations

* **Enhanced Example Scripts:** Updated all example Python scripts with logging integration.
  * **GSPy Logging:** Replaced all `print()` statements with `gspy.log()` calls for unified logging
  * **Appropriate Log Levels:** Used ERROR (0), INFO (2), and DEBUG (3) levels for message categorization
  * **Performance Optimization:** Leverages GSPy's atomic log filtering for production performance
  * **Thread Safety:** All logging now uses GSPy's thread-safe logging system

### Updated
* **Documentation:** Comprehensive updates to README.md with verified examples and best practices.
  * **Time Series Section:** Complete documentation of scalar, vector, and matrix time series with correct array shapes
  * **Calendar Date Examples:** Examples showing calendar-based time series handling
  * **Lookup Table Examples:** Complete 1D, 2D, and 3D table generation with working code
  * **Python Version Requirements:** Updated examples to use Python 3.14 for optimal compatibility
  * **Troubleshooting Guide:** Enhanced troubleshooting section with solutions for common time series and table issues

### Technical Details
* **Array Shape Consistency:** Matrix time series now consistently use `(num_rows, num_cols, num_time_points)` shape in both directions
* **GoldSim Format Compliance:** All lookup table implementations verified against GoldSim Help DLL specification
* **Memory Layout Optimization:** NumPy C-order arrays provide correct memory sequence for GoldSim's expected data format
* **Metadata Handling:** Robust preservation of time series metadata prevents configuration mismatches
* **Example Verification:** All provided examples have been tested and verified to work correctly with GoldSim

## [1.8.0] - 2025-10-26
### Added
* **Multi-Python Build System:** Implemented flexible build system supporting multiple Python versions (3.11 and 3.14) through Visual Studio Property Sheets.
  * Created `python_311.props` and `python_314.props` Property Sheets for version-specific configuration
  * Environment variable-based configuration using `PYTHON_3_11_HOME` and `PYTHON_3_14_HOME`
  * Allow for switching between Python versions through Visual Studio Property Manager
  * Clean project file with no hard-coded Python paths for improved maintainability
* **Developer Documentation:** Added developer documentation section to README.md including:
  * Step-by-step environment variable setup guide
  * Python version switching workflows using Property Manager
  * Troubleshooting guide for common build and environment issues
  * Team onboarding instructions for new developers
  * Examples of typical development workflows for single and multi-version development
* **Enhanced Logging System:** Implemented high-performance, configurable logging with atomic-level optimization:
  * Added `log_level` configuration option in JSON files (0=ERROR, 1=WARNING, 2=INFO, 3=DEBUG)
  * Atomic log level filtering with fast-path optimization for production use
  * Thread-safe logging operations with mutex protection
  * Hybrid flush policy: immediate flush for errors/warnings, write-only for info/debug
  * Enhanced Python logging bridge with `gspy.log(message, level)` function
  * Automatic stderr fallback if file operations fail
  * Reentrancy protection for Python logging calls

### Changed
* **Build System Architecture:** Removed all hard-coded Python paths from GSPy.vcxproj file
  * Eliminated hard-coded Python include directories from all x64 configurations
  * Removed hard-coded Python library directories and dependencies
  * Preserved all existing compiler settings and project structure
* **Configuration Management:** Build system now uses Property Sheets for Python version management
  * Property Sheets provide complete Python environment setup per version
  * Support for both Debug and Release x64 configurations
  * Build fails cleanly when no Property Sheet is applied, providing clear error guidance
* **Logging Performance:** Optimized logging system for production use
  * Fast-path filtering eliminates ~90-95% of logging overhead when disabled
  * Reclassified verbose messages from INFO to DEBUG level
  * Atomic operations for thread-safe level checking without locks

### Technical Details
* Enhanced project maintainability by separating Python-specific configuration from core project settings
* Improved team collaboration with portable, environment variable-based configuration
* Reduced build system complexity and eliminated version-specific path maintenance
* Added support for future Python versions through template-based Property Sheet approach

## [1.7.1] - 2025-10-19
### Added
* **Configurable Log Levels:** Added `log_level` configuration option to JSON files for performance optimization.
  * Level 0 (ERROR) - Production mode with minimal logging for maximum performance
  * Level 1 (WARNING) - Errors and warnings only
  * Level 2 (INFO) - Default level with informational messages
  * Level 3 (DEBUG) - Full verbose logging for development
* **Convenience Logging Functions:** Added `LogError()`, `LogWarning()`, `LogInfo()`, and `LogDebug()` functions for better code organization.
* **Python Logging Support:** Python scripts can now write custom messages to the GSPy log file using `import gspy; gspy.log("message", level)`.

### Changed
* **Optimized File I/O:** Replaced `std::endl` with `'\n'` to eliminate unnecessary buffer flushing, improving logging performance.
* **Level-Based Filtering:** Log messages are now filtered at the source based on configured level, preventing unnecessary string operations and I/O calls.
* **Production Performance:** With `log_level: 0`, logging overhead is reduced by ~90-95%, significantly improving simulation performance.

### Technical Details
* Enhanced `Logger.cpp` and `Logger.h` with level-based logging system
* Added `GetLogLevel()` function to `ConfigManager` for reading log level from JSON configuration
* Implemented `gspy` Python module with `log()` function for Python-to-log communication
* Updated documentation in README.md with performance optimization and Python logging guidance

## [1.7.0] - 2025-09-18
### Added
Dynamic Array Sizing for Inputs: Implemented a major feature allowing the dimensions of input vector and matrix types to be determined dynamically at runtime.
* Introduced a new optional "dimensions_from" key in the JSON configuration.
* This key allows a user to reference the name of one or more scalar inputs that will provide the size for the array's dimensions during the simulation.
* Added comprehensive configuration validation and robust runtime error handling for this feature.

### Changed
The GSPy DLL will now report a variable number of inputs (-1) to GoldSim whenever a dynamic sizing configuration (dimensions_from) is used. This ensures GoldSim correctly handles the variable data stream.

## [1.6.0] - 2025-09-17

This is a complete rewrite and architectural overhaul of the GSPy bridge. It is not backward-compatible with previous versions.

### Added

* **Modular C++ Architecture:** The entire C++ codebase has been refactored into clean, single-responsibility modules (`PythonManager`, `ConfigManager`, `Logger`, etc.) for robustness and maintainability.
* **Flexible Data Marshalling:** Full support for any combination of inputs and outputs, including:
    * Scalars
    * Vectors (1D Arrays)
    * Matrices (2D Arrays)
    * Time Series (scalar, vector, matrix, series)
    * Lookup Tables (1D, 2D, and 3D Output)
* **JSON-Based Configuration:** Replaced the old `gspy_config.txt` with a modern, clear `.json` file format.
* **Dynamic DLL Naming Convention:** The DLL can be renamed (e.g., `my_calc.dll`) and will automatically look for a matching configuration file (`my_calc.json`), allowing multiple GSPy functions in a single model.
* **Portable Python Environment:** The DLL is now configured to work with a self-contained, portable Python environment, eliminating dependency issues on end-user machines.
* **Diagnostic Logging:** A robust, file-based logging system (`_log.txt`) is now included for easy debugging.

### Changed (Breaking Changes)

* **Configuration System:** The old `gspy_config.txt` is no longer supported. All projects must be migrated to the new `.json` format.
* **Python API:** The Python function must now accept arguments via `*args` and **must** return a `tuple` of results.
* **Error Handling:** The error reporting mechanism has been completely rewritten to be more robust and provide clearer messages to the GoldSim user.

### Removed

* Removed all legacy code from previous versions. The project is a complete rewrite from the ground up.
