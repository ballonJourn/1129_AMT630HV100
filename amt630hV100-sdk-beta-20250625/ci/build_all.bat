@echo off
setlocal enabledelayedexpansion
rem ============================================================
rem build_all.bat - AMT630HV100 IAR command line build chain
rem
rem Default: build MAIN project (amt630hv100.ewp / config AWTK) only.
rem The AWTK library (awtk.ewp / config library) is NOT built by default.
rem The main project links the prebuilt lib\awtk\awtk_rgb565.a, so awtk is
rem only needed after its sources change -- and a full awtk build takes
rem minutes. Build it explicitly with mode "awtk" or argument "awtk".
rem
rem Usage:
rem   ci\build_all.bat              main project only          (default)
rem   ci\build_all.bat all          boot(AMTLDR+stepldr) + main
rem   ci\build_all.bat awtk         awtk lib (incremental) + main
rem   ci\build_all.bat all awtk     boot + awtk + main
rem   ci\build_all.bat clean        clean every project
rem   ci\build_all.bat <mode> make  incremental build of main project
rem                                 (appended arg "make")
rem
rem Examples:
rem   ci\build_all.bat              daily build: main project only
rem   ci\build_all.bat all          full package build (no awtk)
rem   ci\build_all.bat awtk         after touching awtk sources
rem   ci\build_all.bat all awtk make   full package, incremental
rem
rem Artifacts:
rem   main : amt630hv100-freertos\proj\AWTK\Exe\amt630hv100.bin
rem   awtk : amt630hv100-freertos\lib\awtk\  (awtk_rgb565.a etc.)
rem   boot : AMTLDR built twice from one project via config-defined purpose
rem          macro (Entry.c):
rem            config AMT630Hv100 (AMTLDR_PURPOSE_SD_UPDATE)       -> AMTLDR.bin
rem            config SPILDR      (AMTLDR_PURPOSE_SPIFLASH_LOADER) -> spildr.bin
rem          stepldr Debug -> stepldr.bin (Release intermediates are git-ignored)
rem          All three bootloaders are deployed to DEPLOY_DIR.
rem          Fallback: if a bootloader was not built, an existing deployed
rem          copy in DEPLOY_DIR is kept and marked [WARN] ... may be stale,
rem          instead of failing the whole build.
rem
rem NOTE: keep this file ASCII only. cmd.exe reads batch files in
rem       the ANSI codepage (GBK); UTF-8 Chinese text corrupts it.
rem ============================================================

rem ============================================================
rem Toolchain / output path resolution (portable across machines)
rem   Priority:  env var  >  ci\build_local.bat  >  auto-detect  >  default
rem     IAR_BUILD_EXE   : full path of IarBuild.exe
rem     HCN_DEPLOY_DIR  : folder for update.bin / bootloader bins
rem   Create ci\build_local.bat (machine-local, git-ignored) to pin them:
rem     set "IARB=D:\software\IAR8.31\common\bin\IarBuild.exe"
rem     set "DEPLOY_DIR=D:\out\jiqi-hmi-update"
rem   Default DEPLOY_DIR is <SDK>\update\soc (created if missing).
rem ============================================================
set "SDK=%~dp0.."
set "FT=%SDK%\amt630hv100-freertos"
set "CI=%~dp0"

if exist "%CI%build_local.bat" (
    echo [cfg] machine-local settings: ci\build_local.bat
    call "%CI%build_local.bat"
)

if not defined IARB if defined IAR_BUILD_EXE set "IARB=%IAR_BUILD_EXE%"
if not defined IARB call :find_iar

if not defined DEPLOY_DIR if defined HCN_DEPLOY_DIR set "DEPLOY_DIR=%HCN_DEPLOY_DIR%"
if not defined DEPLOY_DIR set "DEPLOY_DIR=%SDK%\update\soc"
if not exist "%DEPLOY_DIR%" mkdir "%DEPLOY_DIR%"

