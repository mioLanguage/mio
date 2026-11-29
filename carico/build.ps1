$SRC = Split-Path -Parent $MyInvocation.MyCommand.Path
$ROOT = Split-Path -Parent $SRC
$BIN = "$ROOT\bin"
$OBJ = "$SRC\build_obj"
if (-not (Test-Path $BIN)) { New-Item -ItemType Directory -Path $BIN -Force | Out-Null }
if (-not (Test-Path $OBJ)) { New-Item -ItemType Directory -Path $OBJ -Force | Out-Null }

$MSYS = "C:\msys64\ucrt64"
$GXX = "$MSYS\bin\g++.exe"
$GCC = "$MSYS\bin\gcc.exe"
if (-not (Test-Path $GXX)) {
	Write-Host "Error: msys2 ucrt64 g++ not found at $GXX"
	Write-Host "  install msys2 and: pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-curl"
	exit 1
}
$INC = "$MSYS\include"
$LIB = "$MSYS\lib"

Write-Host "gcc version:"
& $GCC --version 2>&1 | ForEach-Object { Write-Host $_ }
Write-Host "g++ version:"
& $GXX --version 2>&1 | ForEach-Object { Write-Host $_ }

Write-Host "cc1 path reported by gcc:"
& $GCC -print-prog-name=cc1 2>&1 | ForEach-Object { Write-Host $_ }
Write-Host "cc1.exe files under gcc lib dir:"
Get-ChildItem "$MSYS\lib\gcc\x86_64-w64-mingw32\*\cc1.exe" -ErrorAction SilentlyContinue | ForEach-Object { Write-Host "  $($_.FullName)" }

Write-Host "Diagnostic: compile trivial C file..."
"int main(void){return 0;}" | Out-File "$OBJ\hello.c" -Encoding ascii
$out = & $GCC -c -O2 "$OBJ\hello.c" -o "$OBJ\hello.o" 2>&1
$code = $LASTEXITCODE
Write-Host "hello.c compile exit code: $code"
if ($out) { $out | ForEach-Object { Write-Host $_ } }

Write-Host "Compiling miniz..."
$MINIZ = @("miniz.c","miniz_zip.c","miniz_tinfl.c")
$MINIZ_DEFS = @("-DMINIZ_NO_ZLIB_APIS","-DMINIZ_NO_ARCHIVE_WRITING_APIS")
$mzobjs = @()
foreach ($mz in $MINIZ) {
	$mzobj = Join-Path $OBJ ($mz -replace '\.c$','.o')
	$out = & $GCC -c -O2 -I"$SRC\vendor" @MINIZ_DEFS "$SRC\vendor\$mz" -o $mzobj 2>&1
	$code = $LASTEXITCODE
	if ($code -ne 0) {
		Write-Host "Failed to compile $mz (exit code $code)"
		if ($out) { $out | ForEach-Object { Write-Host $_ } }
		exit 1
	}
	$mzobjs += $mzobj
}

Write-Host "Compiling main.cpp..."
$out = & $GXX -std=c++17 -O2 -I"$SRC" -I"$INC" -c "$SRC\main.cpp" -o "$OBJ\main.o" 2>&1
$code = $LASTEXITCODE
if ($code -ne 0) {
	Write-Host "Failed to compile main.cpp (exit code $code)"
	if ($out) { $out | ForEach-Object { Write-Host $_ } }
	exit 1
}

Write-Host "Linking carico.exe..."
$out = & $GXX $mzobjs "$OBJ\main.o" -o "$BIN\carico.exe" -L"$LIB" -lcurl -static-libgcc -static-libstdc++ 2>&1
$code = $LASTEXITCODE
if ($code -ne 0) {
	Write-Host "Link failed (exit code $code)"
	if ($out) { $out | ForEach-Object { Write-Host $_ } }
	exit 1
}

Remove-Item "$OBJ" -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "Build successful: $BIN\carico.exe"

$curlDll = Get-ChildItem "$MSYS\bin\libcurl-*.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($curlDll) {
	Copy-Item $curlDll.FullName "$BIN\" -Force
	Write-Host "Copied $($curlDll.Name) to bin"
}

$caBundle = Get-ChildItem "$MSYS\etc\ssl\certs\ca-bundle.crt" -ErrorAction SilentlyContinue | Select-Object -First 1
if ($caBundle) {
	Copy-Item $caBundle.FullName "$BIN\cacert.pem" -Force
	Write-Host "Copied CA bundle to bin\cacert.pem"
}