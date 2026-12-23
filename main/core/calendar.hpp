#pragma once
// DS3231 calendar convention: day 0 = 2000-01-01, range 2000..2099.
namespace calendar {
constexpr bool leap(int y) { return y%4==0 && (y%100!=0 || y%400==0); }
inline int month_days(int y,int m) {
    static constexpr int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return m>=1 && m<=12 ? days[m-1]+(m==2 && leap(y)) : 0;
}
constexpr int day_count=36525;
inline int day_index(int date) {
    int y=date/10000,m=date/100%100,d=date%100;
    if(y<2000 || y>2099 || m<1 || m>12 || d<1 || d>month_days(y,m))return -1;
    int n=d-1;
    for(int i=2000;i<y;++i)n+=365+leap(i);
    for(int i=1;i<m;++i)n+=month_days(y,i);
    return n;
}
inline unsigned date_from_day(int day) {
    if(day<0 || day>=day_count)return 0;
    int y=2000,m=1;
    while(day>=365+leap(y)) { day-=365+leap(y); ++y; }
    while(day>=month_days(y,m)) { day-=month_days(y,m); ++m; }
    return static_cast<unsigned>(y*10000+m*100+day+1);
}
}
