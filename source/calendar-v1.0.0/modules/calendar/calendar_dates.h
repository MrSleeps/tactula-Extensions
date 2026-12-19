#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace calendar {
struct Date { int y,m,d; };
inline bool leap(int y){return y%4==0&&(y%100!=0||y%400==0);}
inline int daysInMonth(int y,int m){
  if(m<1||m>12)return 0;
  const int lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
  return lengths[m-1]+(m==2&&leap(y));
}
inline bool valid(Date d){return d.y>=1970&&d.y<=2099&&d.d>=1&&d.d<=daysInMonth(d.y,d.m);}
inline uint32_t key(Date d){return uint32_t(d.y)*10000u+uint32_t(d.m)*100u+uint32_t(d.d);}
inline Date fromKey(uint32_t n){return {int(n/10000),int(n/100%100),int(n%100)};}
inline Date addDays(Date d,int count){
  while(count>0){if(++d.d>daysInMonth(d.y,d.m)){d.d=1;if(++d.m>12){d.m=1;++d.y;}}--count;}
  while(count<0){if(--d.d<1){if(--d.m<1){d.m=12;--d.y;}d.d=daysInMonth(d.y,d.m);}++count;}
  return d;
}
inline Date monthStep(Date d,int step){
  d.d=1;d.m+=step;if(d.m<1){d.m=12;--d.y;}if(d.m>12){d.m=1;++d.y;}return d;
}
inline int mondayIndex(Date d){
  // Gregorian calendar, Monday=0. 1970-01-01 was a Thursday.
  int days=0;
  for(int y=1970;y<d.y;++y)days+=365+leap(y);
  for(int m=1;m<d.m;++m)days+=daysInMonth(d.y,m);
  return (days+d.d-1+3)%7;
}
inline Date gridStart(Date d){d.d=1;return addDays(d,-mondayIndex(d));}
inline Date parse(const char* s){
  if(!s||strlen(s)<10||s[4]!='-'||s[7]!='-')return {};
  for(unsigned i=0;i<10;++i)if(i!=4&&i!=7&&(s[i]<'0'||s[i]>'9'))return {};
  Date d={(s[0]-'0')*1000+(s[1]-'0')*100+(s[2]-'0')*10+s[3]-'0',
          (s[5]-'0')*10+s[6]-'0',(s[8]-'0')*10+s[9]-'0'};
  return valid(d)?d:Date{};
}
inline bool allDay(const char* stamp){return strlen(stamp)==10;}
inline bool midnight(const char* stamp){return allDay(stamp)||!strcmp(stamp+10,"T00:00:00");}
inline bool overlaps(const char* start,const char* end,Date day){
  auto a=parse(start),b=parse(end);if(!valid(a)||!valid(b))return false;
  auto k=key(day),first=key(a),last=key(b);
  if(k<first||k>last)return false;
  if(k==last&&midnight(end))return first==last&&!allDay(start);
  return true;
}
inline bool upcoming(const char* end,const char* now){return allDay(end)?key(parse(end))>key(parse(now)):strcmp(end,now)>0;}
}
