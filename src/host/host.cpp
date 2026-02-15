#include <Arduino.h>
#include <LiquidCrystal.h>
#include <EEPROM.h>
#include "host.h"
#include "../basic/basic.h"
#include "../keyboard/keyboard.h"
#include "../utils/utils_ascii.h"
#include "../utils/utils_music.h"

#define INPUT_BUF_SIZE 128
static char inputLine[INPUT_BUF_SIZE];

extern LiquidCrystal lcd;

unsigned char screenBuffer[SCREEN_WIDTH * SCREEN_HEIGHT];
unsigned char lineDirty[SCREEN_HEIGHT];
int curX = 0, curY = 0;
char inputMode = 0;

#define HISTORY_SIZE 10
static char history[HISTORY_SIZE][INPUT_BUF_SIZE];
static int historyCount = 0;
static int historyIndex = -1;
static char savedInput[INPUT_BUF_SIZE];

char buzPin = 8;

const char bytesFreeStr[] PROGMEM = {161, 160, 169, 226, 32, 225, 162, 174, 161, 174, 164, 173, 174, 0};
bool ruMode = false;

struct RuMap {
    unsigned char eng;
    unsigned char rus;
    unsigned char lcd;
};
const RuMap ruMap[] = {
    // Нижний регистр
    {'q', 169, 185}, /* й */  {'w', 230, 229}, /* ц */  {'e', 227, 121}, /* у */
    {'r', 170, 186}, /* к */  {'t', 165, 101}, /* е */  {'y', 173, 189}, /* н */
    {'u', 163, 180}, /* г */  {'i', 232, 193}, /* ш */  {'o', 233, 230}, /* щ */
    {'p', 167, 183}, /* з */  {'a', 228, 228}, /* ф */  {'s', 235, 195}, /* ы */
    {'d', 162, 179}, /* в */  {'f', 160,  97}, /* а */  {'g', 175, 190}, /* п */
    {'h', 224, 112}, /* р */  {'j', 174, 111}, /* о */  {'k', 171, 187}, /* л */
    {'l', 164, 227}, /* д */  {'z', 239, 199}, /* я */  {'x', 231, 192}, /* ч */
    {'c', 225,  99}, /* с */  {'v', 172, 188}, /* м */  {'b', 168, 184}, /* и */
    {'n', 226, 191}, /* т */  {'m', 236, 196}, /* ь */  {',', 161, 178}, /* б */
    {'.', 238, 198}, /* ю */  {'7', 229, 120}, /* х */  {'8', 234, 194}, /* ъ */
    {'9', 166, 182}, /* ж */  {'0', 237, 197}, /* э */
    // Верхний регистр
    {'Q', 137, 166}, /* Й */  {'W', 150, 225}, /* Ц */  {'E', 147, 169}, /* У */
    {'R', 138,  75}, /* К */  {'T', 133,  69}, /* Е */  {'Y', 141,  72}, /* Н */
    {'U', 131, 161}, /* Г */  {'I', 152, 172}, /* Ш */  {'O', 153, 226}, /* Щ */
    {'P', 135, 164}, /* З */  {'A', 148, 170}, /* Ф */  {'S', 155, 174}, /* Ы */
    {'D', 130,  66}, /* В */  {'F', 128,  65}, /* А */  {'G', 143, 168}, /* П */
    {'H', 144,  80}, /* Р */  {'J', 142,  79}, /* О */  {'K', 139, 167}, /* Л */
    {'L', 132, 224}, /* Д */  {'Z', 159, 177}, /* Я */  {'X', 151, 171}, /* Ч */
    {'C', 145,  67}, /* С */  {'V', 140,  77}, /* М */  {'B', 136, 165}, /* И */
    {'N', 146,  84}, /* Т */  {'M', 156,  98}, /* Ь */  {'<', 129, 160}, /* Б */
    {'>', 158, 176}, /* Ю */  {'&', 149,  88}, /* Х */  {'*', 154, 173}, /* Ъ */
    {'(', 134, 163}, /* Ж */  {')', 157, 175}, /* Э */ 
};

