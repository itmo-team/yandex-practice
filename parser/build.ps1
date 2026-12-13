# Останавливать скрипт сразу, если любая команда завершится с ошибкой
$ErrorActionPreference = "Stop"

# Создать папку build/, если её ещё нет (-Force не ругается, если уже есть)
New-Item -ItemType Directory -Force -Path "build" | Out-Null

# Скомпилировать основной парсер (src/main.cpp) в build/parser.exe
g++ -std=c++17 -O2 -Wall -Wextra src/main.cpp -o build/parser.exe
Write-Host "OK: build\parser.exe" -ForegroundColor Green

# Если временный модуль temp/ ещё не удалён — скомпилировать и его
if (Test-Path "temp/temp_normalizer.cpp") {
    g++ -std=c++17 -O2 -Wall -Wextra temp/temp_normalizer.cpp -o build/temp_normalizer.exe
    Write-Host "OK: build\temp_normalizer.exe (временный модуль temp)" -ForegroundColor Yellow
}