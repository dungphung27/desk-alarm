#include "ds3231.hpp"
#if ENABLE_RTC
#include <cstdint>
#include "esp_log.h"
static i2c_master_dev_handle_t dev{};
static constexpr uint8_t ADDR=0x68;
static bool read_regs(uint8_t reg,uint8_t *out,size_t n) {
    return dev && i2c_master_transmit_receive(dev,&reg,1,out,n,100)==ESP_OK;
}
static bool write_regs(const uint8_t *buf,size_t n) {
    return dev && i2c_master_transmit(dev,buf,n,100)==ESP_OK;
}
static int bcd(uint8_t v) { return (v>>4)<=9 && (v&15)<=9 ? (v>>4)*10+(v&15) : -1; }
static uint8_t enc(int v) { return static_cast<uint8_t>((v/10)*16+v%10); }
static bool leap(int y) {return y%4==0 && (y%100!=0 || y%400==0);}
static int month_days(int y,int m) {static constexpr int d[]={31,28,31,30,31,30,31,31,30,31,30,31};return m>=1&&m<=12?d[m-1]+(m==2&&leap(y)):0;}
static int day_index(int y,int m,int d) {
    if(y<2000||y>2099||m<1||m>12||d<1||d>month_days(y,m))return -1;
    int n=d-1;for(int i=2000;i<y;i++)n+=365+leap(i);for(int i=1;i<m;i++)n+=month_days(y,i);return n;
}
void rtc_attach(i2c_master_bus_handle_t bus) {
    i2c_device_config_t cfg{};cfg.dev_addr_length=I2C_ADDR_BIT_LEN_7;cfg.device_address=ADDR;cfg.scl_speed_hz=100000;
    if(i2c_master_bus_add_device(bus,&cfg,&dev)!=ESP_OK){dev=nullptr;ESP_LOGE("RTC","Device registration failed");}
}
bool rtc_configure() {
    // EOSC=0, BBSQW=0, RS=00, INTCN=0, alarm interrupts off -> 1 Hz on VCC.
    const uint8_t c[]={0x0e,0x00};return write_regs(c,sizeof c);
}
int rtc_read(int &seconds,int &day) {
    uint8_t r[7],status;
    if(!read_regs(0,r,sizeof r)||!read_regs(0x0f,&status,1))return -1;
    if(status&0x80)return 0; // oscillator stop: do not silently accept invalid time
    int sec=bcd(r[0]&0x7f),min=bcd(r[1]&0x7f),hour;
    if(r[2]&0x40){int h=bcd(r[2]&0x1f);if(h<1||h>12)return 0;hour=h%12+((r[2]&0x20)?12:0);}else hour=bcd(r[2]&0x3f);
    int yr=bcd(r[6]);if(yr<0 || (r[5]&0x80))return 0; // supported calendar 2000-2099
    day=day_index(2000+yr,bcd(r[5]&0x1f),bcd(r[4]&0x3f));
    if(sec<0||sec>59||min<0||min>59||hour<0||hour>23||day<0)return 0;
    seconds=hour*3600+min*60+sec;return 1;
}
bool rtc_set(int seconds,int date) {
    int y=date/10000,m=date/100%100,d=date%100,day=day_index(y,m,d);
    if(day<0||seconds<0||seconds>=86400)return false;
    // 2000-01-01 Saturday, weekday convention Sunday=1.
    uint8_t r[]={0,enc(seconds%60),enc(seconds/60%60),enc(seconds/3600),static_cast<uint8_t>((day+6)%7+1),enc(d),enc(m),enc(y-2000)};
    if(!write_regs(r,sizeof r)||!rtc_configure())return false;
    uint8_t status;if(!read_regs(0x0f,&status,1))return false;
    const uint8_t clear[]={0x0f,static_cast<uint8_t>(status&~0x80)};
    return write_regs(clear,sizeof clear);
}
#endif
