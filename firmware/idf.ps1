# Runs idf.py on a project folder, e.g.: .\idf.ps1 thu_faceid build   or   .\idf.ps1 thu_faceid -p COM6 flash monitor
# Uses $args instead of param(): PowerShell would bind idf.py's -p to a parameter starting with "p".
$project = $args[0]
$idfArgs = $args[1..($args.Count - 1)]
if ($args.Count -lt 2 -or -not (Test-Path "$PSScriptRoot\$project\CMakeLists.txt")) {
    Write-Error 'Usage: .\idf.ps1 <project folder> <idf.py arguments>'
    exit 1
}

# ESP-IDF 5.5 cannot use the system Python 3.15, so Python 3.12 must come first on PATH.
$env:Path = "$env:LOCALAPPDATA\Programs\Python\Python312;$env:Path"
$env:IDF_TOOLS_PATH = 'D:\esp\espressif'
. D:\esp\v5.5.6\esp-idf\export.ps1 | Out-Null

& "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe" "$env:IDF_PATH\tools\idf.py" -C "$PSScriptRoot\$project" -B "D:\esp\build\$project" @idfArgs
exit $LASTEXITCODE
