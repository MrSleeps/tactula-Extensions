#pragma once
#include <stdint.h>
#include <stddef.h>

namespace camera {
// Firmware camera_request decodes to the requested dimensions (centre crop),
// so keep a consistent aspect ratio and bound both the worker and UI copies.
struct Size {
  uint16_t w, h;
  size_t pixels() const { return size_t(w)*h; }
};
inline bool equal(Size a, Size b) { return a.w==b.w && a.h==b.h; }
// Fit a 16:9 image into the available content without stretching. The
// firmware centre-crops the original camera JPEG to the requested ratio.
inline Size fitSize(int width, int height) {
  if(width<64 || height<36) return {0,0};
  int units=width/16;
  if(height/9<units) units=height/9;
  if(units>4095)units=4095;
  return {uint16_t(units*16),uint16_t(units*9)};
}
constexpr size_t hostImagePixels=512u*1024u/sizeof(uint16_t);
constexpr size_t detailPixels=480u*270u;
constexpr size_t previewPixels=hostImagePixels-detailPixels;
// Decode only as many pixels as the firmware and the shared budget allow.
constexpr unsigned maxDecodeUnits=30; // 480x270 for 16:9
inline Size snapshotSize(Size fitted, unsigned limit=maxDecodeUnits) {
  if(!fitted.pixels())return {0,0};
  unsigned units=fitted.w/16;
  if(limit>maxDecodeUnits)limit=maxDecodeUnits;
  if(units>limit)units=limit;
  if(units<4)return {0,0};
  return {uint16_t(units*16),uint16_t(units*9)};
}
// LVGL uses 256 for native-size images. Round down to avoid overflow of
// the content rectangle, and keep one uniform factor for both axes.
inline uint32_t fitScale(Size displayed, Size source) {
  if(!displayed.pixels() || !source.pixels())return 256;
  return uint32_t(displayed.w)*256/source.w;
}
inline bool validEntity(const char* id) {
  if(!id) return false;
  const char prefix[]="camera.";
  for(unsigned i=0;i<7;++i) if(id[i]!=prefix[i]) return false;
  if(!id[7]) return false;
  for(unsigned i=7;id[i];++i) {
    const char c=id[i];
    if(i>=63 || !((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_')) return false;
  }
  return true;
}
constexpr uint32_t visibleMs=2500, refreshMs=5000, detailRefreshMs=2000,
                   retryMs=15000, requestGapMs=1000, staleMs=30000,
                   prefetchLeadMs=1000, prefetchGraceMs=2000, prefetchMaxAgeMs=6000;
inline bool elapsed(uint32_t now,uint32_t then,uint32_t duration) {
  return uint32_t(now-then)>=duration;
}
struct Surface {
  uint32_t token=0, seen=0, attempt=0, frame=0;
  Size wanted{}, shown{}, demand{};
  bool eligible=false, detail=false, attempted=false, failed=false, hasFrame=false;
  char entity[64]{};
  // Rotation state is per surface, not shared between cycle widgets.
  bool cycling=false, cycleShown=false, advanceCycle=false, skipRefresh=false, prefetchAttempted=false;
  uint32_t cycleStarted=0,cycleShownAt=0;
  bool cycleDue(uint32_t now,uint32_t dwell) const {
    if(advanceCycle)return true;
    if(failed)return elapsed(now,attempt,2000);
    if(cycleShown)return elapsed(now,cycleShownAt,dwell);
    return elapsed(now,cycleStarted,20000); // a slow/unavailable source cannot stall the list
  }
  bool visible(uint32_t now) const { return token && !elapsed(now,seen,visibleMs); }
  bool due(uint32_t now) const {
    return visible(now) && eligible && wanted.pixels() && !skipRefresh &&
      (!attempted || elapsed(now,attempt,failed?retryMs:detail?detailRefreshMs:refreshMs));
  }
};
// Bounded surface bookkeeping. No LVGL pointers or borrowed API references.
// Tokens identify a surface generation, not a camera (two tiles may show it).
struct Schedule {
  static constexpr unsigned capacity=24;
  Surface surfaces[capacity]{};
  uint32_t serial=0, lastRequest=0;
  bool requested=false;
  void reset() {
    for(auto& s:surfaces)s=Surface{};
    serial=lastRequest=0;requested=false;
  }
  Surface* find(uint32_t token) {
    if(token) for(auto& s:surfaces) if(s.token==token) return &s;
    return nullptr;
  }
  Surface* create(uint32_t now) {
    Surface* slot=nullptr;
    for(auto& s:surfaces) if(!s.token){slot=&s;break;}
    if(!slot) for(auto& s:surfaces) if(!s.visible(now) &&
      (!slot || uint32_t(now-s.seen)>uint32_t(now-slot->seen))) slot=&s;
    if(!slot) return nullptr; // don't steal a live surface
    *slot=Surface{};
    if(++serial==0) ++serial;
    slot->token=serial;slot->seen=now;return slot;
  }
  // Preserve room for a full-size detail even if dashboard images remain
  // behind it. Find a common resolution ceiling for recently visible tiles;
  // smaller tiles use only their actual demand, leaving the rest for larger
  // previews. No retained LVGL objects are needed for this calculation.
  unsigned previewLimit(uint32_t now) const {
    for(unsigned limit=maxDecodeUnits;limit>=4;--limit){
      size_t total=0;
      for(const auto& s:surfaces)
        if(s.visible(now)&&!s.detail)total+=snapshotSize(s.demand,limit).pixels();
      if(total<=previewPixels)return limit;
    }
    return 0;
  }
  // Oldest overdue visible tile wins; a detail surface takes priority when
  // due. If a tile vanished it naturally stops competing within visibleMs.
  bool canRequest(uint32_t now) const {return !requested || elapsed(now,lastRequest,requestGapMs);}
  uint32_t next(uint32_t now) const {
    if(!canRequest(now)) return 0;
    const Surface* best=nullptr;
    for(const auto& s:surfaces) {
      if(!s.due(now)) continue;
      if(!best || (s.detail&&!best->detail) ||
         (s.detail==best->detail &&
          ((!s.attempted&&best->attempted) ||
           (s.attempted==best->attempted &&
            uint32_t(now-s.attempt)>uint32_t(now-best->attempt))))) best=&s;
    }
    return best?best->token:0;
  }
  void markRequest(uint32_t now) {requested=true;lastRequest=now;}
  void start(Surface& s,uint32_t now) {
    markRequest(now);s.attempt=now;s.attempted=true;
  }
};
}