if not defined IARB (
    echo.
    echo [ERROR] IarBuild.exe not found.
    echo   searched: IAR_BUILD_EXE env var, ci\build_local.bat,
    echo             registry [IAR Embedded Workbench], common disk paths
    echo.
    echo   fix - either set an environment variable:
    echo       set IAR_BUILD_EXE=D:\software\IAR8.31\common\bin\IarBuild.exe
    echo   or create ci\build_local.bat containing:
    echo       set "IARB=D:\software\IAR8.31\common\bin\IarBuild.exe"
    echo       set "DEPLOY_DIR=D:\out\jiqi-hmi-update"
    echo.
    exit /b 1
)
if not exist "%IARB%" (
    echo [ERROR] IarBuild.exe not found: %IARB%
    exit /b 1
)
if not exist "%FT%\proj\amt630hv100.ewp" (
    echo [ERROR] project not found: %FT%\proj\amt630hv100.ewp
    exit /b 1
)

echo [cfg] IarBuild : %IARB%
echo [cfg] deploy   : %DEPLOY_DIR%

set "MODE=%~1"
if "%MODE%"=="" set "MODE=main"
set "ACTION=-build"
set "WITH_AWTK=0"
if /i "%MODE%"=="make" (set "MODE=main" & set "ACTION=-make")
rem awtk lib is opt-in: mode "awtk", or extra argument "awtk" anywhere
if /i "%MODE%"=="awtk" set "WITH_AWTK=1"
if /i "%~2"=="awtk" set "WITH_AWTK=1"
if /i "%~3"=="awtk" set "WITH_AWTK=1"
if /i "%~2"=="make" set "ACTION=-make"
if /i "%~3"=="make" set "ACTION=-make"
if /i "%MODE%"=="clean" set "ACTION=-clean"

set ERR=0
set STEPS=0

if /i "%MODE%"=="clean" goto :clean

rem ---------- awtk lib: opt-in only (mode "awtk" or arg "awtk") ----------
rem Not built by default; the main project links prebuilt awtk_rgb565.a.
if "%WITH_AWTK%"=="0" goto :main
set /a STEPS+=1
echo.
echo ======== [%STEPS%] awtk (library, incremental) ========
call "%IARB%" "%FT%\proj\awtk.ewp" -make library -log warnings
if errorlevel 1 (echo [FAILED] awtk & set ERR=1 & goto :end)

:main
set /a STEPS+=1
echo.
echo ======== [%STEPS%] amt630hv100 (%ACTION:~1%) ========
call "%IARB%" "%FT%\proj\amt630hv100.ewp" %ACTION% AWTK -log warnings
if errorlevel 1 (echo [FAILED] amt630hv100 & set ERR=1 & goto :end)

if /i "%MODE%"=="all" goto :boot
goto :package

:boot
set /a STEPS+=1
echo.
echo ======== [%STEPS%] AMTLDR (AMT630Hv100: SD update -^> AMTLDR.bin) ========
call "%IARB%" "%FT%\app\hcn\boot\AMTLDR\AMTLDR.ewp" %ACTION% AMT630Hv100 -log warnings
if errorlevel 1 (echo [FAILED] AMTLDR & set ERR=1 & goto :end)

set /a STEPS+=1
echo.
echo ======== [%STEPS%] AMTLDR (SPILDR: spi flash loader -^> spildr.bin) ========
call "%IARB%" "%FT%\app\hcn\boot\AMTLDR\AMTLDR.ewp" %ACTION% SPILDR -log warnings
if errorlevel 1 (echo [FAILED] AMTLDR SPILDR & set ERR=1 & goto :end)

set /a STEPS+=1
echo.
echo ======== [%STEPS%] stepldr (Debug) ========
call "%IARB%" "%FT%\app\hcn\boot\STEPLDR\stepldr.ewp" %ACTION% Debug -log warnings
if errorlevel 1 (echo [FAILED] stepldr & set ERR=1 & goto :end)

