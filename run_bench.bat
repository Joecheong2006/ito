@echo off
rem Full ito benchmark run on Windows (cmd).  Usage: run_bench.bat
setlocal

set "B=build\bench\bin\Release\ito_bench.exe"
set REST=120
set MACHINE=win
rem Check Settings > Power mode is "Best performance" before running.
set MODE=best_performance

if not exist "%B%" (echo No binary at %B% & exit /b 1)

rem Refuse to run anything but a Release build (main() prints the warning).
"%B%" --benchmark_list_tests 2>&1 >nul | findstr /c:"WARNING: ito_bench" >nul && (echo ito_bench is not a Release build. Rebuild first. & exit /b 1)

rem BatteryStatus 2 = on AC power.
set BATT=
for /f %%s in ('powershell -NoProfile -Command "(Get-CimInstance Win32_Battery).BatteryStatus"') do set BATT=%%s
if not "%BATT%"=="2" (echo On battery. Plug in first. & exit /b 1)

for /f %%t in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd_HHmm"') do set TS=%%t
set "OUT=results\%MACHINE%_%TS%"
mkdir "%OUT%"

set OPTS=--benchmark_repetitions=5 --benchmark_report_aggregates_only=true --benchmark_out_format=json "--benchmark_context=machine=%MACHINE%,power=ac,mode=%MODE%"

echo Close other apps and leave the machine idle. Results -^> %OUT%
call :run 1 serial   "BM_(Serial|SerialLambda|ItersSerial)/"                 || exit /b 1
call :rest
call :run 2 parallel "BM_(ItersParallel|ParallelForIndex|ParallelForRange)/" || exit /b 1
call :rest
call :run 3 chunk    "BM_ChunkSweep/"                                        || exit /b 1
call :rest
call :run 4 uneven   "BM_Uneven/"                                            || exit /b 1
call :rest
call :run 5 scaling  "BM_Scaling/"                                           || exit /b 1
call :rest
call :run 6 jobs     "BM_(ThreadPerJob|Async|PoolSubmit|PoolEnqueue)"        || exit /b 1
echo Done: %OUT%
goto :eof

:run
echo == [%1/6] %2  %time%
"%B%" "--benchmark_filter=%~3" %OPTS% "--benchmark_out=%OUT%\%2.json"
exit /b %errorlevel%

:rest
echo resting %REST%s
timeout /t %REST% /nobreak >nul
exit /b 0
