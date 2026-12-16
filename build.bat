@echo off
setlocal
cd /d "%~dp0"
if not defined TCC set TCC=C:\tcc-win\tcc.exe
set FLAGS=-Wall -Werror
set CORE=src\syntax\parser.c src\eval\eval.c src\eval\value.c src\eval\library.c src\eval\format.c src\eval\run.c src\eval\decimal.c src\eval\complex.c src\eval\matrix.c src\eval\files.c src\math\builtins.c src\math\numeric.c

findstr /s /i /c:"windows.h" src\syntax\*.c src\syntax\*.h src\eval\*.c src\eval\*.h src\math\*.c src\math\*.h && (
    echo core code must not include windows.h
    exit /b 1
)
if not exist build mkdir build
if not exist build\lib mkdir build\lib
copy /y lib\*.calc build\lib >nul || exit /b 1
"%TCC%" %FLAGS% %CORE% tests\runner.c -o build\runner.exe || exit /b 1
"%TCC%" %FLAGS% %CORE% tests\plot_test.c -o build\plot_test.exe || exit /b 1
"%TCC%" %FLAGS% %CORE% src\engine\engine.c src\ui\main.c src\ui\plot.c src\ui\editor.c src\ui\text.c src\ui\theme.c src\ui\d2d1.def src\ui\dwrite.def src\ui\comdlg32.def src\ui\shell32.def src\ui\dwmapi.def src\ui\uxtheme.def src\ui\advapi32.def src\ui\user32_extra.def -luser32 -lgdi32 -o build\sci-calc.exe || exit /b 1

if not "%1"=="test" exit /b 0
set FAILED=0
build\plot_test.exe || set FAILED=1
for %%f in (tests\*.calc) do build\runner.exe %%f || set FAILED=1
exit /b %FAILED%