:package
if /i "%ACTION%"=="-clean" goto :end
set "MAIN_BIN=%FT%\proj\AWTK\Exe\amt630hv100.bin"
set "BOOT_DIR=%FT%\app\hcn\boot"
set "BOOTANIM=%SDK%\update\soc\bootanim.bin"
set "ROM_BIN=%FT%\app\hcn\ui\HCN_DC001\res\rom.bin"
echo.
echo ======== artifacts ========
if exist "%MAIN_BIN%" (
    echo [OK] %MAIN_BIN%
) else (
    echo [WARN] main bin not found: %MAIN_BIN%
    set ERR=1
)

rem ------- synthesize update.bin (UPDF package: app + bootanim + rom) -------
rem Format-compatible replacement for GUI packaging tool V2.8,
rem verified byte-identical (see ci\make_update_bin.py header comment).
if not exist "%BOOTANIM%" (echo [WARN] bootanim.bin not found: %BOOTANIM% & set ERR=1 & goto :deploy)
if not exist "%ROM_BIN%" (echo [WARN] rom.bin not found: %ROM_BIN% & set ERR=1 & goto :deploy)
echo ======== package update.bin ========
python "%SDK%\ci\make_update_bin.py" "%MAIN_BIN%" "%BOOTANIM%" "%ROM_BIN%" "%DEPLOY_DIR%\update.bin" --product QIJI
if errorlevel 1 (echo [FAILED] make update.bin & set ERR=1 & goto :deploy)
echo [OK] %DEPLOY_DIR%\update.bin

rem ------- test variant: byte-identical package except product_id=0x11111111
rem ------- (TEST code, released with the official package for test flashing).
rem ------- Output: <SDK>\update\product_id_test\update.bin
set "TEST_PKG_DIR=%SDK%\update\product_id_test"
if not exist "%TEST_PKG_DIR%" mkdir "%TEST_PKG_DIR%"
python "%SDK%\ci\make_update_bin.py" "%MAIN_BIN%" "%BOOTANIM%" "%ROM_BIN%" "%TEST_PKG_DIR%\update.bin" --product TEST
if errorlevel 1 (echo [FAILED] make test update.bin & set ERR=1 & goto :deploy)
echo [OK] %TEST_PKG_DIR%\update.bin

:deploy
if not exist "%MAIN_BIN%" goto :bootbins
if not exist "%DEPLOY_DIR%" mkdir "%DEPLOY_DIR%"
copy /y "%MAIN_BIN%" "%DEPLOY_DIR%\amt630hv100.bin" >nul
echo [OK] %DEPLOY_DIR%\amt630hv100.bin

:bootbins

rem ------- deploy bootloaders to %DEPLOY_DIR% (SD update: AMTLDR.bin,
rem ------- spi flash loader: spildr.bin, second-stage: stepldr.bin) -------
if not exist "%DEPLOY_DIR%" mkdir "%DEPLOY_DIR%"

set "BOOT_BIN=%BOOT_DIR%\AMTLDR\AMT630Hv100\Exe\AMTLDR.bin"
if exist "%BOOT_BIN%" (
    copy /y "%BOOT_BIN%" "%DEPLOY_DIR%\AMTLDR.bin" >nul
    echo [OK] %DEPLOY_DIR%\AMTLDR.bin
) else if exist "%DEPLOY_DIR%\AMTLDR.bin" (
    echo [WARN] AMTLDR.bin not built, using existing deployed copy - may be stale
    echo [OK] %DEPLOY_DIR%\AMTLDR.bin
) else (
    echo [WARN] AMTLDR.bin not found: %BOOT_BIN%
    set ERR=1
)

