// Compile-only ATtiny85 fit study. No pin protection, fuse programming or flashing here.
// 8 MHz target. PB1 audio PWM, PB3 conditioned clock, PB4/ADC2 bank.
// PB0 SDA and PB2 SCL are reserved for a 128x32 SSD1306. No framebuffer.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include "../core/voice.h"
#include "../build/small.h"

static Voice voice;
static volatile uint8_t selected=0;
static uint8_t current=255;
static int offset=0;
static uint8_t previous=0;

ISR(TIMER0_COMPA_vect){
    const uint8_t id=selected;
    const uint8_t edge=PINB&_BV(PB3);
    if(id!=current){
        current=id;
        voice.active=false;
        voice.mode=id<2 ? 0 : id<8 ? 1 : 2;
        offset=id<2 ? id*1024 : id<8 ? 2048+(id-2)*256 : 3584+(id-8)*238;
        voice.end=id<2 ? 1024 : id<8 ? 256 : 238;
        voice.loop=id>=2;
        voice.wrap=voice.mode==1 ? 34 : 0;
        voice.inc=512;
        voice.step=16384;
    }
    if(edge && !previous)strike(voice);
    previous=edge;
    OCR1A=uint8_t(128+tick(voice,mini,offset));
}

constexpr uint8_t SDA=_BV(PB0),SCL=_BV(PB2);
static void low(uint8_t mask){DDRB|=mask;}
static void release(uint8_t mask){DDRB &= uint8_t(~mask);}
static void scl(){_delay_us(2);release(SCL);_delay_us(3);low(SCL);}
static void put(uint8_t b){
    for(uint8_t i=0;i<8;i++){
        if(b&128)release(SDA);else low(SDA);
        scl();b<<=1;
    }
    release(SDA);scl(); // write-only study, no ACK verification
}
static void begin(uint8_t ctrl){release(SDA|SCL);_delay_us(4);low(SDA);_delay_us(4);low(SCL);put(0x78);put(ctrl);}
static void end(){low(SDA);release(SCL);_delay_us(4);release(SDA);}
static void home(uint8_t page){
    begin(0);put(0xb0|page);put(0);put(0x10);end();
}
static const uint8_t digits[][5] PROGMEM={
    {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},
    {24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,41,30},{62,65,73,73,122},{127,2,12,2,127},{126,9,9,9,126}
};
static void glyph(uint8_t i){for(uint8_t j=0;j<5;j++)put(pgm_read_byte(&digits[i][j]));put(0);put(0);}
static void oled(){
    static const uint8_t init[] PROGMEM={0xae,0xd5,0x80,0xa8,31,0xd3,0,0x40,0x8d,0x14,0x20,2,0xa1,0xc8,0xda,2,0x81,100,0xa4,0xa6,0xaf};
    begin(0);for(uint8_t i=0;i<sizeof(init);i++)put(pgm_read_byte(init+i));end();
    for(uint8_t p=0;p<4;p++){home(p);begin(64);for(uint8_t i=0;i<128;i++)put(0);end();}
}
int main(){
    DDRB=_BV(PB1);
    OCR1C=255;OCR1A=128;TCCR1=_BV(PWM1A)|_BV(COM1A1)|_BV(CS10);
    TCCR0A=_BV(WGM01);OCR0A=60;TCCR0B=_BV(CS01);TIMSK=_BV(OCIE0A);
    ADMUX=2;ADCSRA=_BV(ADEN)|_BV(ADPS2)|_BV(ADPS1);
    sei();_delay_ms(80);oled();
    uint8_t last=255;
    for(;;){
        ADCSRA|=_BV(ADSC);while(ADCSRA&_BV(ADSC)){}
        const uint8_t k=uint16_t(ADC*14u)>>10;
        if(k!=last){
            selected=k;last=k;
            home(1);begin(64);
            glyph(k<2?10:k<8?11:12);glyph(0);glyph(k<2?k+1:k<8?k-1:k-7);
            end();
            home(2);begin(64);
            for(uint8_t i=0;i<14;i++){for(uint8_t col=0;col<7;col++)put(i==k?126:24);put(0);put(0);}
            end();
        }
        _delay_ms(25);
    }
}
