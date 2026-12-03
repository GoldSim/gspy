<#
.SYNOPSIS
    Calls the built GSPy DLLs (loader + bridge) the way GoldSim does, for a set of broken and
    working configurations, and checks that each gives the expected result or error message.

.DESCRIPTION
    Each scenario gets its own folder (gspy.dll, gspy_core.dll, gspy.json, s.py) and runs in a
    separate process with Python removed from PATH, so the loader must find Python from
    python_path. The process calls methods 3 (arguments), 0 (initialize) and 1 (calculate, input 2.5),
    and the reply - values or the status -1 message - is matched against the scenario's expectation.
    A scenario that hangs (e.g. on a message box) fails after 30 s.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tests\error_scenarios.ps1 -PythonRuntime D:\gspy\python_runtime
#>
param(
    [string]$PythonRuntime,
    [string]$BuildDir,
    [string]$Single   # internal: run one scenario folder in this process
)
$ErrorActionPreference = 'Stop'

if ($Single) {
    $dll = Join-Path $Single 'gspy.dll'
    Set-Location $env:TEMP   # not the DLL folder: GoldSim's working directory is elsewhere too
    Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class GSPyCall {
  [DllImport("kernel32", SetLastError=true, CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryW(string p);
  [DllImport("kernel32", CharSet=CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr h, string n);
  [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void F(int m, ref int s, double[] i, double[] o);
  static F f;
  public static string Call(string dll, int method, double input) {
    if (f == null) {
      IntPtr h = LoadLibraryW(dll); if (h == IntPtr.Zero) return "LoadLibrary failed, error " + Marshal.GetLastWin32Error();
      f = (F)Marshal.GetDelegateForFunctionPointer(GetProcAddress(h, "GSPy"), typeof(F));
    }
    double[] inp = new double[64]; inp[0] = input; double[] outp = new double[64];
    int s = 0; f(method, ref s, inp, outp);
    if (s == -1) return "message: " + Marshal.PtrToStringAnsi(new IntPtr(BitConverter.DoubleToInt64Bits(outp[0])));
    return "status " + s + ", out=" + outp[0] + "," + outp[1] + "," + outp[2];
  }
}
'@
    "args: " + [GSPyCall]::Call($dll, 3, 0)
    "init: " + [GSPyCall]::Call($dll, 0, 0)
    "calc: " + [GSPyCall]::Call($dll, 1, 2.5)
    return
}

$repo = Split-Path -Parent $PSScriptRoot
if (-not $BuildDir) { $BuildDir = Join-Path $repo 'x64\Release' }
if (-not $PythonRuntime -or -not (Test-Path (Join-Path $PythonRuntime 'python.exe'))) {
    throw 'Pass -PythonRuntime: a Python 3.14 folder with NumPy (e.g. the release python_runtime).'
}
$loader = Join-Path $BuildDir 'Loader\gspy.dll'
$core = Join-Path $BuildDir 'GSPy_Release_314.dll'
foreach ($f in $loader, $core) { if (-not (Test-Path $f)) { throw "Build output not found: $f (build GSPy.sln Release x64 first)." } }

$scalarOut = '[{"name": "out", "type": "scalar", "dimensions": []}]'
$vectorOut = '[{"name": "v", "type": "vector", "dimensions": [3]}]'
# name = script, outputs JSON (or other config override), expected text in the reply
$cases = @(
    @{ Name = 'ok_scalar';        Script = "def process_data(*a):`n    return (2.0 * a[0],)"; Expect = 'calc: status 0, out=5,' }
    @{ Name = 'ok_int_array';     Script = "import numpy as np`ndef process_data(*a):`n    return (np.array([1, 2, 3]),)"; Outputs = $vectorOut; Expect = 'calc: status 0, out=1,2,3' }
    @{ Name = 'ok_list';          Script = "def process_data(*a):`n    return ([1.0, 2.0, 3.0],)"; Outputs = $vectorOut; Expect = 'calc: status 0, out=1,2,3' }
    @{ Name = 'syntax_error';     Script = "def process_data(*a)`n    return (1.0,)"; Expect = "SyntaxError: expected ':'" }
    @{ Name = 'missing_package';  Script = "import package_that_is_not_installed`ndef process_data(*a):`n    return (1.0,)"; Expect = "No module named 'package_that_is_not_installed'" }
    @{ Name = 'wrong_function';   Script = "def calc(*a):`n    return (1.0,)"; Expect = "has no function named 'process_data'" }
    @{ Name = 'uncaught';         Script = "def process_data(*a):`n    return (1.0 / 0.0,)"; Expect = 'ZeroDivisionError: division by zero (s.py, line 2)' }
    @{ Name = 'gspy_error';       Script = "import gspy`ndef process_data(*a):`n    gspy.error('bad input')`n    return (0.0,)"; Expect = 'GSPy Error: bad input' }
    @{ Name = 'returns_none';     Script = "def process_data(*a):`n    return (None,)"; Expect = 'got None' }
    @{ Name = 'too_many_values';  Script = "def process_data(*a):`n    return (1.0, 2.0)"; Expect = 'returned 2 values, but gspy.json lists 1 output' }
    @{ Name = 'not_a_tuple';      Script = "def process_data(*a):`n    return 5.0"; Expect = 'must return a tuple' }
    @{ Name = 'short_vector';     Script = "import numpy as np`ndef process_data(*a):`n    return (np.array([7.0]),)"; Outputs = $vectorOut; Expect = 'got shape (1,)' }
    @{ Name = 'none_in_list';     Script = "def process_data(*a):`n    return ([1.0, None, 3.0],)"; Outputs = $vectorOut; Expect = 'object values' }
    @{ Name = 'matrix_transposed'; Script = "import numpy as np`ndef process_data(*a):`n    return (np.ones((3, 2)),)"; Outputs = '[{"name": "m", "type": "matrix", "dimensions": [2, 3]}]'; Expect = 'got shape (3, 2)' }
    @{ Name = 'ts_too_long';      Script = "import numpy as np`ndef process_data(*a):`n    return (np.arange(10.0),)"; Outputs = '[{"name": "ts", "type": "timeseries", "dimensions": [], "max_points": 1, "time_basis": "elapsed"}]'; Expect = 'more than "max_points": 1' }
    @{ Name = 'ts_no_max_points'; Script = "def process_data(*a):`n    return (1.0,)"; Outputs = '[{"name": "ts", "type": "timeseries", "dimensions": []}]'; Expect = 'needs "max_points"' }
    @{ Name = 'table_bad_shape';  Script = "import numpy as np`ndef process_data(*a):`n    return ({'table_dim': 2, 'row_labels': np.arange(3.0), 'col_labels': np.arange(2.0), 'data': np.ones((2, 3))},)"; Outputs = '[{"name": "t", "type": "table", "max_elements": 9}]'; Expect = 'must have shape (3, 2)' }
    @{ Name = 'type_typo';        Script = "def process_data(*a):`n    return (1.0,)"; Outputs = '[{"name": "o", "type": "scaler", "dimensions": []}]'; Expect = 'unknown type "scaler"' }
    @{ Name = 'no_script_path';   Script = "def process_data(*a):`n    return (1.0,)"; Drop = 'script_path'; Expect = '"script_path" is missing' }
    @{ Name = 'wrong_python_path'; Script = "def process_data(*a):`n    return (1.0,)"; PythonPath = 'C:\no_such_python'; Expect = 'python_path folder not found' }
    @{ Name = 'bad_json';         Script = "def process_data(*a):`n    return (1.0,)"; RawJson = '{ "python_path": "x", }'; Expect = 'GSPy loader: could not read' }
    # python_path points at the wrong kind of Python (fake folders made below)
    @{ Name = 'other_python_version'; Script = "def process_data(*a):`n    return (1.0,)"; PythonPath = 'FAKE:py312'; Expect = 'but python_path (' ; Expect2 = 'holds Python 3.12 (python312.dll)' }
    @{ Name = 'python_path_is_venv'; Script = "def process_data(*a):`n    return (1.0,)"; PythonPath = 'FAKE:venv'; Expect = 'is a virtual environment. Set python_path to the Python installation it was made from: C:\Base\Python314' }
    @{ Name = 'python_32bit';     Script = "def process_data(*a):`n    return (1.0,)"; PythonPath = 'FAKE:x86'; Expect = 'holds a 32-bit Python; GoldSim needs a 64-bit Python 3.' }
)

$root = Join-Path ([IO.Path]::GetTempPath()) ('gspy_error_scenarios_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $root | Out-Null

# Fake Python folders: another version's DLL, a venv (pyvenv.cfg, no DLL), a 32-bit DLL named like
# the one the bridge imports.
$coreImport = (Select-String -Path $core -Pattern 'python3\d+\.dll' -Encoding Default | Select-Object -First 1).Matches[0].Value
$fake = @{}
foreach ($k in 'py312', 'venv', 'x86') { $fake[$k] = Join-Path $root "_python_$k"; New-Item -ItemType Directory $fake[$k] | Out-Null }
Set-Content (Join-Path $fake['py312'] 'python312.dll') 'placeholder' -Encoding ASCII
Set-Content (Join-Path $fake['venv'] 'pyvenv.cfg') "home = C:\Base\Python314`ninclude-system-site-packages = false" -Encoding ASCII
New-Item -ItemType Directory (Join-Path $fake['venv'] 'Scripts') | Out-Null
Copy-Item (Join-Path $env:windir 'SysWOW64\version.dll') (Join-Path $fake['x86'] $coreImport)
$runtime = (Resolve-Path $PythonRuntime).Path
$noPythonPath = ($env:PATH -split ';' | Where-Object { $_ -and $_ -notmatch 'Python' }) -join ';'
$failed = 0
foreach ($c in $cases) {
    $dir = Join-Path $root $c.Name
    New-Item -ItemType Directory $dir | Out-Null
    Copy-Item $loader (Join-Path $dir 'gspy.dll'); Copy-Item $core (Join-Path $dir 'gspy_core.dll')
    Set-Content (Join-Path $dir 's.py') $c.Script -Encoding ASCII
    if ($c.RawJson) { $json = $c.RawJson }
    else {
        $cfg = [ordered]@{
            python_path = $(if ($c.PythonPath -and $c.PythonPath.StartsWith('FAKE:')) { $fake[$c.PythonPath.Substring(5)] }
                            elseif ($c.PythonPath) { $c.PythonPath } else { $runtime })
            script_path = 's.py'; function_name = 'process_data'; log_level = 2
            inputs = @(@{ name = 'x'; type = 'scalar'; dimensions = @() })
            outputs = '__OUTPUTS__'
        }
        if ($c.Drop) { $cfg.Remove($c.Drop) }
        $outputs = $(if ($c.Outputs) { $c.Outputs } else { $scalarOut })
        $json = ($cfg | ConvertTo-Json -Depth 5).Replace('"__OUTPUTS__"', $outputs)
    }
    Set-Content (Join-Path $dir 'gspy.json') $json -Encoding ASCII

    $psi = New-Object System.Diagnostics.ProcessStartInfo 'powershell.exe', ("-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Single `"$dir`"")
    $psi.UseShellExecute = $false; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
    $psi.EnvironmentVariables['PATH'] = $noPythonPath
    $psi.EnvironmentVariables.Remove('PYTHONHOME'); $psi.EnvironmentVariables.Remove('PYTHONPATH')
    $p = [Diagnostics.Process]::Start($psi)
    $out = $p.StandardOutput.ReadToEndAsync(); $err = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit(30000)) { $p.Kill(); $reply = 'TIMEOUT (hung)' } else { $reply = ($out.Result + $err.Result).Trim() }

    if ($reply.Contains($c.Expect) -and (-not $c.Expect2 -or $reply.Contains($c.Expect2))) { Write-Host ("PASS  {0}" -f $c.Name) }
    else {
        $failed++
        Write-Host ("FAIL  {0}`n      expected: {1}`n      got:`n{2}" -f $c.Name, $c.Expect, (($reply -split "`n" | ForEach-Object { '        ' + $_ }) -join "`n")) -ForegroundColor Red
    }
}
Remove-Item $root -Recurse -Force -ErrorAction SilentlyContinue
Write-Host ("{0} of {1} scenarios passed" -f ($cases.Count - $failed), $cases.Count)
exit $failed
