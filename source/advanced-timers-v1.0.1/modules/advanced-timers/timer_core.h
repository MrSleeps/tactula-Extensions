#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace timers {
constexpr unsigned LIMIT=6, MAX_SECONDS=24*60*60-1;
enum Mode : uint8_t { Empty, Running, Paused, Finished };
struct Timer {
  char name[49]{};
  uint32_t original=0, total=0, left=0, deadline=0;
  Mode mode=Empty;
  bool pending=false;
  uint32_t remaining(uint32_t now) const {
    if(mode!=Running)return left;
    // Deadline comparisons are wrap-safe for intervals shorter than 2^31 ms.
    int32_t delta=static_cast<int32_t>(deadline-now);
    return delta>0?static_cast<uint32_t>(delta):0;
  }
  void start(uint32_t now,uint32_t seconds,const char* title) {
    *this=Timer{}; snprintf(name,sizeof(name),"%s",title);
    original=total=seconds*1000; deadline=now+total; mode=Running;
  }
  void update(uint32_t now) {
    if(mode==Running&&!remaining(now)){mode=Finished;left=0;pending=true;}
  }
  void toggle(uint32_t now) {
    update(now);
    if(mode==Running){left=remaining(now);mode=Paused;}
    else if(mode==Paused){deadline=now+left;mode=Running;}
  }
  void restart(uint32_t now) {
    if(mode==Empty)return;
    total=original; left=0; deadline=now+original;mode=Running;pending=false;
  }
  void addMinute(uint32_t now) {
    update(now);if(mode!=Running&&mode!=Paused)return;
    uint32_t r=remaining(now), extra=MAX_SECONDS*1000-r;
    if(extra>60000)extra=60000;
    if(mode==Running)deadline+=extra;else left+=extra;
    // Rebase the progress scale if the old total would exceed the limit.
    total=total>MAX_SECONDS*1000-extra?MAX_SECONDS*1000:total+extra;
  }
  unsigned progress(uint32_t now) const {
    return total?100-(remaining(now)/(total/100u)):0;
  }
};
inline unsigned seconds(uint32_t ms){return (ms+999)/1000;}
inline void durationText(unsigned s,char* buf,size_t size){
  snprintf(buf,size,"%02u:%02u:%02u",s/3600,s/60%60,s%60);
}
inline int digits(const char* p,unsigned n){
  int v=0;while(n--){if(*p<'0'||*p>'9')return -1;v=v*10+*p++-'0';}return v;
}
// HA serializes timedelta as H:MM:SS (hours may exceed 24).
inline int parseDuration(const char* s){
  const char* colon=strchr(s,':');if(!colon||colon-s<1||colon-s>4||strlen(colon)!=6||colon[3]!=':')return -1;
  int h=digits(s,colon-s),m=digits(colon+1,2),sec=digits(colon+4,2);
  if(h<0||m<0||m>59||sec<0||sec>59)return -1;
  return h*3600+m*60+sec;
}
inline bool leap(int y){return y%4==0&&(y%100!=0||y%400==0);}
inline int64_t epoch(int y,int m,int d,int h,int min,int sec){
  if(y<1970||y>2199||m<1||m>12||d<1||h<0||h>23||min<0||min>59||sec<0||sec>59)return -1;
  const int md[]={31,28,31,30,31,30,31,31,30,31,30,31};
  if(d>md[m-1]+(m==2&&leap(y)))return -1;
  int days=0;for(int i=1970;i<y;++i)days+=365+leap(i);
  for(int i=1;i<m;++i)days+=md[i-1]+(i==2&&leap(y));
  return int64_t(days+d-1)*86400+h*3600+min*60+sec;
}
// UTC ISO timestamp, including fractional seconds and explicit timezone offset.
inline int64_t parseStamp(const char* s){
  if(strlen(s)<20||s[4]!='-'||s[7]!='-'||(s[10]!='T'&&s[10]!=' ')||s[13]!=':'||s[16]!=':')return -1;
  auto t=epoch(digits(s,4),digits(s+5,2),digits(s+8,2),digits(s+11,2),digits(s+14,2),digits(s+17,2));
  if(t<0)return -1;
  const char* p=s+19;if(*p=='.'){++p;if(*p<'0'||*p>'9')return -1;while(*p>='0'&&*p<='9')++p;}
  if(*p=='Z'&&!p[1])return t;
  if((*p!='+'&&*p!='-')||strlen(p)!=6||p[3]!=':')return -1;
  int h=digits(p+1,2),m=digits(p+4,2);if(h<0||h>23||m<0||m>59)return -1;
  return t-(*p=='+'?1:-1)*(h*3600+m*60);
}
}