set "SPI_BIN=%BOOT_DIR%\AMTLDR\SPILDR\Exe\spildr.bin"
if exist "%SPI_BIN%" (
    copy /y "%SPI_BIN%" "%DEPLOY_DIR%\spildr.bin" >nul
    echo [OK] %DEPLOY_DIR%\spildr.bin
) else if exist "%DEPLOY_DIR%\spildr.bin" (
    echo [WARN] spildr.bin not built, using existing deployed copy - may be stale
    echo [OK] %DEPLOY_DIR%\spildr.bin
) else (
    echo [WARN] spildr.bin not found: %SPI_BIN%
    set ERR=1
)

set "STEP_BIN=%BOOT_DIR%\STEPLDR\Debug\Exe\stepldr.bin"
if exist "%STEP_BIN%" (
    copy /y "%STEP_BIN%" "%DEPLOY_DIR%\stepldr.bin" >nul
    echo [OK] %DEPLOY_DIR%\stepldr.bin
) else if exist "%DEPLOY_DIR%\stepldr.bin" (
    echo [WARN] stepldr.bin not built, using existing deployed copy - may be stale
    echo [OK] %DEPLOY_DIR%\stepldr.bin
) else (
    echo [WARN] stepldr.bin not found: %STEP_BIN%
    set ERR=1
)
goto :end

:clean
echo.
echo ======== clean awtk (library) ========
call "%IARB%" "%FT%\proj\awtk.ewp" -clean library -log warnings
echo.
echo ======== clean amt630hv100 (AWTK) ========
call "%IARB%" "%FT%\proj\amt630hv100.ewp" -clean AWTK -log warnings
echo.
echo ======== clean AMTLDR (AMT630Hv100) ========
call "%IARB%" "%FT%\app\hcn\boot\AMTLDR\AMTLDR.ewp" -clean AMT630Hv100 -log warnings
echo.
echo ======== clean AMTLDR (SPILDR) ========
call "%IARB%" "%FT%\app\hcn\boot\AMTLDR\AMTLDR.ewp" -clean SPILDR -log warnings
echo.
echo ======== clean stepldr (Debug) ========
call "%IARB%" "%FT%\app\hcn\boot\STEPLDR\stepldr.ewp" -clean Debug -log warnings

:end
echo.
if %ERR%==0 (
    echo ======== BUILD OK ========
) else (
    echo ======== BUILD FAILED ========
)
exit /b %ERR%

rem ------------------------------------------------------------
rem :find_iar - locate IarBuild.exe, sets IARB (only called when unset)
rem   1) registry: uninstall entry "IAR Embedded Workbench" -> InstallLocation
rem   2) disk scan: common install roots x ("Embedded Workbench*" | "IAR*")
rem NOTE: if several IAR versions are installed the first hit wins --
rem       pin the wanted one in ci\build_local.bat instead.
rem ------------------------------------------------------------
:find_iar
set "IARB="

for /f "tokens=2,*" %%a in ('reg query "HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall" /s /f "IAR Embedded Workbench" 2^>nul ^| findstr /i "InstallLocation"') do (
    if not defined IARB if exist "%%b\common\bin\IarBuild.exe" set "IARB=%%b\common\bin\IarBuild.exe"
)
if defined IARB goto :eof

for %%D in (C D E F G H I J K) do (
    if exist "%%D:\" (
        for %%R in (
            "%%D:\Program Files\IAR Systems"
            "%%D:\Program Files (x86)\IAR Systems"
            "%%D:\IAR Systems"
            "%%D:\IAR"
            "%%D:\software"
            "%%D:\Program Files"
            "%%D:\Program Files (x86)"
        ) do (
            if exist "%%~R\" (
                for /d %%W in ("%%~R\Embedded Workbench*") do (
                    if not defined IARB if exist "%%~W\common\bin\IarBuild.exe" set "IARB=%%~W\common\bin\IarBuild.exe"
                )
                for /d %%W in ("%%~R\IAR*") do (
                    if not defined IARB if exist "%%~W\common\bin\IarBuild.exe" set "IARB=%%~W\common\bin\IarBuild.exe"
                )
            )
        )
    )
)
goto :eof