const unsigned char KEY_ENTER = '\r';
const unsigned char KEY_DOWN = 182;
const unsigned char KEY_UP = 181;

void host_init(int buzzerPin) {
    buzPin = buzzerPin;
    lcd.clear();
    memset(screenBuffer, ' ', sizeof(screenBuffer));
    memset(lineDirty, 1, SCREEN_HEIGHT);
    curX = curY = 0;
    if (buzPin)
        pinMode(buzPin, OUTPUT);
}

void host_startupTone() {
    if (!buzPin) return;
    for (int i=1; i<=2; i++) {
        for (int j=0; j<50*i; j++) {
            digitalWrite(buzPin, HIGH);
            delay(3-i);
            digitalWrite(buzPin, LOW);
            delay(3-i);
        }
        delay(100);
    }    
}

unsigned char mapLayout(unsigned char c) {
    if (!ruMode) return c;

    for (auto &m : ruMap) {
        if (c == m.eng)
            return m.rus;
    }
    return c;
}

unsigned char mapLcdChar(unsigned char c) {
    if (c <= 127)
        return c;
    for (auto &m : ruMap) {
        if (c == m.rus)
            return m.lcd;
    }
    return c;
}

void host_cls() {
    memset(screenBuffer, ' ', sizeof(screenBuffer));
    memset(lineDirty, 1, SCREEN_HEIGHT);
    curX = curY = 0;
    lcd.clear();
}

void host_moveCursor(int x, int y) {
    curX = constrain(x, 0, SCREEN_WIDTH - 1);
    curY = constrain(y, 0, SCREEN_HEIGHT - 1);
}

void scrollBuffer() {
    memmove(screenBuffer,
            screenBuffer + SCREEN_WIDTH,
            SCREEN_WIDTH * (SCREEN_HEIGHT - 1));
    memset(screenBuffer + SCREEN_WIDTH * (SCREEN_HEIGHT - 1),
           ' ', SCREEN_WIDTH);
    memset(lineDirty, 1, SCREEN_HEIGHT);
    curY--;
}

void host_showBuffer() {
    for (int y = 0; y < SCREEN_HEIGHT; y++) {
        if (lineDirty[y] || (inputMode && y == curY)) {
            lcd.setCursor(0, y);
            for (int x = 0; x < SCREEN_WIDTH; x++) {
                unsigned char c = screenBuffer[y * SCREEN_WIDTH + x];
                if (c < 32)
                  c = ' ';
                c = mapLcdChar(c);
                lcd.write(c);
            }
            lineDirty[y] = 0;
        }
    }
}

void host_outputChar(char c) {
    int pos = curY * SCREEN_WIDTH + curX;
    screenBuffer[pos] = c;
    lineDirty[curY] = 1;

    curX++;
    if (curX >= SCREEN_WIDTH) {
        curX = 0;
        curY++;
        if (curY >= SCREEN_HEIGHT) {
            scrollBuffer();
            curY = SCREEN_HEIGHT - 1;
        }
    }
}

void host_outputString(char *str) {
    while (*str)
        host_outputChar(*str++);
}

void host_newLine() {
    curX = 0;
    curY++;
    if (curY >= SCREEN_HEIGHT)
        scrollBuffer();
    memset(screenBuffer + curY * SCREEN_WIDTH, ' ', SCREEN_WIDTH);
    lineDirty[curY] = 1;
}

void switchLayout() {
    ruMode = !ruMode;
    lcd.setCursor(SCREEN_WIDTH - 3, 0);
    if (ruMode) {
        lcd.write(146); lcd.write('P'); lcd.write(169);
    } else {
        lcd.write(147); lcd.write('E'); lcd.write('N');
    }
}   

