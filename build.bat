@echo off
rem Versus - scene comparison harness (MSVC, x64)
rem Produces versus.exe next to this script.

setlocal

where cl >nul 2>nul
if errorlevel 1 (
    echo error: cl.exe not found. Run from a "x64 Native Tools Command Prompt".
    exit /b 1
)

if not exist obj mkdir obj

set CFLAGS=/nologo /std:c11 /O2 /W4 /WX- /Iinclude /D_CRT_SECURE_NO_WARNINGS
set SRCS=^src\simulation.c src\registry.c src\main.c^
 src\scenes\orbital_physics\catalog.c^
 src\scenes\orbital_physics\scene.c^
 src\scenes\orbital_physics\data_structures\kd_tree.c^
 src\scenes\orbital_physics\data_structures\spatial_hash.c^
 src\scenes\orbital_physics\data_structures\brute_force.c^
 src\scenes\cellular_biology\scene.c^
 src\scenes\cellular_biology\data_structures\frontier_dirty.c^
 src\scenes\cellular_biology\data_structures\tile_skipper.c^
 src\scenes\cellular_biology\data_structures\brute_grid.c^
 src\scenes\reaction_chemistry\scene.c^
 src\scenes\reaction_chemistry\data_structures\cell_list.c^
 src\scenes\reaction_chemistry\data_structures\sweep_prune.c^
 src\scenes\reaction_chemistry\data_structures\brute_force.c^
 src\gui\win32_ui.c

cl %CFLAGS% %SRCS% /Fe:versus.exe /link user32.lib gdi32.lib comctl32.lib
if errorlevel 1 exit /b 1

echo.
echo built versus.exe
endlocal
