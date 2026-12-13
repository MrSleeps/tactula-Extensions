// Bambu printer widgets for tactula, ported/adapted from the original
// TouchDeck LVGL printer renderer by Rafał Stolarek (Keralots).
// https://github.com/Keralots/TouchDeck/blob/v1.3.0/src/deck_ui_printer.cpp
// The layout/visual behaviours remain LVGL-native and editable in deck.json.
// Copyright for the upstream implementation remains with the original author;
// see repository LICENSE for the original MIT licence notice.
#include "tactula_module_sdk.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <lvgl.h>
#include <cstring>
#include <ctime>
#include "deck_bambu_ha.h"
#include "deck_bambu.h"

#include <math.h>
#include <atomic>

namespace deckui {
using namespace deck;
namespace {

constexpr uint32_t PRN_VIOLET = 0x927DFF;
constexpr uint32_t PRN_BLUE = 0x48A5FF;
constexpr uint32_t PRN_HEAT = 0xF0B56B; // actual heating warning, not a UI accent
constexpr uint32_t PRN_IDLE = 0x8795AC;
constexpr uint32_t PRN_ERROR = 0xFF929B;
constexpr uint32_t PRN_PANEL = 0x171E2C;
constexpr uint32_t PRN_INK = 0xEDF0F8;
constexpr uint32_t PRN_MUTED = 0xB8C1D2;
// Local adapter: no private firmware tile structs or theme globals.
const tactula_native_api* api=nullptr;
tactula_native_theme theme{};
struct TileDef { String sub,label; int bambuLook=0,bambuAmsUnit=1; bool hasColor=false; uint32_t color=0; };
struct TileRt {
  TileDef* def=nullptr; lv_obj_t *obj=nullptr,*name=nullptr,*sub=nullptr,*detail=nullptr,*icon=nullptr,*chip=nullptr,*viz=nullptr,*rows=nullptr,*bambuModel=nullptr,*bambuCompactFill=nullptr,*bambuCompactHead=nullptr;
  lv_obj_t* bambuParts[8]{};
  bool bambuCompactHero=false,on=false; float frac=0; int fitW=0;
};
constexpr int THEME_GLASS=1,THEME_DAYLIGHT=2;
int s_theme=0;
bool themeUsesModernLayout(int){return theme.flags&TACTULA_THEME_MODERN;}
bool themeUsesGlassMode(int){return theme.flags&TACTULA_THEME_GLASS;}
uint32_t modernColour(uint32_t rgb){return api->theme_colour(rgb);}
#define C_TEXT (theme.text)
#define C_DIM (theme.muted)
#define C_TILE_LINE (theme.border)
#define C_TILE (theme.tile)
#define C_TRACK (theme.track)
#define C_CHIP (theme.chip)
#define C_OK (theme.ok)
#define C_TEXT_ON (theme.text_on)
#define C_TITLE (theme.title)
#define C_BG (theme.background)
#define C_PANEL (theme.panel)
#define C_BUTTON (theme.button)
const lv_font_t* nativeThemeFont(uint32_t px){return static_cast<const lv_font_t*>(api->theme_font(px));}
#define deck_font_12 (*nativeThemeFont(12))
#define deck_font_14 (*nativeThemeFont(14))
#define deck_font_20 (*nativeThemeFont(20))
#define deck_font_28 (*nativeThemeFont(28))
#define lv_font_montserrat_40 (*nativeThemeFont(40))
const char* lastIcon="mdi:printer-3d";
uint32_t iconCodepoint(const char* name){lastIcon=name;uint32_t cp=0;api->theme_icon(name,18,&cp);return cp;}
const lv_font_t* iconFont(int px){uint32_t cp=0;return static_cast<const lv_font_t*>(api->theme_icon(lastIcon,px,&cp));}
void iconUtf8(uint32_t cp,char out[5]){
  if(cp<0x80){out[0]=cp;out[1]=0;}else if(cp<0x800){out[0]=0xc0|(cp>>6);out[1]=0x80|(cp&63);out[2]=0;}
  else if(cp<0x10000){out[0]=0xe0|(cp>>12);out[1]=0x80|((cp>>6)&63);out[2]=0x80|(cp&63);out[3]=0;}
  else {out[0]=0xf0|(cp>>18);out[1]=0x80|((cp>>12)&63);out[2]=0x80|((cp>>6)&63);out[3]=0x80|(cp&63);out[4]=0;}
}
// Preserve the caller's exchange fields; old hosts return -1.
bool deviceInfo(const char* selector,uint32_t& first,uint32_t& second){
  auto& x=*api->exchange;
  char saved[sizeof(x.entity)];memcpy(saved,x.entity,sizeof(saved));
  const uint32_t w=x.width,h=x.height,hp=x.has_progress,index=x.selection_index;
  strlcpy(x.entity,selector,sizeof(x.entity));
  const bool ok=api->exchange_call(TACTULA_X_DEVICE_INFO)==0;
  if(ok){first=x.width;second=x.height;}
  memcpy(x.entity,saved,sizeof(saved));x.width=w;x.height=h;x.has_progress=hp;x.selection_index=index;
  return ok;
}
bool roomyWidget(int width,int height){
  uint32_t dw=0,dh=0;
  // Both Waveshare 1024x600 and Guition 1280x800, in either orientation.
  return deviceInfo("display",dw,dh)&&LV_MAX(dw,dh)>=800&&LV_MIN(dw,dh)>=600&&width>=200&&height>=100;
}
String readField(const char* key){
  auto& x=*api->exchange;
  char old[sizeof(x.widget)];memcpy(old,x.widget,sizeof(old));
  strlcpy(x.widget,key,sizeof(x.widget));x.value[0]=0;
  bool ok=api->exchange_call(TACTULA_X_FIELD_READ)==0;
  memcpy(x.widget,old,sizeof(old));return ok?String(x.value):String();
}
String officeBambuCamera(){return readField("camera");}
struct CameraCache {char entity[129]{};uint16_t* pixels=nullptr;uint32_t width=0,height=0,last=0,generation=0;char stamp[16]{};};
CameraCache cameraCaches[2];
uint32_t nextCameraGeneration=1;
uint16_t* pendingPixels=nullptr;
char pendingCamera[129]{};uint32_t pendingW=0,pendingH=0;
bool cameraPending=false;
void releaseCamera(){
  for(auto& cache:cameraCaches){free(cache.pixels);cache.pixels=nullptr;cache.entity[0]=0;cache.last=0;}
  free(pendingPixels);pendingPixels=nullptr;
  cameraPending=false;
}

// Bambu Dashboard widgets share geometry, but must adopt each theme's
// surfaces, text and border colours. Classic remains an explicit opt-out.
constexpr uint32_t BAMBU_CARD_BLUE = 0x4F8CFF;
bool dashboardBambu(const TileDef& d) { return d.bambuLook != 1; }
bool cinematicBambu(const TileDef& d) { return dashboardBambu(d) && themeUsesModernLayout(s_theme); }
uint32_t dashboardAccent(const TileDef& d) {
  return d.hasColor ? d.color : modernColour(BAMBU_CARD_BLUE);
}
void styleBambuCard(TileRt& r) {
  if (!dashboardBambu(*r.def)) return;
  lv_obj_t* parent = r.obj;
  const String& kind = r.def->sub;
  const uint32_t accent = dashboardAccent(*r.def);
  const uint32_t foreground = C_TEXT;
  const uint32_t muted = C_DIM;
  const uint32_t border = C_TILE_LINE;
  // Core owns the outer tile's background, border and glass. Do not draw
  // another card or add an inset inside the already padded content surface.
  lv_obj_set_style_bg_opa(parent,LV_OPA_TRANSP,0);
  lv_obj_set_style_border_width(parent,0,0);
  lv_obj_set_style_pad_left(parent,0,0); lv_obj_set_style_pad_right(parent,0,0);
  lv_obj_set_style_pad_top(parent,0,0); lv_obj_set_style_pad_bottom(parent,0,0);
  lv_obj_set_style_text_color(parent, lv_color_hex(foreground), 0);
  if (r.viz) {
    lv_obj_set_style_bg_color(r.viz, lv_color_hex(C_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(r.viz, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(r.viz, lv_color_hex(accent), LV_PART_INDICATOR);
    lv_obj_set_style_radius(r.viz, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(r.viz, 4, LV_PART_INDICATOR);
  }
  if (kind == "hero" && cinematicBambu(*r.def)) return;
  if (kind == "hero") {
    // Status badge, job text, remaining-time and progress are still driven
    // by the original printer data and all error/status state colours.
    lv_obj_set_style_radius(r.name, 9, 0);
    lv_obj_set_style_pad_left(r.name,9,0); lv_obj_set_style_pad_right(r.name,9,0);
    lv_obj_set_style_pad_top(r.name,4,0); lv_obj_set_style_pad_bottom(r.name,4,0);
    lv_obj_set_style_bg_color(r.chip, lv_color_hex(accent), 0);
    lv_obj_set_style_bg_opa(r.chip, LV_OPA_20, 0);
    lv_obj_set_style_text_color(r.sub, lv_color_hex(foreground), 0);
    lv_obj_set_style_text_color(r.bambuParts[4], lv_color_hex(muted), 0);
  } else if (kind == "light") {
    lv_obj_set_style_radius(r.chip, 10, 0);
    lv_obj_set_style_border_width(r.chip, 1, 0);
    lv_obj_set_style_border_color(r.chip, lv_color_hex(border), 0);
    lv_obj_set_style_text_color(r.icon, lv_color_hex(foreground), 0);
    lv_obj_set_style_text_color(r.sub, lv_color_hex(muted), 0);
  } else if (kind == "filament") {
    // Preserve the real filament colour, including transparent/matte trays.
    lv_obj_set_style_radius(r.chip, cinematicBambu(*r.def) ? LV_RADIUS_CIRCLE : 12, 0);
    lv_obj_set_style_border_color(r.chip, lv_color_hex(border), 0);
    lv_obj_set_style_text_color(r.name, lv_color_hex(muted), 0);
  } else {
    if (r.name) lv_obj_set_style_text_color(r.name, lv_color_hex(muted), 0);
    if (r.detail) lv_obj_set_style_text_color(r.detail, lv_color_hex(muted), 0);
  }
  if (kind == "slots" && r.rows) {
    for (int i = 0; i < 8; ++i) {
      lv_obj_t* cell = lv_obj_get_child(r.rows, i);
      if (!cell) continue;
      lv_obj_set_style_radius(cell, 9, 0);
    }
  }
}


lv_obj_t* box(lv_obj_t* parent, lv_flex_flow_t direction) {
  lv_obj_t* p = lv_obj_create(parent);
  lv_obj_remove_style_all(p);
  lv_obj_remove_flag(p, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_set_flex_flow(p, direction);
  lv_obj_set_style_pad_row(p, 3, 0);
  lv_obj_set_style_pad_column(p, 5, 0);
  return p;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_opa_t opacity = LV_OPA_COVER) {
  lv_obj_t* o = lv_label_create(parent);
  lv_label_set_text(o, "");
  lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_font(o, font, 0);
  lv_obj_set_style_text_opa(o, opacity, 0);
  return o;
}

lv_obj_t* progress(lv_obj_t* parent, int height) {
  lv_obj_t* b = lv_bar_create(parent);
  lv_obj_set_size(b, lv_pct(100), height);
  lv_bar_set_range(b, 0, 100);
  lv_bar_set_value(b, 0, LV_ANIM_OFF);
  lv_obj_set_style_radius(b, height / 2, LV_PART_MAIN);
  lv_obj_set_style_radius(b, height / 2, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, lv_color_white(), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_PART_MAIN);
  lv_obj_set_style_bg_color(b, lv_color_hex(PRN_BLUE), LV_PART_INDICATOR);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
  return b;
}

void setProgress(lv_obj_t* bar, int value, uint32_t color) {
  if (!bar) return;
  lv_bar_set_value(bar, constrain(value, 0, 100), LV_ANIM_OFF);
  if (themeUsesModernLayout(s_theme)) {
    lv_obj_set_style_bg_grad_color(bar, lv_color_mix(lv_color_white(), lv_color_hex(color), 65), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(bar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
  }
  lv_obj_set_style_bg_color(bar, lv_color_hex(color), LV_PART_INDICATOR);
}

void toggleVisible(lv_obj_t* object, bool shown) {
  if (!object) return;
  if (shown) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

void setText(lv_obj_t* object, const String& value) {
  if (object && strcmp(lv_label_get_text(object), value.c_str())) lv_label_set_text(object, value.c_str());
}

String tempText(float now) {
  if (!isfinite(now)) return "--";
  return String(now, 0) + (themeUsesModernLayout(s_theme) ? "°C" : "°");
}

String duration(uint16_t minutes) {
  if (minutes >= 60) return String(minutes / 60) + "h " + String(minutes % 60) + "m";
  return String(minutes) + "m";
}

const PrinterTray* activeTray(const PrinterState& state) {
  if (state.activeUnit == 254) return state.extPresent ? &state.ext : nullptr;
  if (state.activeUnit >= state.amsCount || state.activeSlot >= PRN_AMS_SLOTS) return nullptr;
  const PrinterAmsUnit& unit = state.ams[state.activeUnit];
  if (!unit.present || state.activeSlot >= unit.slots) return nullptr;
  const PrinterTray& tray = unit.tray[state.activeSlot];
  return tray.present ? &tray : nullptr;
}

void configureTile(lv_obj_t* parent) {
  lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(parent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_row(parent, 4, 0);
}

// The hero/header, thermometers, filament spool and AMS geometry are adapted
// from upstream makePrinterContent()/fitPrinter(), not a second graphics system.
void makeHero(TileRt& r, lv_obj_t* parent) {
  if (cinematicBambu(*r.def)) {
    // Absolute geometry is fitted to each tile, with a compact text-only fallback.
    lv_obj_set_layout(parent, LV_LAYOUT_NONE);
    // Compact cards animate across the tile, independently of camera availability.
    r.bambuCompactFill = lv_obj_create(parent);
    r.bambuCompactHead = lv_obj_create(parent);
    for (auto* o : {r.bambuCompactFill, r.bambuCompactHead}) {
      lv_obj_remove_style_all(o);
      lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
      toggleVisible(o, false);
    }
    lv_obj_set_style_radius(r.bambuCompactFill, 8, 0);
    lv_obj_set_style_bg_opa(r.bambuCompactFill, LV_OPA_30, 0);
    lv_obj_set_size(r.bambuCompactHead, 9, 9);
    lv_obj_set_style_radius(r.bambuCompactHead, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(r.bambuCompactHead, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(r.bambuCompactHead, 1, 0);
    lv_obj_set_style_border_color(r.bambuCompactHead, lv_color_white(), 0);
    r.chip = lv_obj_create(parent);
    lv_obj_remove_style_all(r.chip);
    lv_obj_remove_flag(r.chip, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_style_radius(r.chip, 15, 0);
    lv_obj_set_style_bg_color(r.chip, lv_color_hex(modernColour(0x0D192A)), 0);
    lv_obj_set_style_bg_opa(r.chip, LV_OPA_COVER, 0);
    r.icon = label(r.chip, &deck_font_28);
    lv_obj_set_style_text_color(r.icon, lv_color_hex(modernColour(0x88ABC9)), 0);
    const auto glyph = iconCodepoint("mdi:printer-3d");
    const auto* font = glyph ? iconFont(64) : nullptr;
    if (font) {
      char utf[5]; iconUtf8(glyph, utf);
      lv_obj_set_style_text_font(r.icon, font, 0);
      lv_label_set_text(r.icon, utf);
    } else lv_label_set_text(r.icon, "P1S");
    lv_obj_center(r.icon);
    auto* camera = lv_image_create(r.chip);
    lv_obj_remove_flag(camera, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_add_flag(camera, LV_OBJ_FLAG_HIDDEN);
    lv_obj_center(camera);
    // Background image beneath both the progress tint and filament head.
    r.detail = camera;
    r.name = label(parent, &deck_font_20);
    r.sub = label(parent, &deck_font_20);
    r.bambuModel = label(parent, &deck_font_12, LV_OPA_70);
    lv_label_set_text(r.bambuModel, "P1S");
    toggleVisible(r.bambuModel, false);
    r.bambuParts[0] = label(parent, &deck_font_14);
    lv_label_set_text(r.bambuParts[0], "Time remaining");
    r.bambuParts[2] = label(parent, &deck_font_14);
    lv_label_set_text(r.bambuParts[2], "Current layer");
    r.bambuParts[1] = label(parent, &deck_font_14);
    lv_label_set_text(r.bambuParts[1], "Est. finish");
    lv_label_set_long_mode(r.sub, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    r.bambuParts[3] = label(parent, &deck_font_28);
    r.bambuParts[4] = label(parent, &deck_font_14);
    r.bambuParts[5] = label(parent, &lv_font_montserrat_40);
    r.bambuParts[6] = label(parent, &deck_font_20); // current layer, not an animation
    r.bambuParts[7] = label(parent, &deck_font_12);
    lv_label_set_text(r.bambuParts[7], "DOOR OPEN");
    lv_obj_set_style_text_color(r.bambuParts[7], lv_color_hex(PRN_HEAT), 0);
    r.viz = progress(parent, 8);
    // Restore the original moving filament head and progress tint, but
    // constrain both to the illustration area instead of repainting the text.
    auto* fill = lv_obj_create(r.chip);
    lv_obj_remove_style_all(fill);
    lv_obj_remove_flag(fill, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_style_bg_color(fill, lv_color_hex(modernColour(0x438ACB)), 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_30, 0);
    lv_obj_set_style_radius(fill, 12, 0);
    lv_obj_move_to_index(camera, 0);
    lv_obj_move_to_index(fill, 1);
    auto* head = lv_obj_create(r.chip);
    lv_obj_remove_style_all(head);
    lv_obj_remove_flag(head, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_set_size(head, 10, 10);
    lv_obj_set_style_radius(head, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(head, 1, 0);
    lv_obj_set_style_border_color(head, lv_color_white(), 0);
    toggleVisible(fill, false);
    toggleVisible(head, false);
    // Append after the animation head: existing child indices stay unchanged.
    auto* stamp = label(r.chip, &deck_font_12);
    lv_obj_set_style_text_color(stamp, lv_color_white(), 0);
    lv_obj_set_style_bg_color(stamp, lv_color_hex(0x071019), 0);
    lv_obj_set_style_bg_opa(stamp, LV_OPA_40, 0);
    lv_obj_set_style_text_opa(stamp, LV_OPA_80, 0);
    lv_obj_set_width(stamp, LV_SIZE_CONTENT);
    lv_obj_set_height(stamp, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(stamp, 5, 0);
    lv_obj_set_style_pad_left(stamp,3,0); lv_obj_set_style_pad_right(stamp,3,0);
    lv_obj_set_style_pad_top(stamp,1,0); lv_obj_set_style_pad_bottom(stamp,1,0);
    lv_obj_align(stamp, LV_ALIGN_BOTTOM_MID, 0, -2);
    toggleVisible(stamp, false);
    api->bind_click(parent,2);
    return;
  }
  configureTile(parent);
  // The blue/violet fill sits underneath the text and moves with progress.
  r.chip = box(parent, LV_FLEX_FLOW_ROW);
  lv_obj_add_flag(r.chip, (lv_obj_flag_t)(LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN));
  lv_obj_set_style_bg_color(r.chip, lv_color_hex(PRN_BLUE), 0);
  lv_obj_set_style_bg_opa(r.chip, LV_OPA_30, 0);
  lv_obj_set_style_radius(r.chip, 8, 0);
  lv_obj_move_to_index(r.chip, 0);
  // The active filament rides along the progress front, as in Keralots'
  // original printing animation. A lightweight position tick drives motion.
  r.bambuParts[6] = lv_obj_create(parent);
  lv_obj_remove_style_all(r.bambuParts[6]);
  lv_obj_add_flag(r.bambuParts[6], (lv_obj_flag_t)(LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN));
  lv_obj_set_size(r.bambuParts[6], 9, 9);
  lv_obj_set_style_radius(r.bambuParts[6], LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(r.bambuParts[6], LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(r.bambuParts[6], lv_color_hex(PRN_BLUE), 0);
  lv_obj_set_style_border_width(r.bambuParts[6], 1, 0);
  lv_obj_set_style_border_color(r.bambuParts[6], lv_color_white(), 0);
  lv_obj_set_style_shadow_width(r.bambuParts[6], 9, 0);
  lv_obj_set_style_shadow_opa(r.bambuParts[6], LV_OPA_50, 0);
  lv_obj_t* top = box(parent, LV_FLEX_FLOW_ROW);
  r.bambuParts[0] = top;
  // A flex row without an explicit content height can retain LVGL's default
  // 50px object height and push the remaining-time row out of the short tile.
  // Match upstream's sizing without changing the approved visual layout.
  lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  r.name = label(top, &deck_font_12);
  lv_obj_set_style_radius(r.name, 7, 0);
  lv_obj_set_style_bg_opa(r.name, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(r.name, lv_color_hex(PRN_VIOLET), 0);
  lv_obj_set_style_text_color(r.name, lv_color_white(), 0);
  lv_obj_set_style_pad_left(r.name, 6, 0);
  lv_obj_set_style_pad_right(r.name, 6, 0);
  lv_obj_set_style_pad_top(r.name, 2, 0);
  lv_obj_set_style_pad_bottom(r.name, 2, 0);
  r.sub = label(top, &deck_font_14);
  lv_obj_set_flex_grow(r.sub, 1);
  r.bambuParts[1] = label(top, &deck_font_12, LV_OPA_70); // model
  r.bambuParts[7] = label(top, &deck_font_12);
  lv_label_set_text(r.bambuParts[7], "DOOR OPEN");
  lv_obj_set_style_bg_color(r.bambuParts[7], lv_color_hex(PRN_HEAT), 0);
  lv_obj_set_style_bg_opa(r.bambuParts[7], LV_OPA_COVER, 0);
  lv_obj_set_style_radius(r.bambuParts[7], 6, 0);
  lv_obj_set_style_pad_left(r.bambuParts[7], 4, 0);
  lv_obj_set_style_pad_right(r.bambuParts[7], 4, 0);
  toggleVisible(r.bambuParts[7], false);
  api->bind_click(parent,2);
  lv_obj_t* middle = box(parent, LV_FLEX_FLOW_ROW);
  r.bambuParts[2] = middle;
  lv_obj_set_size(middle, lv_pct(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_align(middle, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_flex_grow(middle, 1);
  r.bambuParts[3] = label(middle, &deck_font_28); // time remaining
  r.bambuParts[4] = label(middle, &deck_font_12, LV_OPA_70); // ETA
  lv_obj_set_flex_grow(r.bambuParts[4], 1);
  r.bambuParts[5] = label(middle, &deck_font_20); // percent
  lv_obj_set_style_text_color(r.bambuParts[5], lv_color_hex(PRN_BLUE), 0);
  r.viz = progress(parent, 5);
}

void makeTemperature(TileRt& r, lv_obj_t* parent) {
  configureTile(parent);
  r.name = label(parent, &deck_font_12, LV_OPA_70);
  lv_label_set_text(r.name, r.def->label.c_str());
  lv_obj_t* reading = box(parent, LV_FLEX_FLOW_ROW);
  r.bambuParts[0] = reading;
  lv_obj_set_width(reading, lv_pct(100));
  lv_obj_set_flex_align(reading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_flex_grow(reading, 1);
  r.sub = label(reading, &deck_font_28);
  r.detail = label(reading, &deck_font_14, LV_OPA_70);
  r.viz = progress(parent, 3);
}

// Five filament windows in a dark front-facing reel. Native LVGL arcs
// avoid rotating bitmaps or allocating a new canvas on every animation tick.
void reelBuild(lv_obj_t* reel) {
  lv_obj_set_layout(reel, LV_LAYOUT_NONE);
  lv_obj_set_style_pad_left(reel,0,0); lv_obj_set_style_pad_right(reel,0,0); lv_obj_set_style_pad_top(reel,0,0); lv_obj_set_style_pad_bottom(reel,0,0);
  lv_obj_set_style_radius(reel, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(reel, lv_color_hex(0x202630), 0);
  lv_obj_set_style_bg_opa(reel, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(reel, 1, 0);
  lv_obj_set_style_border_color(reel, lv_color_hex(0x748293), 0);
  for (int i = 0; i < 5; ++i) {
    auto* arc = lv_arc_create(reel);
    lv_obj_remove_style_all(arc);
    lv_obj_remove_flag(arc, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_ADV_HITTEST));
    lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0x536478), LV_PART_INDICATOR);
    // Flat radial ends leave a visible graphite spoke between windows.
    lv_obj_set_style_arc_rounded(arc, false, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_angles(arc, 12, 60);
    lv_arc_set_rotation(arc, i * 72);
    lv_obj_center(arc);
  }
  auto* hub = lv_obj_create(reel);
  lv_obj_remove_style_all(hub);
  lv_obj_remove_flag(hub, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(hub, lv_color_hex(modernColour(0x0B1727)), 0);
  lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(hub, lv_color_hex(0x536070), 0);
  lv_obj_set_style_border_width(hub, 1, 0);
  lv_obj_center(hub);
}
void reelSize(lv_obj_t* reel, int diameter) {
  diameter = LV_MAX(12, diameter);
  lv_obj_set_size(reel, diameter, diameter);
  const int outer = LV_MAX(8, diameter * 80 / 100);
  for (int i = 0; i < 5; ++i) {
    auto* arc = lv_obj_get_child(reel, i);
    lv_obj_set_size(arc, outer, outer);
    lv_obj_set_style_arc_width(arc, LV_MAX(2, diameter * 19 / 100), LV_PART_INDICATOR);
    lv_obj_center(arc);
  }
  auto* hub = lv_obj_get_child(reel, 5);
  lv_obj_set_size(hub, LV_MAX(4, diameter * 30 / 100), LV_MAX(4, diameter * 28 / 100));
  lv_obj_center(hub);
}
void reelState(lv_obj_t* reel, const PrinterTray* tray, bool spinning) {
  const bool loaded = tray && tray->present;
  const uint32_t rgb = loaded ? tray->rgb & 0xFFFFFF : 0x536478;
  for (int i = 0; i < 5; ++i) {
    auto* arc = lv_obj_get_child(reel, i);
    lv_obj_set_style_arc_color(arc, lv_color_hex(rgb), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, loaded ? (tray->alpha < 128 ? LV_OPA_60 : LV_OPA_COVER) : LV_OPA_30, LV_PART_INDICATOR);
  }
  if (loaded && spinning) lv_obj_add_flag(reel, LV_OBJ_FLAG_USER_1);
  else lv_obj_remove_flag(reel, LV_OBJ_FLAG_USER_1);
}
void reelAnimate(lv_obj_t* reel, int angle) {
  if (!reel || !lv_obj_has_flag(reel, LV_OBJ_FLAG_USER_1) || !lv_obj_is_visible(reel)) return;
  for (int i = 0; i < 5; ++i)
    lv_arc_set_rotation(lv_obj_get_child(reel, i), (angle + i * 72) % 360);
}

void makeFilament(TileRt& r, lv_obj_t* parent) {
  lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(parent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(parent, 10, 0);
  r.chip = box(parent, LV_FLEX_FLOW_ROW);
  lv_obj_set_size(r.chip, 42, 42);
  lv_obj_set_style_radius(r.chip, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(r.chip, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(r.chip, LV_OPA_COVER, 0);
  lv_obj_set_style_border_color(r.chip, lv_color_white(), 0);
  lv_obj_set_style_border_width(r.chip, 2, 0);
  lv_obj_set_style_border_opa(r.chip, LV_OPA_80, 0);
  if (cinematicBambu(*r.def)) { reelBuild(r.chip); reelSize(r.chip, 42); }
  lv_obj_t* col = box(parent, LV_FLEX_FLOW_COLUMN);
  r.bambuParts[0] = col;
  lv_obj_set_flex_grow(col, 1);
  lv_obj_set_height(col, LV_SIZE_CONTENT);
  r.name = label(col, &deck_font_12, LV_OPA_70);
  lv_obj_set_width(r.name, lv_pct(100));
  r.sub = label(col, &deck_font_20);
  lv_obj_set_width(r.sub, lv_pct(100));
  r.viz = progress(col, 4);
  if (!dashboardBambu(*r.def)) return;
  // Upcoming job filament colours, if present in the Bambu mapping.
  // These small swatches don't alter the existing spool / label area.
  for (int i = 1; i <= 3; ++i) {
    lv_obj_t* swatch = lv_obj_create(parent);
    lv_obj_remove_style_all(swatch);
    lv_obj_set_size(swatch, 9, 34);
    lv_obj_set_style_radius(swatch, 4, 0);
    lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(swatch, 1, 0);
    lv_obj_set_style_border_color(swatch, lv_color_hex(C_TILE_LINE), 0);
    lv_obj_add_flag(swatch, LV_OBJ_FLAG_HIDDEN);
    r.bambuParts[i] = swatch;
  }
}

void makeSummary(TileRt& r, lv_obj_t* parent) {
  configureTile(parent);
  r.name = label(parent, &deck_font_12, LV_OPA_70);
  r.sub = label(parent, &deck_font_20);
  r.detail = label(parent, &deck_font_12, LV_OPA_70);
  r.viz = progress(parent, 4);
}

void makeLayer(TileRt& r, lv_obj_t* parent) {
  configureTile(parent);
  r.name = label(parent, &deck_font_12, LV_OPA_70);
  lv_label_set_text(r.name, "Layer");
  if (cinematicBambu(*r.def)) {
    auto* reading = box(parent, LV_FLEX_FLOW_ROW);
    r.bambuParts[0] = reading;
    lv_obj_set_width(reading, lv_pct(100));
    lv_obj_set_flex_align(reading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    r.sub = label(reading, &deck_font_20);
    r.detail = label(reading, &deck_font_12, LV_OPA_60);
    r.viz = progress(parent, 7);
  } else {
    r.sub = label(parent, &deck_font_20);
    r.detail = label(parent, &deck_font_12, LV_OPA_60);
    lv_obj_set_flex_grow(r.name, 1);
  }
}

void makeLight(TileRt& r, lv_obj_t* parent, size_t index) {
  configureTile(parent);
  r.chip = lv_obj_create(parent);
  lv_obj_remove_style_all(r.chip);
  lv_obj_set_size(r.chip, 29, 29);
  lv_obj_set_style_radius(r.chip, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(r.chip, lv_color_hex(PRN_VIOLET), 0);
  lv_obj_set_style_bg_opa(r.chip, LV_OPA_COVER, 0);
  r.icon = label(r.chip, &deck_font_20);
  // Match the original TouchDeck chamber-light icon when the MDI pack is
  // available. Keep an LVGL-only fallback for installations without MDI.
  const uint32_t bulb = iconCodepoint("mdi:lightbulb");
  const lv_font_t* bulbFont = bulb ? iconFont(18) : nullptr;
  if (bulbFont) {
    char glyph[5];
    iconUtf8(bulb, glyph);
    lv_obj_set_style_text_font(r.icon, bulbFont, 0);
    lv_label_set_text(r.icon, glyph);
  } else lv_label_set_text(r.icon, LV_SYMBOL_CHARGE);
  lv_obj_set_style_text_color(r.icon, lv_color_hex(PRN_INK), 0);
  lv_obj_center(r.icon);
  r.name = label(parent, &deck_font_14);
  lv_label_set_text(r.name, "Light");
  r.sub = label(parent, &deck_font_12, LV_OPA_70);
  api->bind_click(parent,1);
}

void amsDetailSlot(lv_obj_t* cell, const PrinterTray* tray, bool feeding, int slotNumber, bool printing) {
  if (!cell) return;
  const bool present = tray && tray->present;
  const uint32_t rgb = present ? tray->rgb & 0xFFFFFF : C_TRACK;
  lv_obj_set_style_bg_color(cell, lv_color_hex(rgb), 0);
  lv_obj_set_style_bg_opa(cell, present ? LV_OPA_30 : LV_OPA_20, 0);
  lv_obj_set_style_border_width(cell, feeding ? 2 : 1, 0);
  lv_obj_set_style_border_color(cell, lv_color_hex(feeding ? BAMBU_CARD_BLUE : C_TILE_LINE), 0);
  const bool spoolCard = lv_obj_get_child_count(cell) >= 3;
  lv_obj_t* material = lv_obj_get_child(cell, spoolCard ? 1 : 0);
  lv_obj_t* remaining = lv_obj_get_child(cell, spoolCard ? 2 : 1);
  if (!material || !remaining) return;
  lv_label_set_text(material, present ? (tray->type[0] ? tray->type : "Loaded") : "Empty");
  char amount[12];
  if (!present) amount[0] = '\0';
  else if (tray->remain < 0) snprintf(amount, sizeof(amount), "?");
  else snprintf(amount, sizeof(amount), "%d%%", tray->remain);
  lv_label_set_text(remaining, amount);
  if (lv_obj_get_child_count(cell) >= 3) {
    auto* spool = lv_obj_get_child(cell, 0);
    reelState(spool, tray, feeding && printing);
    lv_obj_set_style_bg_color(cell, lv_color_hex(feeding ? modernColour(0x294C6D) : modernColour(0x14273C)), 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(cell, lv_color_hex(feeding ? modernColour(0x76B9FF) : modernColour(0x37536C)), 0);
    setText(material, String("A") + String(slotNumber) + " · " +
      (present ? (tray->type[0] ? String(tray->type) : "Loaded") : "Empty"));
    setText(remaining, feeding ? "In use" : present ? (tray->remain >= 0 ? String(amount) : String("Ready")) : "");
    lv_obj_set_style_text_color(remaining, lv_color_hex(feeding ? modernColour(0x85C4FF) : C_DIM), 0);
    lv_obj_set_style_text_color(material, lv_color_hex(C_TEXT), 0);
    return;
  }
  lv_obj_set_style_text_color(material, lv_color_hex(C_TEXT), 0);
  lv_obj_set_style_text_color(remaining,
     lv_color_hex(present && tray->remain >= 0 && tray->remain <= 10
                     ? (s_theme == THEME_DAYLIGHT ? 0xBC303B : PRN_ERROR) : C_DIM), 0);
}

void slotSet(lv_obj_t* slot, const PrinterTray* tray, bool selected, int slotNumber) {
  if (!slot) return;
  lv_obj_t* txt = lv_obj_get_child(slot, 0);
  const bool present = tray && tray->present;
  const uint32_t colour = present ? tray->rgb & 0xFFFFFF : 0x303748;
  lv_obj_set_style_bg_color(slot, lv_color_hex(colour), 0);
  lv_obj_set_style_bg_opa(slot, present ? LV_OPA_COVER : LV_OPA_50, 0);
  lv_obj_set_style_border_width(slot, selected ? 2 : 1, 0);
  lv_obj_set_style_border_color(slot, lv_color_hex(selected ? PRN_VIOLET : 0x535D75), 0);
  const uint32_t brightness = ((colour >> 16) & 255) * 299 +
                              ((colour >> 8) & 255) * 587 +
                              (colour & 255) * 114;
  lv_obj_set_style_text_color(txt,
      lv_color_hex(present && brightness > 150000 ? 0x131725 : 0xFFFFFF), 0);
  const String text = String(slotNumber) + " " +
    (present ? (tray->type[0] ? String(tray->type) : "Loaded") : "Empty");
  lv_label_set_text(txt, text.c_str());
}

void makeAms(TileRt& r, lv_obj_t* parent, bool slots) {
  configureTile(parent);
  const bool header = !slots && dashboardBambu(*r.def);
  lv_obj_t* heading = parent;
  if (header) {
    heading = box(parent, LV_FLEX_FLOW_ROW);
    r.bambuParts[0] = heading;
    lv_obj_set_width(heading, lv_pct(100));
    lv_obj_set_height(heading, LV_SIZE_CONTENT);
    lv_obj_set_flex_align(heading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(heading, 6, 0);
  }
  r.name = label(heading, &deck_font_14);
  lv_label_set_text(r.name, r.def->label.c_str());
  r.sub = label(heading, &deck_font_20);
  if (header) {
    lv_obj_set_flex_grow(r.name, 0);
    lv_obj_set_width(r.name, LV_SIZE_CONTENT);
    lv_obj_set_width(r.sub, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(r.sub, LV_TEXT_ALIGN_LEFT, 0);
  }
  r.detail = label(parent, &deck_font_12, LV_OPA_70);
  if (!slots) {
    if (!dashboardBambu(*r.def)) return;
    // Single AMS unit: compact filament cards with material and remaining %.
    // Existing summary text remains visible in small tiles.
    r.rows = box(parent, LV_FLEX_FLOW_ROW);
    lv_obj_set_width(r.rows, lv_pct(100));
    lv_obj_set_flex_grow(r.rows, 1);
    lv_obj_set_style_pad_column(r.rows, 5, 0);
    for (int i = 0; i < PRN_AMS_SLOTS; ++i) {
      lv_obj_t* cell = box(r.rows, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_style_pad_left(cell,4,0); lv_obj_set_style_pad_right(cell,4,0); lv_obj_set_style_pad_top(cell,4,0); lv_obj_set_style_pad_bottom(cell,4,0);
      lv_obj_set_style_pad_row(cell, 2, 0);
      lv_obj_set_style_radius(cell, 9, 0);
      lv_obj_set_style_border_width(cell, 1, 0);
      lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
      lv_obj_t* material = label(cell, &deck_font_12);
      lv_obj_set_width(material, lv_pct(100));
      lv_obj_t* remaining = label(cell, &deck_font_12, LV_OPA_70);
      lv_obj_set_width(remaining, lv_pct(100));
      if (cinematicBambu(*r.def)) {
        auto* spool = lv_obj_create(cell);
        lv_obj_remove_style_all(spool);
        lv_obj_remove_flag(spool, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
        reelBuild(spool);
        reelSize(spool, 32);
        lv_obj_move_to_index(spool, 0);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_text_align(material, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_align(remaining, LV_TEXT_ALIGN_CENTER, 0);
      }
    }
    return;
  }
  lv_obj_set_style_text_font(r.sub, &deck_font_14, 0);
  r.rows = box(parent, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_width(r.rows, lv_pct(100));
  lv_obj_set_flex_grow(r.rows, 1);
  for (int i = 0; i < 8; i++) {
    lv_obj_t* cell = box(r.rows, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_left(cell, 4, 0);
    lv_obj_set_style_pad_right(cell, 4, 0);
    lv_obj_set_style_pad_top(cell, 3, 0);
    lv_obj_set_style_pad_bottom(cell, 3, 0);
    lv_obj_set_style_radius(cell, 6, 0);
    lv_obj_set_style_border_width(cell, 1, 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
    lv_obj_t* txt = label(cell, &deck_font_12);
    lv_obj_set_width(txt, lv_pct(100));
  }
}
}  // namespace

void makeBambu(TileRt& r, lv_obj_t* parent, size_t index) {
  const String& kind = r.def->sub;
  if (kind == "hero") makeHero(r, parent);
  else if (kind == "summary") makeSummary(r, parent);
  else if (kind == "nozzle_left" || kind == "nozzle_right" ||
           kind == "bed" || kind == "chamber" || kind == "temperatures")
    makeTemperature(r, parent);
  else if (kind == "filament") makeFilament(r, parent);
  else if (kind == "layer") makeLayer(r, parent);
  else if (kind == "light") makeLight(r, parent, index);
  else makeAms(r, parent, kind == "slots");
  styleBambuCard(r);
  if (kind != "light" && !(kind == "hero" && cinematicBambu(*r.def))) lv_obj_remove_flag(parent, LV_OBJ_FLAG_CLICKABLE);
  // New tiles need an initial snapshot even if printer state has not changed.
  // Rebuilding pages otherwise leaves them at their placeholder values.

}

void fitBambu(TileRt& r, int cw, int ch) {
  if (cw <= 0 || ch <= 0) return;
  const bool large = roomyWidget(cw, ch);
  const bool tall = large && ch >= 150;
  const String& kind = r.def->sub;
  if (r.name) lv_obj_set_style_text_font(r.name, large ? &deck_font_20 :
      (kind == "light" || kind == "ams" || kind == "slots") ? &deck_font_14 : &deck_font_12, 0);
  const bool temperature = kind == "nozzle_left" || kind == "nozzle_right" ||
                           kind == "bed" || kind == "chamber" || kind == "temperatures";
  if (r.detail && !(kind == "hero" && cinematicBambu(*r.def))) lv_obj_set_style_text_font(r.detail, large ? &deck_font_20 :
                                         temperature ? &deck_font_14 : &deck_font_12, 0);
  if (kind == "hero" && cinematicBambu(*r.def)) {
    r.bambuCompactHero = ch < 170;
    if (r.bambuCompactHero) {
      const bool full = cw >= 225 && ch >= 72;
      const bool preview = full && cw >= 280 && ch >= 90 && officeBambuCamera().length();
      // Wide P4 tiles can be short yet have ample room for bigger readings.
      const bool broad = large && cw >= 450;
      const bool generous = broad && ch >= 135;
      // Status is a badge, not the primary reading. Keep it understated.
      const auto* badgeFont = broad ? &deck_font_14 : &deck_font_12;
      const auto* modelFont = broad ? &deck_font_20 : &deck_font_12;
      const auto* jobFont = generous ? &deck_font_28 : broad ? &deck_font_20 : &deck_font_14;
      const auto* timeFont = generous ? &lv_font_montserrat_40 : &deck_font_28;
      const auto* etaFont = broad ? &deck_font_20 : &deck_font_12;
      const auto* pctFont = generous ? &lv_font_montserrat_40 : broad ? &deck_font_28 : &deck_font_20;
      const int barH = broad ? 8 : 5;
      const int readingH = broad ? LV_MAX(lv_font_get_line_height(timeFont),lv_font_get_line_height(pctFont))+4 : 32;
      const int barY = LV_MAX(0, ch - barH);
      const int bottomY = LV_MAX(0, barY - (broad ? readingH+6 : 34));
      const int modelW = full ? (broad ? 72 : 38) : 0;
      const int badgeW = LV_MIN(cw, broad ? 112 : 86);
      const int pctW = broad ? 130 : 55;
      auto place = [&](lv_obj_t* o, int x, int y, int w, int h, const lv_font_t* f) {
        lv_obj_set_style_text_font(o, f, 0);
        lv_obj_set_pos(o, x, y);
        lv_obj_set_size(o, LV_MAX(1, w), LV_MAX(1, h));
      };
      const int badgeH = lv_font_get_line_height(badgeFont) + (broad ? 8 : 6);
      place(r.name, 0, 0, badgeW, badgeH, badgeFont);
      lv_obj_set_style_radius(r.name, 6, 0);
      lv_obj_set_style_pad_left(r.name,4,0); lv_obj_set_style_pad_right(r.name,4,0);
      lv_obj_set_style_pad_top(r.name,2,0); lv_obj_set_style_pad_bottom(r.name,2,0);
      lv_obj_set_style_text_align(r.name, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_bg_opa(r.name, LV_OPA_COVER, 0);
      place(r.sub, badgeW + 5, 2, cw - badgeW - modelW - 10, LV_MAX(badgeH,lv_font_get_line_height(jobFont)), jobFont);
      toggleVisible(r.sub, cw > badgeW + modelW + 30);
      place(r.bambuModel, cw - modelW, 2, modelW, LV_MAX(badgeH,lv_font_get_line_height(modelFont)), modelFont);
      lv_obj_set_style_text_align(r.bambuModel, LV_TEXT_ALIGN_RIGHT, 0);
      toggleVisible(r.bambuModel, full);
      for (int i : {0, 1, 2, 6}) toggleVisible(r.bambuParts[i], false);
      const int timeW= broad ? LV_MIN(cw/3, generous ? 280 : 220) : LV_MIN(156, LV_MAX(108,cw/3));
      place(r.bambuParts[3], 0, bottomY, timeW, readingH, timeFont);
      const int etaH=lv_font_get_line_height(etaFont)+2;
      place(r.bambuParts[4], timeW+2, bottomY + (broad ? LV_MAX(0,(readingH-etaH)/2) : 10), LV_MAX(1, cw-timeW-pctW-5), broad ? etaH : 22, etaFont);
      lv_obj_set_style_text_color(r.bambuParts[4], lv_color_hex(C_DIM), 0);
      toggleVisible(r.bambuParts[3], full);
      toggleVisible(r.bambuParts[4], full);
      place(r.bambuParts[5], full ? cw - pctW : 0, full ? bottomY + (broad ? LV_MAX(0,(readingH-lv_font_get_line_height(pctFont))/2) : 6) : badgeH + 2,
            full ? pctW : cw, broad ? readingH : 26, pctFont);
      lv_obj_set_style_text_align(r.bambuParts[5], full ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 0);
      const int warningW = broad ? 180 : 115;
      place(r.bambuParts[7], LV_MAX(0, cw - warningW), badgeH + 2, warningW, lv_font_get_line_height(badgeFont)+2, badgeFont);
      lv_obj_set_pos(r.viz, 0, barY);
      lv_obj_set_size(r.viz, cw, barH);
      const bool showPreview = preview && (!broad || bottomY-badgeH >= 37);
      toggleVisible(r.chip, showPreview);
      if (showPreview) {
        const int artW = LV_MIN(broad ? 240 : 112, cw / 3);
        lv_obj_set_pos(r.chip, cw - artW, badgeH + 3);
        lv_obj_set_size(r.chip, artW, LV_MAX(32, bottomY - badgeH - 5));
        lv_obj_set_style_clip_corner(r.chip, true, 0);
      }
      lv_obj_set_pos(r.bambuCompactFill, 0, 0);
      lv_obj_set_size(r.bambuCompactFill, (int)(cw * r.frac), ch);
      toggleVisible(r.bambuCompactFill, r.frac > 0);
      toggleVisible(r.bambuCompactHead, r.on);

      return;
    }
    toggleVisible(r.bambuCompactFill, false);
    toggleVisible(r.bambuCompactHead, false);
    toggleVisible(r.bambuModel, false);
    lv_obj_set_style_bg_opa(r.name, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_left(r.name,0,0); lv_obj_set_style_pad_right(r.name,0,0); lv_obj_set_style_pad_top(r.name,0,0); lv_obj_set_style_pad_bottom(r.name,0,0);
    lv_obj_set_style_text_align(r.name, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_style_text_align(r.bambuParts[5], LV_TEXT_ALIGN_LEFT, 0);
    const bool art = (cw >= 340 && ch >= 170) || (officeBambuCamera().length() && cw >= 240 && ch >= 120);
    const bool detail = ch >= 135;
    const bool spacious = ch >= 220 && cw >= 300;
    const int artW = art ? cw * 30 / 100 : 0;
    const int x = art ? artW + 14 : 0;
    const int w = LV_MAX(1, cw - x);
    auto place = [&](lv_obj_t* o, int y, int width, const lv_font_t* font, int left) {
      lv_obj_set_style_text_font(o, font, 0);
      lv_obj_set_size(o, LV_MAX(1, width), lv_font_get_line_height(font));
      lv_obj_set_pos(o, left, y);
    };
    toggleVisible(r.chip, art);
    if (art) { lv_obj_set_pos(r.chip, 0, 0); lv_obj_set_size(r.chip, artW, ch); lv_obj_set_style_clip_corner(r.chip, true, 0); }
    const auto* statusFont = spacious && large ? &deck_font_28 : spacious || large ? &deck_font_20 : &deck_font_12;
    const auto* pctFont = detail ? &lv_font_montserrat_40 : &deck_font_20;
    const int statusH = lv_font_get_line_height(statusFont);
    const int headerW = LV_MIN(w, spacious && large ? 200 : spacious || large ? 150 : 100);
    const int alertW = w >= 360 ? (large ? 140 : 90) : 0;
    place(r.name, 0, headerW, statusFont, x);
    place(r.sub, 0, LV_MAX(1, w - headerW - alertW - 4), statusFont, x + headerW + 4);
    toggleVisible(r.sub, w > headerW + alertW + 30);
    lv_obj_set_style_text_color(r.sub, lv_color_hex(C_TEXT), 0);
    const int pctY = statusH + (spacious ? 12 : 3);
    place(r.bambuParts[5], pctY, w, pctFont, x);
    const int barY = detail ? pctY + lv_font_get_line_height(pctFont) + 10 : ch - 5;
    lv_obj_set_pos(r.viz, x, barY);
    lv_obj_set_size(r.viz, w, detail ? 8 : 4);
    const int labelY = barY + (spacious ? 22 : 8);
    const bool three = w >= 345;
    const int columns = three ? 3 : 2;
    const int colW = w / columns;
    const auto* captionFont = large && colW >= 150 ? &deck_font_20 : &deck_font_14;
    const auto* valueFont = spacious && large && colW >= 180 ? &lv_font_montserrat_40 : spacious || large ? &deck_font_28 : &deck_font_14;
    const bool captions = detail && (large ? labelY + lv_font_get_line_height(captionFont) + 4 + lv_font_get_line_height(valueFont) <= ch : labelY + 53 <= ch);
    const int lowerY = labelY + (captions ? lv_font_get_line_height(captionFont) + 4 : 0);
    const bool lower = detail && lowerY + lv_font_get_line_height(valueFont) <= ch;
    place(r.bambuParts[0], labelY, colW - 4, captionFont, x);
    place(r.bambuParts[1], labelY, colW - 4, captionFont, x + colW);
    place(r.bambuParts[2], labelY, colW - 4, captionFont, x + 2 * colW);
    for (int part : {0, 1, 2}) lv_obj_set_style_text_color(r.bambuParts[part], lv_color_hex(C_DIM), 0);
    toggleVisible(r.bambuParts[0], captions && lower);
    toggleVisible(r.bambuParts[1], captions && lower);
    toggleVisible(r.bambuParts[2], captions && lower && three);
    place(r.bambuParts[3], lowerY, colW - 4, valueFont, x);
    place(r.bambuParts[4], lowerY, colW - 4, valueFont, x + colW);
    place(r.bambuParts[6], lowerY, colW - 4, large ? valueFont : spacious ? &deck_font_20 : &deck_font_12, x + 2 * colW);
    lv_obj_set_style_text_color(r.bambuParts[4], lv_color_hex(modernColour(0x8DC5FF)), 0);
    toggleVisible(r.bambuParts[3], lower);
    toggleVisible(r.bambuParts[4], lower);
    toggleVisible(r.bambuParts[6], lower && three);
    place(r.bambuParts[7], 0, LV_MAX(1, alertW), &deck_font_12, x + w - alertW);
    return;
  }
  if (kind == "hero") {
    for (int part : {1, 4, 7})
      lv_obj_set_style_text_font(r.bambuParts[part], large ? &deck_font_20 : &deck_font_12, 0);
    // The original renderer hides ETA / printer name on narrow layouts.
    toggleVisible(r.bambuParts[1], cw >= 185);
    toggleVisible(r.bambuParts[4], cw >= 265);
    if (cw < 325) toggleVisible(r.bambuParts[7], false);
    lv_obj_set_style_text_font(r.bambuParts[3],
                              tall ? &lv_font_montserrat_40 : ch >= 72 ? &deck_font_28 : &deck_font_20, 0);
    lv_obj_set_style_text_font(r.bambuParts[5],
                              tall ? &deck_font_28 : ch >= 66 ? &deck_font_20 : &deck_font_14, 0);
  } else if (kind == "nozzle_left" || kind == "nozzle_right" ||
             kind == "bed" || kind == "chamber" || kind == "temperatures") {
    const bool compact = ch < 50;
    if (cw < 150 && !compact) {
      auto* reading = r.bambuParts[0];
      lv_obj_set_layout(r.obj, LV_LAYOUT_NONE);
      const auto* small = &deck_font_12;
      const int headingH = lv_font_get_line_height(small);
      const int detailH = headingH;
      const int barH = 3;
      const auto* valueFont = ch >= headingH + lv_font_get_line_height(&deck_font_28) + detailH + barH + 6 && cw >= 90
          ? &deck_font_28 : &deck_font_20;
      const int valueH = lv_font_get_line_height(valueFont);
      lv_obj_set_style_text_font(r.name, small, 0);
      lv_obj_set_pos(r.name, 0, 0);
      lv_obj_set_size(r.name, cw, headingH);
      lv_obj_set_flex_flow(reading, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_flex_align(reading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
      lv_obj_set_style_pad_row(reading, 1, 0);
      lv_obj_set_pos(reading, 0, headingH + 1);
      lv_obj_set_size(reading, cw, LV_MAX(1, ch - headingH - barH - 3));
      lv_obj_set_style_text_font(r.sub, valueFont, 0);
      lv_obj_set_size(r.sub, cw, valueH);
      lv_obj_set_flex_grow(r.detail, 0);
      lv_obj_set_style_text_font(r.detail, small, 0);
      lv_obj_set_size(r.detail, cw, detailH);
      lv_obj_set_style_text_align(r.detail, LV_TEXT_ALIGN_LEFT, 0);
      toggleVisible(r.detail, ch >= headingH + valueH + detailH + barH + 5);
      lv_obj_remove_flag(r.viz, LV_OBJ_FLAG_FLOATING);
      lv_obj_set_pos(r.viz, 0, ch - barH);
      lv_obj_set_size(r.viz, cw, barH);
      return;
    }
    // Restore row geometry when expanding a previously narrow tile.
    lv_obj_set_flex_flow(r.obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_flow(r.bambuParts[0], LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r.bambuParts[0], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_size(r.name, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_size(r.sub, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_size(r.detail, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(r.detail, 0);
    lv_obj_set_size(r.viz, lv_pct(100), 3);
    if (cinematicBambu(*r.def) && ch >= 110 && cw >= 150) {
      lv_obj_set_layout(r.obj, LV_LAYOUT_NONE);
      lv_obj_set_pos(r.name, 0, 0);
      lv_obj_set_width(r.name, cw);
      lv_obj_set_pos(r.bambuParts[0], 0, ch / 2 - 30);
      lv_obj_set_size(r.bambuParts[0], cw, 58);
      lv_obj_set_flex_align(r.bambuParts[0], LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_text_font(r.sub, &lv_font_montserrat_40, 0);
      lv_obj_set_flex_grow(r.detail, 1);
      lv_obj_set_style_text_align(r.detail, LV_TEXT_ALIGN_RIGHT, 0);
      lv_obj_set_style_text_font(r.detail, cw >= 230 ? &deck_font_20 : &deck_font_12, 0);
      toggleVisible(r.detail, true);
      lv_obj_set_pos(r.viz, 0, ch - 18);
      lv_obj_set_size(r.viz, cw, 8);
      return;
    }
    lv_obj_set_style_text_font(r.sub, tall ? &lv_font_montserrat_40 : ch >= 67 && cw >= 88 ?
                              &deck_font_28 : &deck_font_20, 0);
    toggleVisible(r.detail, cw >= 75 && !compact);
    if (compact) {
      lv_obj_set_flex_flow(r.obj, LV_FLEX_FLOW_ROW);
      lv_obj_set_flex_align(r.obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_column(r.obj, 4, 0);
      lv_obj_set_width(r.name, LV_SIZE_CONTENT);
      lv_obj_set_flex_grow(r.bambuParts[0], 1);
      lv_obj_add_flag(r.viz, LV_OBJ_FLAG_FLOATING);
      lv_obj_align(r.viz, LV_ALIGN_BOTTOM_MID, 0, 0);
    } else {
      lv_obj_set_flex_flow(r.obj, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_style_pad_row(r.obj, 3, 0);
      lv_obj_set_width(r.name, lv_pct(100));
      lv_obj_set_width(r.bambuParts[0], lv_pct(100));
      lv_obj_remove_flag(r.viz, LV_OBJ_FLAG_FLOATING);
    }
  } else if (kind == "summary") {
    lv_obj_set_style_text_font(r.sub, tall ? &lv_font_montserrat_40 : cw >= 120 && ch >= 65 ? &deck_font_28 : &deck_font_20, 0);
    toggleVisible(r.detail, ch >= 70);
    toggleVisible(r.viz, ch >= 45);
  } else if (kind == "ams" && r.rows) {
    // In a compact single-row tile keep the original AMS status readable.
    const bool details = cw >= 150 && ch >= 112;
    const bool wideHeader = cw >= 210;
    if (r.bambuParts[0]) {
      lv_obj_set_flex_flow(r.bambuParts[0], wideHeader ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
      lv_obj_set_flex_grow(r.name, 0);
      lv_obj_set_width(r.name, wideHeader ? LV_SIZE_CONTENT : lv_pct(100));
      lv_obj_set_width(r.sub, wideHeader ? LV_SIZE_CONTENT : lv_pct(100));
      lv_obj_set_style_text_align(r.sub, LV_TEXT_ALIGN_LEFT, 0);
      lv_obj_set_style_text_font(r.sub, large ? &deck_font_20 : &deck_font_12, 0);
    }
    const bool expanded = large && cw >= 500 && ch >= 180;
    const auto* headerFont = expanded && ch >= 260 ? &deck_font_28 : &deck_font_20;
    if(expanded){
      lv_obj_set_style_text_font(r.name,headerFont,0);
      lv_obj_set_style_text_font(r.sub,headerFont,0);
    }
    const int reserved = expanded ? lv_font_get_line_height(headerFont) + 16 : wideHeader ? (tall ? 52 : 40) : (tall ? 82 : 62);
    const int cellWidth = LV_MAX(32, (cw - 15) / 4);
    const int cellHeight = LV_MAX(48, ch - reserved);
    toggleVisible(r.rows, details);
    for (int i = 0; i < PRN_AMS_SLOTS; ++i) {
      lv_obj_t* cell = lv_obj_get_child(r.rows, i);
      if (!cell) continue;
      lv_obj_set_size(cell, cellWidth, cellHeight);
      const bool spoolCard = cinematicBambu(*r.def) && lv_obj_get_child_count(cell) >= 3;
      const auto* materialFont = expanded && cellWidth >= 275 && cellHeight >= 215 ? &deck_font_28 : tall && cw >= 360 ? &deck_font_20 : &deck_font_12;
      // Secondary slot status/remaining text should be smaller than material.
      const auto* remainingFont = expanded ? (materialFont == &deck_font_28 ? &deck_font_20 : &deck_font_14) : materialFont;
      lv_obj_set_style_text_font(lv_obj_get_child(cell, spoolCard ? 1 : 0), materialFont, 0);
      lv_obj_set_style_text_font(lv_obj_get_child(cell, spoolCard ? 2 : 1), remainingFont, 0);
      if (spoolCard) {
        auto* spool = lv_obj_get_child(cell, 0);
        const int labelSpace = expanded ? lv_font_get_line_height(materialFont) + lv_font_get_line_height(remainingFont) + 24 : tall && cw >= 360 ? 56 : 35;
        const int diameter = LV_MAX(12, LV_MIN(cellWidth - 12, cellHeight - labelSpace));
        const int reelDiameter = LV_MAX(12, LV_MIN(diameter, cellWidth * (expanded ? 80 : 68) / 100));
        lv_obj_set_style_pad_row(cell, expanded ? 6 : 2, 0);
        reelSize(spool, expanded ? reelDiameter : LV_MIN(96, reelDiameter));
      }
    }
    toggleVisible(r.detail, !details);
  } else if (kind == "filament") {
    const bool narrow = cw < 140;
    const bool stacked = narrow && ch >= 50;
    lv_obj_set_flex_flow(r.obj, stacked ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r.obj, stacked ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(r.obj, 2, 0);
    lv_obj_set_style_pad_column(r.obj, narrow ? 4 : 10, 0);
    auto* col = r.bambuParts[0];
    lv_obj_set_flex_grow(col, stacked ? 0 : 1);
    lv_obj_set_width(col, stacked ? lv_pct(100) : LV_SIZE_CONTENT);
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    const auto* valueFont = narrow ? &deck_font_12 : tall ? &deck_font_28 : ch >= 62 ? &deck_font_20 : &deck_font_14;
    const int valueH = lv_font_get_line_height(valueFont);
    const int reelLimit = large && cw >= 260 && ch >= 125 ? LV_MIN(cw*40/100,ch*75/100) : narrow ? 28 : tall ? 72 : 44;
    const int diameter = LV_MAX(12, LV_MIN(reelLimit,
                         stacked ? ch - valueH - 10 : ch - 7));
    if (cinematicBambu(*r.def)) reelSize(r.chip, diameter);
    else lv_obj_set_size(r.chip, diameter, diameter);
    lv_obj_set_style_text_font(r.sub, valueFont, 0);
    lv_obj_set_size(r.sub, lv_pct(100), valueH);
    lv_obj_set_style_text_align(r.sub, stacked ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
    toggleVisible(r.name, !narrow && ch >= 48);
    if (cw < 180 || ch < 55)
      for (int i = 1; i <= 3; ++i) toggleVisible(r.bambuParts[i], false);
  } else if (kind == "layer") {
    if (cinematicBambu(*r.def) && r.bambuParts[0]) {
      // Mirror the nozzle and bed cards: heading, one horizontal reading,
      // and a bottom progress bar. Compact cards combine both counts.
      auto* reading = r.bambuParts[0];
      const bool expanded = ch >= 110 && cw >= 150;
      lv_obj_set_layout(r.obj, LV_LAYOUT_NONE);
      lv_obj_set_width(r.name, cw);
      lv_obj_set_pos(r.name, 0, 0);
      lv_obj_set_width(reading, cw);
      lv_obj_set_style_pad_column(reading, 4, 0);
      lv_obj_set_flex_grow(r.detail, expanded ? 1 : 0);
      lv_obj_set_style_text_align(r.detail, LV_TEXT_ALIGN_RIGHT, 0);
      lv_obj_set_width(r.sub, expanded ? LV_SIZE_CONTENT : lv_pct(100));
      const auto* countFont = expanded ? &lv_font_montserrat_40 : ch >= 58 ? &deck_font_20 : &deck_font_14;
      lv_obj_set_style_text_font(r.sub, countFont, 0);
      lv_obj_set_style_text_font(r.detail, cw >= 230 ? &deck_font_20 : &deck_font_12, 0);
      const int headingH = lv_font_get_line_height(large ? &deck_font_20 : &deck_font_12);
      const int countH = lv_font_get_line_height(countFont);
      const bool heading = ch >= headingH + countH + 2;
      const int barH = expanded ? 8 : 3;
      const bool bar = ch >= countH + (heading ? headingH + 2 : 0) + barH + 2;
      const int top = heading ? headingH + 2 : 0;
      const int bottom = bar ? ch - barH - (expanded ? 10 : 2) : ch;
      const int readingH = LV_MAX(countH, bottom - top);
      lv_obj_set_size(reading, cw, readingH);
      lv_obj_set_pos(reading, 0, top);
      toggleVisible(r.name, heading);
      toggleVisible(r.detail, expanded);
      lv_obj_set_size(r.viz, cw, barH);
      lv_obj_set_pos(r.viz, 0, expanded ? ch - 18 : ch - barH);
      toggleVisible(r.viz, bar);
    } else {
      lv_obj_set_flex_flow(r.obj, LV_FLEX_FLOW_COLUMN);
      lv_obj_set_flex_grow(r.name, 0);
      lv_obj_set_width(r.name, lv_pct(100));
      lv_obj_set_width(r.sub, lv_pct(100));
      lv_obj_set_style_text_font(r.sub, ch >= 58 ? &deck_font_20 : &deck_font_14, 0);
      toggleVisible(r.name, ch >= 33);
      toggleVisible(r.detail, false);
    }

  } else if (kind == "light") {
    if (cinematicBambu(*r.def) && ch >= 110) {
      lv_obj_set_flex_align(r.obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
      lv_obj_set_style_pad_row(r.obj, 8, 0);
      const int diameter = LV_MIN(84, LV_MIN(cw - 8, ch / 2));
      lv_obj_set_size(r.chip, diameter, diameter);
      const auto glyph = iconCodepoint("mdi:lightbulb");
      const auto* font = iconFont(40);
      if (font && glyph) lv_obj_set_style_text_font(r.icon, font, 0);
      lv_obj_center(r.icon);
      lv_obj_set_style_text_font(r.name, &deck_font_20, 0);
      lv_obj_set_style_text_font(r.sub, &deck_font_20, 0);
      return;
    }
    lv_obj_set_size(r.chip, large ? 48 : 29, large ? 48 : 29);
    lv_obj_center(r.icon);
    lv_obj_set_style_text_font(r.sub, large ? &deck_font_20 : &deck_font_12, 0);
    // Reserve the actual label heights and gaps before showing the state.
    const int stateHeight=lv_font_get_line_height(large ? &deck_font_20 : &deck_font_12);
    const int nameHeight=lv_font_get_line_height(large ? &deck_font_20 : &deck_font_14);
    toggleVisible(r.sub, ch >= (large ? 48 : 29) + stateHeight + nameHeight + 8);
  } else if (kind == "slots" && r.rows) {
    const int columns = cw >= 220 ? 4 : 2;
    const int slotWidth = LV_MAX(1, (cw - (columns - 1) * 5) / columns);
    const int slotHeight = LV_MIN(large && ch >= 180 ? ch : tall ? 72 : 45, LV_MAX(24, (ch - (large ? 64 : 42)) / (8 / columns) - 4));
    for (int i = 0; i < 8; ++i) {
      lv_obj_t* cell = lv_obj_get_child(r.rows, i);
      lv_obj_set_size(cell, slotWidth, slotHeight);
      lv_obj_set_style_text_font(lv_obj_get_child(cell, 0), large && slotWidth >= 240 && slotHeight >= 65 ? &deck_font_28 : tall ? &deck_font_20 : &deck_font_12, 0);
    }
  }
}

void applyBambu(TileRt& r) {
  const String& kind = r.def->sub;
  // A PrinterState can contain multiple AMS units. Heap allocation avoids
  // exhausting the ESP32's task stack while applying the tile.
  PrinterState* state = new PrinterState();
  if (!state) return;
  const bool have = deck::printerHaRead(api->exchange->selection, *state);
  const bool online = have && state->link == PRN_ONLINE;
  const bool configured = api->exchange->selection[0]!=0;
  const bool known = configured && deck::printerHaKnown(api->exchange->selection);
  const bool powered = known && deck::printerHaPowered(api->exchange->selection);
  const char* waiting = !configured ? "Select printer" : known && !powered ? "Offline" : have && state->link == PRN_FAILED ? "Unavailable" : "Connecting";
  String customName=readField("display_name");
  if(customName.length())strlcpy(state->friendlyName,customName.c_str(),sizeof(state->friendlyName));

  if (kind == "hero") {
    const String status = !online ? waiting :
      !strcmp(state->gcodeState, "RUNNING") ? "PRINTING" :
      !strcmp(state->gcodeState, "PAUSE") ? "PAUSED" :
      !strcmp(state->gcodeState, "FINISH") ? "DONE" :
      !strcmp(state->gcodeState, "FAILED") ? "FAILED" : "READY";
    const bool hasError = online && (state->printError || state->hmsCount);
    const uint32_t statusColor = hasError ? PRN_ERROR :
      status == "PRINTING" ? (dashboardBambu(*r.def) ? dashboardAccent(*r.def) : PRN_VIOLET) :
      status == "PAUSED" ? PRN_HEAT :
      status == "FAILED" ? PRN_ERROR :
      status == "DONE" ? (dashboardBambu(*r.def) ? dashboardAccent(*r.def) : PRN_BLUE) : PRN_IDLE;
    const bool cinematic = cinematicBambu(*r.def);
    const bool compactHero = cinematic && r.bambuCompactHero;
    const bool hasJob = online && state->job[0] && status != "READY";
    setText(r.name, (hasError ? String("ERROR") : status) + (cinematic && !compactHero && (hasJob || (hasError && state->err[0])) ? ":" : ""));
    if (compactHero) {
      lv_obj_set_style_bg_color(r.name, lv_color_hex(statusColor), 0);
      lv_obj_set_style_text_color(r.name, lv_color_white(), 0);
    } else if (cinematicBambu(*r.def)) {
      lv_obj_set_style_text_color(r.name, lv_color_hex(status == "PRINTING" && !hasError ? 0x71DFB6 : statusColor), 0);
    } else lv_obj_set_style_bg_color(r.name, lv_color_hex(statusColor), 0);
    setText(r.sub, cinematic ? (hasJob ? String(state->job) : String("")) : online ? (state->job[0] ? String(state->job) : "Printer ready") : waiting);
    toggleVisible(r.bambuParts[7], online && state->door == 1 && r.fitW >= 325);
    if (online && hasError && state->err[0]) setText(r.sub, String(state->err));
    if (!cinematic) setText(r.bambuParts[1], "P1S");
    const bool active = online && (status == "PRINTING" || status == "PAUSED");
    setText(r.bambuParts[3], active ? duration(state->remainingMin) :
      online && status == "DONE" ? "Finished" : "--");
    String eta;
    if (active) {
      const time_t now = time(nullptr);
      if (now > 1609459200) {
        const time_t ending = now + time_t(state->remainingMin) * 60;
        struct tm local;
        localtime_r(&ending, &local);
        char tm[32];
        strftime(tm, sizeof(tm), "%H:%M", &local);
        if (cinematic) {
          struct tm today;
          localtime_r(&now, &today);
          const bool otherDay = today.tm_year != local.tm_year || today.tm_yday != local.tm_yday;
          char day[16] = "";
          if (otherDay) strftime(day, sizeof(day), "%a ", &local);
          eta = (compactHero ? String("ETA ") : String("")) + day + tm;
        } else eta = String("ETA ") + tm;
      }
    }
    setText(r.bambuParts[4], cinematic ? (status == "PAUSED" ? String("Paused") : eta.length() ? eta : String("--")) : eta);
    setText(r.bambuParts[5], active || status == "DONE" ?
      String(status == "DONE" ? 100 : state->progress) + "%" : "");
    setProgress(r.viz, active ? state->progress : status == "DONE" ? 100 : 0, statusColor);
    const int fill = active ? state->progress : status == "DONE" ? 100 : 0;
    if (cinematicBambu(*r.def)) {
      setText(r.bambuParts[5], online ? String(fill) + "%" : "--");
      setText(r.bambuParts[6], online && state->totalLayers ? String(state->layer) + " / " + String(state->totalLayers) : "--");
      lv_obj_set_style_text_color(r.bambuParts[5], lv_color_hex(C_TEXT), 0);
      lv_obj_set_style_text_color(r.bambuParts[6], lv_color_hex(C_DIM), 0);
      setProgress(r.viz, fill, dashboardAccent(*r.def));
      r.frac = (float)fill / 100.0f;
      r.on = online && status == "PRINTING";
      auto* tint = lv_obj_get_child(r.chip, 1);
      auto* head = lv_obj_get_child(r.chip, 3);
      toggleVisible(tint, !compactHero && fill > 0);
      lv_obj_set_size(tint, lv_pct(fill), lv_pct(100));
      toggleVisible(head, !compactHero && r.on);
      toggleVisible(r.bambuCompactFill, compactHero && fill > 0);
      toggleVisible(r.bambuCompactHead, compactHero && r.on);
      if (compactHero) {
        lv_obj_set_style_bg_color(r.bambuCompactFill, lv_color_hex(statusColor), 0);
        lv_obj_set_size(r.bambuCompactFill, lv_pct(fill), lv_pct(100));
        lv_obj_set_style_text_color(r.bambuParts[5], lv_color_hex(statusColor), 0);
      }
      const PrinterTray* spool = activeTray(*state);
      lv_obj_set_style_bg_color(head, lv_color_hex(spool ? spool->rgb & 0xFFFFFF : PRN_BLUE), 0);
      lv_obj_set_style_bg_color(r.bambuCompactHead, lv_color_hex(spool ? spool->rgb & 0xFFFFFF : PRN_BLUE), 0);
      delete state;

      return;
    }
    toggleVisible(r.chip, fill > 0);
    r.frac = (float)fill / 100.0f;
    r.on = active && fill > 0;
    toggleVisible(r.bambuParts[6], r.on);
    if (r.on) {
      const PrinterTray* spool = activeTray(*state);
      const uint32_t rgb = spool ? spool->rgb & 0xFFFFFF : PRN_BLUE;
      lv_obj_set_style_bg_color(r.bambuParts[6], lv_color_hex(rgb), 0);
      lv_obj_set_style_shadow_color(r.bambuParts[6], lv_color_hex(rgb), 0);
    }
    if (fill) {
      lv_obj_set_pos(r.chip, 0, 0);
      lv_obj_set_size(r.chip, lv_pct(fill), lv_pct(100));
      lv_obj_set_style_bg_color(r.chip, lv_color_hex(statusColor), 0);
    }
    lv_obj_set_style_text_color(r.bambuParts[5], lv_color_hex(statusColor), 0);
  } else if (kind == "nozzle_left" || kind == "nozzle_right" ||
             kind == "bed" || kind == "chamber" || kind == "temperatures") {
    float now = NAN, target = NAN, maximum = 300;
    const char* caption = r.def->label.c_str();
    if (kind == "nozzle_left" || kind == "nozzle_right") {
      const int nozzle = state->dualNozzle ?
         (kind == "nozzle_left" ? 1 : 0) : 0;
      if (!state->dualNozzle && kind == "nozzle_right") {
        caption = "No second nozzle";
      } else {
        now = state->nozzle[nozzle]; target = state->nozzleTarget[nozzle];
        if (!state->dualNozzle) caption = "Nozzle";
      }
    } else if (kind == "bed") {
      now = state->bed; target = state->bedTarget; maximum = 115;
    } else if (kind == "chamber") {
      now = state->chamber; maximum = 70;
    } else {
      now = state->nozzle[0]; target = state->nozzleTarget[0];
    }
    const bool heating = online && isfinite(target) && target > 0 && isfinite(now);
    const uint32_t colour = heating ? PRN_HEAT :
      dashboardBambu(*r.def) ? C_TEXT : PRN_INK;
    if (r.fitW < 150) {
      if (kind == "bed") caption = "Bed temp";
      else if (kind == "chamber") caption = "Chamber temp";
      else if (!state->dualNozzle && kind == "nozzle_right") caption = "No 2nd nozzle";
    }
    setText(r.name, caption);
    setText(r.sub, online ? tempText(now) : "--");
    setText(r.detail, heating ? (cinematicBambu(*r.def) ? String("Target ") + String(target, 0) + "°" : String("/") + String(target, 0)) : "");
    lv_obj_set_style_text_color(r.sub, lv_color_hex(colour), 0);
    setProgress(r.viz, online && isfinite(now) ?
      (int)(100 * now / (cinematicBambu(*r.def) ? maximum : heating ? target : maximum)) : 0,
      heating ? PRN_HEAT : dashboardBambu(*r.def) ? dashboardAccent(*r.def) : PRN_BLUE);
  } else if (kind == "summary") {
    const bool printing = online && (!strcmp(state->gcodeState, "RUNNING") ||
                                     !strcmp(state->gcodeState, "PAUSE"));
    const bool done = online && !strcmp(state->gcodeState, "FINISH");
    const String status = !online ? waiting : printing ?
        (!strcmp(state->gcodeState, "PAUSE") ? "Paused" : "Printing") :
        done ? "Done" : !strcmp(state->gcodeState, "FAILED") ? "Failed" : "Ready";
    setText(r.name, status);
    setText(r.sub, printing ? String(state->progress) + "%" : done ? "100%" : status);
    setText(r.detail, printing ? duration(state->remainingMin) + " remaining" :
            done ? "Finished" : "");
    setProgress(r.viz, printing ? state->progress : done ? 100 : 0,
                dashboardBambu(*r.def) ? dashboardAccent(*r.def) : PRN_BLUE);
  } else if (kind == "filament") {
    const PrinterTray* tray = online ? activeTray(*state) : nullptr;
    if (cinematicBambu(*r.def)) reelState(r.chip, tray, online && !strcmp(state->gcodeState, "RUNNING"));
    if (tray) {
      const uint32_t rgb = tray->rgb & 0xFFFFFF;
      if (!cinematicBambu(*r.def)) {
        lv_obj_set_style_bg_color(r.chip, lv_color_hex(rgb), 0);
        lv_obj_set_style_bg_opa(r.chip, tray->alpha < 128 ? LV_OPA_50 : LV_OPA_COVER, 0);
      }
      const String place = state->activeUnit == 254 ? "External spool" :
        "AMS " + String(state->activeUnit + 1) + ", slot " + String(state->activeSlot + 1);
      setText(r.name, place);
      setText(r.sub, tray->type[0] ? String(tray->type) : "Filament");
      toggleVisible(r.viz, tray->remain >= 0 && (r.fitW >= 140 || api->render_height >= 64));
      setProgress(r.viz, tray->remain >= 0 ? tray->remain : 0, rgb);
    } else {
      if (!cinematicBambu(*r.def)) {
        lv_obj_set_style_bg_color(r.chip, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(r.chip, LV_OPA_20, 0);
      }
      setText(r.name, online ? String(state->amsCount) + " AMS unit(s)" : "");
      setText(r.sub, online ? "Not feeding" : "--");
      toggleVisible(r.viz, false);
    }
    // Job mapping is ordered by the slicer. Show subsequent distinct loaded
    // colours only when the current job/AMS slot can be matched to that map.
    for (int i = 1; i <= 3; ++i) toggleVisible(r.bambuParts[i], false);
    if (dashboardBambu(*r.def) && online && tray && state->mapCount &&
        lv_obj_get_content_width(r.obj) >= 180 && lv_obj_get_content_height(r.obj) >= 55) {
      int current = -1;
      for (int k = 0; k < (int)state->mapCount && k < PRN_MAP_MAX; ++k) {
        const uint16_t entry = state->map[k];
        const uint8_t rawUnit = (uint8_t)(entry >> 8), slot = (uint8_t)entry;
        if (state->activeUnit >= state->amsCount || slot != state->activeSlot) continue;
        if (rawUnit == state->ams[state->activeUnit].id) { current = k; break; }
      }
      int swatches = 0;
      for (int k = current + 1; current >= 0 && k < (int)state->mapCount &&
                                      k < PRN_MAP_MAX && swatches < 3; ++k) {
        const uint8_t unitId = (uint8_t)(state->map[k] >> 8);
        const uint8_t slot = (uint8_t)state->map[k];
        if (slot >= PRN_AMS_SLOTS) continue;
        const PrinterTray* future = nullptr;
        for (unsigned u = 0; u < state->amsCount && !future; ++u)
          if (state->ams[u].present && state->ams[u].id == unitId &&
              slot < state->ams[u].slots && state->ams[u].tray[slot].present)
            future = &state->ams[u].tray[slot];
        if (!future) continue;
        if (future->rgb == tray->rgb) continue;
        lv_obj_t* chip = r.bambuParts[++swatches];
        if (!chip) break;
        lv_obj_set_style_bg_color(chip, lv_color_hex(future->rgb & 0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(chip, future->alpha < 128 ? LV_OPA_50 : LV_OPA_COVER, 0);
        toggleVisible(chip, true);
      }
    }
  } else if (kind == "layer") {
    const bool expanded = cinematicBambu(*r.def) && lv_obj_get_content_height(r.obj) >= 110 && lv_obj_get_content_width(r.obj) >= 150;
    const bool known = online && state->totalLayers;
    setText(r.sub, known ? String(state->layer) +
      (expanded ? String("") : String(" / ") + String(state->totalLayers)) : String("--"));
    setText(r.detail, known && expanded ? String("of ") + String(state->totalLayers) : "");
    if (r.viz) setProgress(r.viz, online && state->totalLayers ? (int)(100UL * state->layer / state->totalLayers) : 0, dashboardAccent(*r.def));
  } else if (kind == "light") {
    const bool lit = online && state->light == 1;
    const uint32_t colour = lit ? PRN_HEAT :
      dashboardBambu(*r.def) ? dashboardAccent(*r.def) : PRN_VIOLET;
    lv_obj_set_style_bg_color(r.chip, lv_color_hex(cinematicBambu(*r.def) ? modernColour(0x29445F) : colour), 0);
    if (cinematicBambu(*r.def)) lv_obj_set_style_text_color(r.icon, lv_color_hex(lit ? PRN_HEAT : PRN_IDLE), 0);
    setText(r.sub, !online ? waiting : state->light < 0 ? "Unavailable" :
      lit ? "On" : "Off");
  } else if (kind == "ams" || kind == "slots") {
    const int chosen = constrain((int)r.def->bambuAmsUnit - 1, 0, PRN_AMS_UNITS - 1);
    const PrinterAmsUnit* selected = online && chosen < state->amsCount &&
                                    state->ams[chosen].present ? &state->ams[chosen] : nullptr;
    if (kind == "ams" && dashboardBambu(*r.def)) {
      const String heading = r.def->label.length() ? r.def->label :
              "AMS " + String(r.def->bambuAmsUnit);
      setText(r.name, heading + (r.bambuParts[0] ? ":" : ""));
      String info;
      if (selected) {
        if (selected->humidity <= 100) info = String(selected->humidity) + "% RH";
        if (isfinite(selected->temp)) {
          if (info.length()) info += " · ";
          info += String(selected->temp, 0) + "°C";
        }
      }
      setText(r.sub, info.length() ? info : online ? "No AMS data" : waiting);
      unsigned loaded = 0;
      if (selected)
        for (unsigned i = 0; i < selected->slots && i < PRN_AMS_SLOTS; ++i)
          if (selected->tray[i].present) ++loaded;
      setText(r.detail, selected ? String(loaded) + " slots loaded" : "");
      if (r.rows)
        for (int i = 0; i < PRN_AMS_SLOTS; ++i) {
          lv_obj_t* cell = lv_obj_get_child(r.rows, i);
          toggleVisible(cell, selected && i < selected->slots);
          if (selected && i < selected->slots)
            amsDetailSlot(cell, &selected->tray[i],
              state->activeUnit == chosen && state->activeSlot == i, i + 1,
               !strcmp(state->gcodeState, "RUNNING"));
        }
    } else {
      setText(r.sub, online ? String(state->amsCount) + " AMS unit(s)" : waiting);
      String info;
      if (selected) {
        unsigned loaded = 0;
        for (unsigned i = 0; i < selected->slots && i < PRN_AMS_SLOTS; ++i)
          if (selected->tray[i].present) ++loaded;
        info = String(loaded) + " slots loaded";
        if (selected->humidity <= 100) info += " · " + String(selected->humidity) + "% RH";
      }
      setText(r.detail, info);
    }
    if (kind == "slots" && r.rows) {
      unsigned count = 0;
      for (unsigned u = 0; online && u < state->amsCount && count < 8; ++u) {
        const PrinterAmsUnit& unit = state->ams[u];
        if (!unit.present) continue;
        for (unsigned i = 0; i < unit.slots && i < PRN_AMS_SLOTS && count < 8; ++i) {
          lv_obj_t* cell = lv_obj_get_child(r.rows, count++);
          slotSet(cell, &unit.tray[i],
                  state->activeUnit == u && state->activeSlot == i,
                  (int)(u * 4 + i + 1));
          toggleVisible(cell, true);
        }
      }
      for (; count < 8; ++count)
        toggleVisible(lv_obj_get_child(r.rows, count), false);
    }
  }
  delete state;

}


namespace {
struct Kind {char key[20];char title[32];};
constexpr Kind kinds[]={{"hero","Printer status"},{"summary","Printer summary"},{"temperatures","Temperatures"},{"nozzle_left","Left nozzle"},{"nozzle_right","Right nozzle"},{"bed","Bed temperature"},{"chamber","Chamber temperature"},{"filament","Filament"},{"layer","Print layers"},{"light","Chamber light"},{"ams","AMS"},{"slots","AMS slots"}};
struct Path {uint8_t depth=0;uint8_t index[8]{};bool present=false;};
struct Shape {Path paths[18];bool ready=false;};
Shape shapes[12][2]{};
bool findPath(lv_obj_t* parent,lv_obj_t* target,Path& path,unsigned depth=0) {
  if(parent==target){path.depth=depth;path.present=true;return true;}
  if(depth>=8)return false;
  for(uint32_t i=0;i<lv_obj_get_child_count(parent)&&i<256;++i){
    path.index[depth]=i;
    if(findPath(lv_obj_get_child(parent,i),target,path,depth+1))return true;
  }
  return false;
}
lv_obj_t* resolve(lv_obj_t* root,const Path& p) {
  if(!p.present)return nullptr;
  for(unsigned i=0;i<p.depth&&root;++i)root=lv_obj_get_child(root,p.index[i]);
  return root;
}
void mapFields(TileRt& r,Shape& shape,bool capture) {
  lv_obj_t** fields[]={&r.name,&r.sub,&r.detail,&r.icon,&r.chip,&r.viz,&r.rows,&r.bambuModel,&r.bambuCompactFill,&r.bambuCompactHead,
    &r.bambuParts[0],&r.bambuParts[1],&r.bambuParts[2],&r.bambuParts[3],&r.bambuParts[4],&r.bambuParts[5],&r.bambuParts[6],&r.bambuParts[7]};
  for(unsigned i=0;i<18;++i) {
    if(capture){shape.paths[i]={};if(*fields[i])findPath(r.obj,*fields[i],shape.paths[i]);}
    else *fields[i]=resolve(r.obj,shape.paths[i]);
  }
  if(capture)shape.ready=true;
}
void animate(TileRt& r){
  const String& kind=r.def->sub;
  if(kind=="filament"&&cinematicBambu(*r.def))reelAnimate(r.chip,(millis()/165*6)%360);
  if(kind=="ams"&&cinematicBambu(*r.def)&&r.rows)for(int i=0;i<PRN_AMS_SLOTS;++i){
    auto* cell=lv_obj_get_child(r.rows,i);if(cell)reelAnimate(lv_obj_get_child(cell,0),(millis()/165*6)%360);
  }
  if(kind!="hero"||!r.on||!r.bambuParts[6])return;
  lv_obj_t* head=r.bambuParts[6];lv_obj_t* area=r.obj;
  if(cinematicBambu(*r.def)){
    if(r.bambuCompactHero)head=r.bambuCompactHead;
    else{area=r.chip;head=lv_obj_get_child(r.chip,3);}
  }
  if(!head||!lv_obj_is_visible(head)||!lv_obj_is_visible(area))return;
  int w=lv_obj_get_content_width(area),h=lv_obj_get_content_height(area);
  int travel=LV_MAX(1,h-11);uint32_t phase=(millis()/12)%(travel*2);
  lv_obj_set_pos(head,constrain((int)(w*r.frac)-4,0,LV_MAX(0,w-9)),phase<(uint32_t)travel?phase:travel*2-phase);
}
}
// Camera transport and image ownership are provided by the host. Cache one
// bounded frame per module, and never keep an LVGL object pointer across calls.
void syncCamera(TileRt& r,bool recreate){
  if(!api->camera_request||!api->camera_poll||!api->image_set_rgb565||!r.detail||!r.chip)return;
  String entity=officeBambuCamera();
  auto* stamp=lv_obj_get_child(r.chip,4);
  if(cameraPending&&pendingPixels){
    int result=api->camera_poll(pendingPixels,(size_t)pendingW*pendingH);
    if(result!=0){
      if(result==1){
        CameraCache* dest=&cameraCaches[0];
        for(auto& c:cameraCaches){if(!strcmp(c.entity,pendingCamera)){dest=&c;break;}if(!c.pixels||c.last<dest->last)dest=&c;}
        free(dest->pixels);dest->pixels=pendingPixels;pendingPixels=nullptr;
        strlcpy(dest->entity,pendingCamera,sizeof(dest->entity));dest->width=pendingW;dest->height=pendingH;dest->last=millis();dest->generation=nextCameraGeneration++;
        dest->stamp[0]=0;
        const time_t now=time(nullptr);struct tm local{};
        if(now>1600000000&&localtime_r(&now,&local))strftime(dest->stamp,sizeof(dest->stamp),"%H:%M:%S",&local);
      }
      free(pendingPixels);pendingPixels=nullptr;cameraPending=false;
    }
  }
  if(!entity.length()||lv_obj_has_flag(r.chip,LV_OBJ_FLAG_HIDDEN)){toggleVisible(r.detail,false);toggleVisible(stamp,false);return;}
  int w=LV_MIN(lv_obj_get_content_width(r.chip),480),h=LV_MIN(lv_obj_get_content_height(r.chip),320);
  if(w<32||h<32){toggleVisible(stamp,false);return;}
  CameraCache* cache=nullptr;for(auto& c:cameraCaches)if(entity==c.entity&&c.width==(uint32_t)w&&c.height==(uint32_t)h){cache=&c;break;}
  if(cache&&cache->pixels){
    // Host image copies the frame; each render surface independently receives it.
    if(recreate||lv_obj_has_flag(r.detail,LV_OBJ_FLAG_HIDDEN)||millis()-cache->last<1200){
      if(api->image_set_rgb565(r.detail,cache->pixels,w,h)==0){toggleVisible(r.detail,true);toggleVisible(r.icon,false);}
    }
  }else{toggleVisible(r.detail,false);toggleVisible(r.icon,true);}
  if(stamp){
    const bool visible=cache&&cache->pixels&&cache->stamp[0]&&!lv_obj_has_flag(r.detail,LV_OBJ_FLAG_HIDDEN);
    if(visible){setText(stamp,String(cache->stamp));lv_obj_align(stamp,LV_ALIGN_BOTTOM_MID,0,-2);}
    toggleVisible(stamp,visible);
  }
  uint32_t interval=atoi(readField("camera_refresh").c_str());if(interval<5||interval>3600)interval=60;
  static uint32_t lastRequest=0;uint32_t now=millis();
  if(!cameraPending&&now-lastRequest>=1000&&(!cache||!cache->pixels||now-cache->last>=interval*1000u)){
    lastRequest=now;
    pendingPixels=static_cast<uint16_t*>(heap_caps_malloc((size_t)w*h*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(pendingPixels&&api->camera_request(entity.c_str(),w,h)==0){strlcpy(pendingCamera,entity.c_str(),sizeof(pendingCamera));pendingW=w;pendingH=h;cameraPending=true;}
    else{free(pendingPixels);pendingPixels=nullptr;}
  }
}
void nativeBambuCameraStop(){releaseCamera();}
bool nativeBambuRender(const tactula_native_api* a){
  if(!a||!a->render_parent||!a->theme_get||!a->theme_font||!a->theme_colour||!a->theme_icon)return false;
  api=a;theme={};theme.size=sizeof(theme);if(a->theme_get(&theme))return false;
  s_theme=(theme.flags&TACTULA_THEME_DAY)?THEME_DAYLIGHT:(theme.flags&TACTULA_THEME_GLASS)?THEME_GLASS:0;
  unsigned k=0;for(;k<12;++k)if(!strcmp(a->exchange->widget,kinds[k].key))break;
  if(k==12)return false;
  if(!strcmp(a->exchange->widget,"light")){
    auto* state=new deck::PrinterState();
    int value=-1;
    if(state){if(deck::printerHaRead(a->exchange->selection,*state)&&state->link==PRN_ONLINE)value=state->light;delete state;}
    auto& x=*a->exchange;
    strlcpy(x.title,"Light",sizeof(x.title));strlcpy(x.entity,"light",sizeof(x.entity));
    x.progress=value==1?1:value==0?0:-1;x.width=1; // module action ID, not a HA service
    const bool ok=a->exchange_call(TACTULA_X_TOGGLE_RENDER)==0;
    api=nullptr;return ok;
  }
  TileDef def;def.sub=kinds[k].key;def.label=kinds[k].title;
  auto& x=*a->exchange;
  strlcpy(x.entity,"appearance",sizeof(x.entity));if(a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0)def.bambuLook=!strcmp(x.value,"classic")?1:0;
  strlcpy(x.entity,"ams_unit",sizeof(x.entity));if(a->exchange_call(TACTULA_X_WIDGET_OPTION_READ)==0)def.bambuAmsUnit=constrain(atoi(x.value),1,6);
  TileRt r;r.def=&def;r.obj=static_cast<lv_obj_t*>(a->render_parent);r.fitW=a->render_width;
  auto& shape=shapes[k][cinematicBambu(def)?1:0];
  bool create=a->render_phase==TACTULA_RENDER_CREATE||a->render_phase==TACTULA_RENDER_REPAINT;
  if(create){makeBambu(r,r.obj,0);mapFields(r,shape,true);}
  else{if(!shape.ready)return false;mapFields(r,shape,false);}
  // Original fit logic sets compact geometry. On animation frames avoid relayout.
  if(create||a->render_phase==TACTULA_RENDER_RESIZE)fitBambu(r,a->render_width,a->render_height);
  else r.bambuCompactHero=cinematicBambu(def)&&a->render_height<170;
  applyBambu(r);animate(r);
  if(def.sub=="hero"&&cinematicBambu(def))syncCamera(r,create||a->render_phase==TACTULA_RENDER_RESIZE);
  api=nullptr;return true;
}
} // namespace deckui