void addToHistory(const char *cmd) {
    if (!cmd || strlen(cmd) == 0) return;
    
    if (historyCount > 0 && strcmp(cmd, history[historyCount - 1]) == 0)
        return;
    
    int idx = historyCount % HISTORY_SIZE;
    strncpy(history[idx], cmd, INPUT_BUF_SIZE - 1);
    history[idx][INPUT_BUF_SIZE - 1] = 0;
    
    if (historyCount < HISTORY_SIZE) 
        historyCount++;
    
    historyIndex = -1;
}


char *host_readLine() {
    inputMode = 1;
    lcd.cursor();
    lcd.blink();

    if (curX != 0)
        host_newLine();

    lcd.setCursor(curX, curY);

    int inputLen = 0;
    inputLine[0] = 0;
    historyIndex = -1;

    while (1) {
        unsigned char c = readKey();
        if (!c) continue;

        if (c == KEY_UP && historyCount > 0) {
            if (historyIndex == -1) {
                strncpy(savedInput, inputLine, INPUT_BUF_SIZE - 1);
                savedInput[INPUT_BUF_SIZE - 1] = 0;
            }
            if (historyIndex < historyCount - 1) {
                historyIndex++;
                int histPos = (historyCount - 1 - historyIndex) % HISTORY_SIZE;
                strncpy(inputLine, history[histPos], INPUT_BUF_SIZE - 1);
                inputLine[INPUT_BUF_SIZE - 1] = 0;
                inputLen = strlen(inputLine);
                
                memset(screenBuffer + curY * SCREEN_WIDTH, ' ', SCREEN_WIDTH);
                for (int i = 0; i < inputLen && i < SCREEN_WIDTH; i++) {
                    screenBuffer[curY * SCREEN_WIDTH + i] = inputLine[i];
                }
                curX = min(inputLen, SCREEN_WIDTH - 1);
                lineDirty[curY] = 1;
                host_showBuffer();
                lcd.setCursor(curX, curY);
            }
            continue;
        }

        if (c == KEY_DOWN) {
            if (historyIndex > 0) {
                historyIndex--;
                int histPos = (historyCount - 1 - historyIndex) % HISTORY_SIZE;
                strncpy(inputLine, history[histPos], INPUT_BUF_SIZE - 1);
                inputLine[INPUT_BUF_SIZE - 1] = 0;
                inputLen = strlen(inputLine);
            } else if (historyIndex == 0) {
                historyIndex = -1;
                strncpy(inputLine, savedInput, INPUT_BUF_SIZE - 1);
                inputLine[INPUT_BUF_SIZE - 1] = 0;
                inputLen = strlen(inputLine);
            } else {
                continue;
            }
            
            memset(screenBuffer + curY * SCREEN_WIDTH, ' ', SCREEN_WIDTH);
            for (int i = 0; i < inputLen && i < SCREEN_WIDTH; i++) {
                screenBuffer[curY * SCREEN_WIDTH + i] = inputLine[i];
            }
            curX = min(inputLen, SCREEN_WIDTH - 1);
            lineDirty[curY] = 1;
            host_showBuffer();
            lcd.setCursor(curX, curY);
            continue;
        }

        if (c == KEY_ENTER) {
            if (inputLen > 0) {
                addToHistory(inputLine);
            }
            host_showBuffer();
            break;
        }

        // Переключение языка FN + пробел
        if ((int)c == 175) {
            switchLayout();
            host_showBuffer();
            continue;
        }
        // Показать таблицу ASCII FN + 1
        if ((int)c == 129) {
            showAscii();
            continue;
        }
        // Покать таблицу нот FN + 2
        if ((int)c == 130) {
            musicPlayer();
            continue;
        }

        // BACKSPACE
        if ((c == 0x08 || c == 0x7F)) {
            historyIndex = -1;
            if (inputLen > 0) {
                inputLen--;
                if (curX > 0) {
                    curX--;
                } else if (curY > 0) {
                    curY--;
                    curX = SCREEN_WIDTH - 1;
                }
                screenBuffer[curY * SCREEN_WIDTH + curX] = ' ';
                inputLine[inputLen] = 0;
            }
            host_showBuffer();
            lcd.setCursor(curX, curY);
            continue;
        }

        // ПЕЧАТАЕМЫЕ СИМВОЛЫ
        if (c >= 32 && c <= 126 && inputLen < INPUT_BUF_SIZE - 1) {
            historyIndex = -1;
            c = mapLayout(c);
            inputLine[inputLen++] = c;
            inputLine[inputLen] = 0;
            screenBuffer[curY * SCREEN_WIDTH + curX] = c;
            curX++;
            if (curX >= SCREEN_WIDTH) {
                curX = 0;
                curY++;
                if (curY >= SCREEN_HEIGHT) {
                    scrollBuffer();
                    curY = SCREEN_HEIGHT - 1;
                }
            }
            host_showBuffer();
            lcd.setCursor(curX, curY);
            continue;
        }
    }

    inputLine[inputLen] = 0;
    inputMode = 0;
    lcd.noCursor();
    lcd.noBlink();
    host_showBuffer();

    return inputLine;
}

