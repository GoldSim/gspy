# GSPy Test Suite

This directory contains test programs for validating GSPy functionality.

## Test Programs

### Version Tests
- `test_version_system.cpp` - Tests version constant generation and formatting
- `test_version_reporting.cpp` - Tests GoldSim version reporting interface

### Logging Tests  
- `test_logger_header.cpp` - Tests log file header generation
- `test_logger_fallback.cpp` - Tests stderr fallback when file operations fail

### Error-handling scenarios
- `error_scenarios.ps1` - Builds 24 small model folders (working and broken: syntax error, missing package,
  wrong return count, `None`, wrong array shape, bad config, wrong `python_path`, a `python_path` holding
  another Python version, a venv or a 32-bit Python, ...), calls the built
  `gspy.dll` + `gspy_core.dll` the way GoldSim does with Python removed from `PATH`, and checks each
  result or error message. Run after building Release x64:

  ```powershell
  powershell -ExecutionPolicy Bypass -File tests\error_scenarios.ps1 -PythonRuntime <python_runtime folder>
  ```

## Running Tests

Compile and run each test individually:

```cmd
cl test_version_system.cpp /I. /Fe:test_version_system.exe
test_version_system.exe
```

## Test Requirements

- Visual Studio C++ compiler
- Access to GSPy header files
- Write permissions for log file testing