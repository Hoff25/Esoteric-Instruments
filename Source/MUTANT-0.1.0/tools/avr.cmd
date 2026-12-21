@echo off
avr-g++ -std=gnu++17 -Wall -Wextra -Werror -Os -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -mmcu=attiny85 -DF_CPU=8000000UL platform/tiny.cpp -o build/tiny.elf -Wl,--gc-sections || exit /b 1
avr-size -C --mcu=attiny85 build/tiny.elf || exit /b 1
avr-size -A build/tiny.elf || exit /b 1
avr-objdump -d build/tiny.elf > build/tiny.asm || exit /b 1