char host_getKey() {
    char c = readKey();
    if (c >= 32 && c <= 126)
        return c;
    return 0;
}

bool host_ESCPressed() {
    char c = readKey();
    return (c == 0x1B);
}

int host_outputInt(long num) {
    char buf[16];
    ltoa(num, buf, 10);
    host_outputString(buf);
    return strlen(buf);
}

void host_outputFloat(float f) {
    char buf[16];
    dtostrf(f, 1, 3, buf);
    host_outputString(buf);
}

void host_outputFreeMem(unsigned int val) {
    host_newLine();
    host_outputInt(val);
    host_outputChar(' ');
    host_outputProgMemString(bytesFreeStr);
}

void host_saveProgram(bool autoexec) {
    EEPROM.write(0, autoexec ? MAGIC_AUTORUN_NUMBER : 0x00);
    EEPROM.write(1, sysPROGEND & 0xFF);
    EEPROM.write(2, (sysPROGEND >> 8) & 0xFF);
    for (int i = 0; i < sysPROGEND; i++)
        EEPROM.write(3 + i, mem[i]);
}

void host_loadProgram() {
    sysPROGEND = EEPROM.read(1) | (EEPROM.read(2) << 8);
    for (int i = 0; i < sysPROGEND; i++)
        mem[i] = EEPROM.read(i + 3);
}

char *host_floatToStr(float f, char *buf) {
    float a = fabs(f);

    if (f == 0.0f) {
        buf[0] = '0';
        buf[1] = 0;
    }
    else if (a < 0.0001 || a > 1000000) {
        // научная нотация
        dtostre(f, buf, 6, 0);
    }
    else {
        int decPos = 7 - (int)(floor(log10(a)) + 1.0f);
        if (decPos < 0) decPos = 0;
        dtostrf(f, 1, decPos, buf);

        // убрать хвостовые нули
        char *p = buf;
        while (*p) p++;
        p--;
        while (*p == '0') *p-- = 0;
        if (*p == '.') *p = 0;
    }
    return buf;
}

void host_outputProgMemString(const char *p) {
    while (1) {
        unsigned char c = pgm_read_byte(p++);
        if (c == 0) break;
        host_outputChar(c);
    }
}

void host_sleep(long ms) {
    delay(ms);
}

void host_digitalWrite(int pin, int state) {
    digitalWrite(pin, state ? HIGH : LOW);
}

int host_digitalRead(int pin) {
    return digitalRead(pin);
}

int host_analogRead(int pin) {
    return analogRead(pin);
}

void host_pinMode(int pin, int mode) {
    pinMode(pin, mode);
}

void host_play(char *str) {
    play(str);
}