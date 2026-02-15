#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal.h>

#include "src/basic/basic.h"
#include "src/host/host.h"

#define BUZZER_PIN    8

LiquidCrystal lcd(7, 6, 5, 4, 3, 2);

static unsigned char inputBuf[64];
unsigned char mem[MEMORY_SIZE];
#define TOKEN_BUF_SIZE    64
unsigned char tokenBuf[TOKEN_BUF_SIZE];
char autorun = 0;

int freeRam() {
    extern int __heap_start, *__brkval;
    int v;
    return (int)&v - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

void setup() {
    Wire.begin();

    lcd.begin(20, 4);
    lcd.clear();

    host_init(BUZZER_PIN);

    unsigned char initMessage[] = {157, 130, 140, 32, 163, 174, 226, 174, 162, 0};
    host_outputString(initMessage);
    host_outputFreeMem(freeRam());
    host_showBuffer();
    reset();

    host_startupTone();
}

void loop() {
    int ret = ERROR_NONE;

    if (!autorun) {
        char *input = host_readLine();
        if (input[0] == '?' && input[1] == 0) {
            host_outputFreeMem(sysVARSTART - sysPROGEND);
            host_showBuffer();
            return;
        }
        ret = tokenize((unsigned char*)input, tokenBuf, TOKEN_BUF_SIZE);
    }
    else {
        host_loadProgram();
        tokenBuf[0] = TOKEN_RUN;
        tokenBuf[1] = 0;
        autorun = 0;
    }
    if (ret == ERROR_NONE) {
        host_newLine();
        ret = processInput(tokenBuf);
        host_showBuffer();
    }
    if (ret != ERROR_NONE) {
        if (lineNumber !=0) {
            host_outputInt(lineNumber);
            host_outputChar('-');
        }
        host_outputProgMemString((char *)pgm_read_word(&(errorTable[ret])));
        host_newLine();
        host_showBuffer();
    }
}