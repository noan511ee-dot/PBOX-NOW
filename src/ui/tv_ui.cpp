// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW modification notice: 2026-12-05 — native midnight dashboard, selected-game hero and landscape library; original legal notices and presets retained.
#include "tv_ui.hpp"
#include "font.hpp"
#include "../vendor/qrcodegen.h"
#include "../version.hpp"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string_view>
#include "artwork_disk.hpp"
#include "motion.hpp"
#include "store_marks.hpp"
#include <utility>

namespace opennow::ui {
namespace {
#include "pbox_logo.inc"
#include "pbox_arabic.inc"
using ps5::demo::Canvas;
using ps5::demo::Color;
using ps5::demo::Clip;
using std::string_view;
struct ArabicPhrase {string_view english,arabic;};
constexpr ArabicPhrase arabicPhrases[]={
#include "arabic_translations.inc"
};
constexpr bool arabicPhrasesSorted() noexcept {
    for(std::size_t i=1;i<std::size(arabicPhrases);++i)
        if(!(arabicPhrases[i-1].english<arabicPhrases[i].english))return false;
    return true;
}
static_assert(arabicPhrasesSorted(),"Arabic translation keys must be unique and sorted");
bool arabicTextActive=false;
string_view localized(string_view text) noexcept {
    if(!arabicTextActive)return text;
    static thread_local char dynamic[512];
    const auto replacePrefix=[&](string_view prefix,string_view arabicPrefix)->string_view {
        const auto tail=text.substr(prefix.size());
        const int length=std::snprintf(dynamic,sizeof(dynamic),"%.*s%.*s",static_cast<int>(arabicPrefix.size()),arabicPrefix.data(),
                                       static_cast<int>(tail.size()),tail.data());
        return length>0?string_view(dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)):text;
    };
    if(text==PBOX_APP_NAME " connects to your GeForce NOW account without storing your NVIDIA password. Sign in from your phone, then come straight back to the controller.")
        return "يتصل PBOX-NOW بحسابك على GeForce NOW من دون حفظ كلمة مرور NVIDIA. سجّل الدخول من هاتفك، ثم عُد مباشرةً إلى وحدة التحكم.";
    if(text==PBOX_APP_NAME " is asking NVIDIA for the games on your account.")return "يطلب PBOX-NOW من NVIDIA قائمة الألعاب المرتبطة بحسابك.";
    if(text==PBOX_APP_NAME " is asking NVIDIA for the games you can stream.")return "يطلب PBOX-NOW من NVIDIA قائمة الألعاب التي يمكنك بثها.";
    if(text==PBOX_APP_NAME " never asks for it. Sign-in happens on NVIDIA’s site with a one-time code from this PS4.")
        return "ولا يطلب PBOX-NOW كلمة مرورك أبدًا. يتم تسجيل الدخول عبر موقع NVIDIA باستخدام رمز لمرة واحدة من جهاز PS4 هذا.";
    if(text==PBOX_APP_NAME " downloads the cover and hero art and writes a launcher tile to this PS4. Keep " PBOX_APP_NAME " open until it finishes.")
        return "ينزّل PBOX-NOW صورة الغلاف والصورة الرئيسية، وينشئ مربع تشغيل على جهاز PS4 هذا. أبقِ التطبيق مفتوحًا حتى يكتمل.";
    if(text=="Reported by the PS4 at startup · " PBOX_APP_NAME " draws 1920×1080 SDR")
        return "كما أبلغ PS4 عند بدء التشغيل · يرسم PBOX-NOW بدقة 1920×1080 SDR";
    if(text=="No stream yet since " PBOX_APP_NAME " started. After you play, this shows the layout requested and the layout negotiated for that session.")
        return "لا توجد جلسة بث منذ تشغيل PBOX-NOW. بعد اللعب، ستظهر هنا إعدادات البث المطلوبة والإعدادات التي تفاوضت عليها الجلسة.";
    if(text=="The cloud described surround but sent stereo, so " PBOX_APP_NAME " fell back to stereo.")
        return "وصفت السحابة الصوت بأنه محيطي لكنها أرسلت صوت ستيريو، لذا عاد PBOX-NOW إلى ستيريو.";
    constexpr string_view lookedThrough=PBOX_APP_NAME " looked through catalog page ";
    constexpr string_view lookedAfter=" without finding a game you own. More pages remain, so your library may continue further on.";
    if(text.starts_with(lookedThrough)&&text.ends_with(lookedAfter)) {
        const auto page=text.substr(lookedThrough.size(),text.size()-lookedThrough.size()-lookedAfter.size());
        const int length=std::snprintf(dynamic,sizeof(dynamic),"استعرض PBOX-NOW صفحة الكتالوج %.*s من دون العثور على لعبة تملكها. ما زالت هناك صفحات أخرى، وقد تمتد مكتبتك إلى صفحات لاحقة.",static_cast<int>(page.size()),page.data());
        return length>0?string_view(dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)):text;
    }
    constexpr string_view nowPrefix="Now: ";
    constexpr string_view nowSuffix=" · your change applies when " PBOX_APP_NAME " starts again";
    if(text.starts_with(nowPrefix)) {
        const bool restart=text.ends_with(nowSuffix);
        const auto mode=text.substr(nowPrefix.size(),text.size()-nowPrefix.size()-(restart?nowSuffix.size():0));
        const int length=restart?std::snprintf(dynamic,sizeof(dynamic),"الوضع الحالي: %.*s · يسري التغيير بعد إعادة تشغيل PBOX-NOW",static_cast<int>(mode.size()),mode.data()):
                                 std::snprintf(dynamic,sizeof(dynamic),"الوضع الحالي: %.*s",static_cast<int>(mode.size()),mode.data());
        if(length>0)return {dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)};
    }
    constexpr string_view tierPrefix="GeForce NOW ";
    constexpr string_view tierSuffix=" · signed in on this PS4";
    if(text.starts_with(tierPrefix)&&text.ends_with(tierSuffix)) {
        const auto tier=text.substr(tierPrefix.size(),text.size()-tierPrefix.size()-tierSuffix.size());
        const int length=std::snprintf(dynamic,sizeof(dynamic),"GeForce NOW %.*s · تم تسجيل الدخول على جهاز PS4 هذا",static_cast<int>(tier.size()),tier.data());
        if(length>0)return {dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)};
    }
    constexpr string_view queue="Waiting for an available rig - queue position ";
    if(text.starts_with(queue))return replacePrefix(queue,"بانتظار جهاز متاح · موضعك في قائمة الانتظار: ");
    constexpr string_view allocation="Waiting for server allocation - queue position ";
    if(text.starts_with(allocation))return replacePrefix(allocation,"بانتظار تخصيص خادم · موضعك في قائمة الانتظار: ");
    constexpr string_view idle="Idle warning: move a control within ";
    if(text.starts_with(idle)&&text.ends_with(" seconds")) {
        const auto seconds=text.substr(idle.size(),text.size()-idle.size()-8);
        const int length=std::snprintf(dynamic,sizeof(dynamic),"تنبيه الخمول: حرّك أحد أزرار التحكم خلال %.*s ثانية.",static_cast<int>(seconds.size()),seconds.data());
        return length>0?string_view(dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)):text;
    }
    constexpr string_view storage="Persistent storage unavailable (code ";
    if(text.starts_with(storage)&&text.ends_with(")"))return replacePrefix(storage,"تعذر الوصول إلى التخزين الدائم (الرمز ");
    if(text.ends_with(" favorites")) {
        const auto count=text.substr(0,text.size()-10);
        const int length=std::snprintf(dynamic,sizeof(dynamic),"%.*s مفضلة",static_cast<int>(count.size()),count.data());
        return length>0?string_view(dynamic,std::min<std::size_t>(static_cast<std::size_t>(length),sizeof(dynamic)-1)):text;
    }
    const auto found=std::lower_bound(std::begin(arabicPhrases),std::end(arabicPhrases),text,
        [](const ArabicPhrase& phrase,string_view key){return phrase.english<key;});
    return found!=std::end(arabicPhrases)&&found->english==text?found->arabic:text;
}
int localizedSnprintf(char* output,std::size_t size,const char* format,...) noexcept {
    const auto translated=localized(format);
    std::va_list args;va_start(args,format);
    const int result=std::vsnprintf(output,size,translated.data(),args);
    va_end(args);
    return result;
}
float measureText(Face face,float size,string_view text,float tracking=0) noexcept {
    return ui::textWidth(face,size,localized(text),tracking);
}
unsigned wrappedText(Canvas& canvas,Face face,float size,float x,float top,float lineHeight,string_view text,
                     float maxWidth,unsigned maxLines,Color color,unsigned alpha=255,bool draw=true) noexcept {
    return ui::drawWrapped(canvas,face,size,x,top,lineHeight,localized(text),maxWidth,maxLines,color,alpha,draw);
}

constexpr Color rgb(unsigned hex) {
    return static_cast<Color>(0xff000000U|((hex&0xffU)<<16)|(hex&0xff00U)|((hex>>16)&0xffU));
}
// PBOX-NOW dashboard palette: near-black surfaces with the neon-lime identity
// from the supplied reference design. Keep the high-contrast face colors for PS4.
constexpr Color shell=rgb(0x080B0E), face=rgb(0xF4F7F2), faceText=rgb(0x071006), accent=rgb(0x8CE600);
constexpr Color muted=rgb(0xD2D8CF), dim=rgb(0x7E8A7A), black=rgb(0x000000);
constexpr Color mint=rgb(0x9DFF24), violet=rgb(0x76B900), yellow=rgb(0xFFD166), coral=rgb(0xFF8A80);
// Second lobe of the PBOX-NOW cloud mark, sampled from the supplied logo artwork.
constexpr Color cyan=rgb(0x22C7A8);
constexpr Color sheetFill=rgb(0x0D120D);
constexpr unsigned glassAlpha=184, strongAlpha=240, seamAlpha=36;
constexpr float hintY=984;

Color mix(Color a, Color b, float t) {
    unsigned out=0xff000000U;
    for(unsigned shift:{0U,8U,16U}) {
        const float x=static_cast<float>((static_cast<unsigned>(a)>>shift)&255U), y=static_cast<float>((static_cast<unsigned>(b)>>shift)&255U);
        out|=static_cast<unsigned>(x+(y-x)*t+0.5f)<<shift;
    }
    return static_cast<Color>(out);
}
unsigned alphaOf(float opacity) {return static_cast<unsigned>(std::clamp(opacity,0.0f,1.0f)*255+0.5f);}

float baselineIn(Face face, float size, float top, float lineHeight) {
    return top+(lineHeight-(ascent(face,size)+descent(face,size)))/2+ascent(face,size);
}
float label(Canvas& c, Face face, float size, float x, float centerY, string_view text, Color color, float tracking=0, unsigned alpha=255) {
    return drawText(c,face,size,x,baselineIn(face,size,centerY-size*0.7f,size*1.4f),localized(text),color,tracking,alpha);
}
float fitted(Canvas& c, Face face, float size, float x, float centerY, string_view text, float maxWidth, Color color, float tracking=0) {
    return drawFitted(c,face,size,x,baselineIn(face,size,centerY-size*0.7f,size*1.4f),localized(text),maxWidth,color,tracking);
}
float labelRight(Canvas& c, Face face, float size, float rightX, float centerY, string_view text, Color color, float tracking=0) {
    const float w=measureText(face,size,text,tracking);
    label(c,face,size,rightX-w,centerY,text,color,tracking);
    return w;
}
float labelCenter(Canvas& c, Face face, float size, float centerX, float centerY, string_view text, Color color, float tracking=0) {
    const float w=measureText(face,size,text,tracking);
    label(c,face,size,centerX-w/2,centerY,text,color,tracking);
    return w;
}
void upper(char* text) {for(char* p=text;*p;++p)if(*p>='a'&&*p<='z')*p=static_cast<char>(*p-32);}
void eyebrow(Canvas& c, float x, float centerY, string_view text, Color color=muted, float size=14, float maxWidth=1600) {
    char buffer[256];localizedSnprintf(buffer,sizeof(buffer),"%.*s",static_cast<int>(text.size()),text.data());upper(buffer);
    fitted(c,Face::mono,size,x,centerY,buffer,maxWidth,color,0.12f);
}

void panel(Canvas& c, float x, float y, float w, float h, float radius, bool strong=false) {
    c.roundRect(x,y,w,h,radius,sheetFill,strong?strongAlpha:glassAlpha);
    c.roundRectStroke(x,y,w,h,radius,1,violet,72);
}
void focusFrame(Canvas& c, float x, float y, float w, float h, float radius, unsigned halo=115) {
    c.roundRectStroke(x-4,y-4,w+8,h+8,radius+4,5,violet,halo);
    c.roundRectStroke(x,y,w,h,radius,3,accent);
}
void rule(Canvas& c, float x, float y, float w) {c.roundRect(x,y,w,1,0,face,seamAlpha);}
void dot(Canvas& c, float cx, float cy, Color color) {c.disc(cx,cy,4.5f,color);}

enum Anim : std::uint32_t { focusAnim=1, zoomAnim, coverAnim, scrollAnim, ringAnim, pageAnim, sectionAnim, paneAnim,
    sheetAnim, toggleAnim, segmentAnim, sliderAnim, barAnim, navAnim, backdropAnim, railAnim };
float follow(const Model& m, std::uint32_t key, float target, float omega, float epsilon=0.05f) {
    return m.motion?m.motion->follow(key,target,omega,target,epsilon):target;
}
float reveal(const Model& m, std::uint32_t key, float omega) {
    return m.motion?m.motion->follow(key,1,omega,0,0.002f):1;
}
float loopPhase(const Model& m, float period) {
    if(!m.motion||m.streaming)return 0;
    m.motion->keepAlive();
    return std::fmod(m.motion->seconds(),period)/period;
}
std::uint32_t pageKey(const Model& m) {
    const Screen page=m.screen==Screen::search?Screen::grid:m.screen;
    return motionKey(pageAnim,static_cast<std::uint32_t>(page),static_cast<std::uint32_t>(m.section));
}
void layer(Canvas& c, float opacity, float dx, float dy) {
    c.setOpacity(alphaOf(opacity));
    c.setOffset(dx,dy);
}
struct Layer { float opacity, dx, dy; };
Layer pageLayer(Canvas& c, const Model& m) {
    const float section=static_cast<float>(m.section);
    const float travel=follow(m,motionKey(sectionAnim),section,22,0.001f)-section;
    const float p=reveal(m,pageKey(m),30);
    const Layer l{std::min(1-0.5f*std::min(std::abs(travel),1.0f),0.65f+0.35f*p),-travel*64,10*(1-p)};
    layer(c,l.opacity,l.dx,l.dy);
    return l;
}
void focusRing(Canvas& c, const Model& m, unsigned slot, float x, float y, float w, float h, float radius, unsigned halo=115) {
    const std::uint32_t key=motionKey(focusAnim,pageKey(m),slot);
    constexpr float omega=36;
    focusFrame(c,follow(m,key,x,omega),follow(m,key+1,y,omega),follow(m,key+2,w,omega),follow(m,key+3,h,omega),radius,halo);
}

struct StoreInfo { marks::Store key; const char* name; Color color; };
StoreInfo storeInfo(string_view store) {
    using marks::Store;
    switch(marks::storeKey(store)) {
    case Store::steam: return {Store::steam,"Steam",rgb(0x26364A)};
    case Store::epic: return {Store::epic,"Epic Games",rgb(0x1B1B1F)};
    case Store::ubisoft: return {Store::ubisoft,"Ubisoft Connect",rgb(0x3A5BD9)};
    case Store::battlenet: return {Store::battlenet,"Battle.net",rgb(0x2E7CB8)};
    case Store::xbox: return {Store::xbox,store.find("MICROSOFT")!=string_view::npos?"Microsoft Store":"Xbox",rgb(0x107C41)};
    case Store::gog: return {Store::gog,"GOG",rgb(0x7B3FE4)};
    case Store::ea: return {Store::ea,"EA app",rgb(0x252A35)};
    case Store::nvidia: return {Store::nvidia,"NVIDIA",rgb(0x252A35)};
    case Store::gaijin: return {Store::gaijin,"Gaijin",rgb(0x252A35)};
    case Store::none: break;
    }
    return {Store::none,nullptr,rgb(0x252A35)};
}
const char* storeName(const char* store) {const auto info=storeInfo(store);return info.name?info.name:store;}
void storeMark(Canvas& c, float cx, float cy, float size, string_view store) {
    const auto info=storeInfo(store);
    c.disc(cx,cy,size/2,info.color);
    c.ring(cx,cy,size/2-0.5f,1,face,46);
    const unsigned side=static_cast<unsigned>(std::lround(size*0.56f));
    if(const auto* mask=marks::mask(info.key,side)) {
        c.coverage(static_cast<int>(std::lround(cx-side/2.0f)),static_cast<int>(std::lround(cy-side/2.0f)),side,side,mask->pixels,side,rgb(0xE8F2EA));
        return;
    }
    char letter[2]{};
    if(!store.empty())letter[0]=static_cast<char>(store[0]>='a'&&store[0]<='z'?store[0]-32:store[0]);
    labelCenter(c,Face::black,std::round(size*0.42f),cx,cy,letter,face);
}
float storeChipWidth(const char* store, float markSize=30, float inset=5) {return inset+markSize+10+measureText(Face::extrabold,16,storeName(store))+16;}
float storeChip(Canvas& c, float x, float cy, const char* store, float markSize=30, float inset=5) {
    const float w=storeChipWidth(store,markSize,inset), h=markSize+inset*2;
    c.roundRect(x,cy-h/2,w,h,h/2,face,18);
    c.roundRectStroke(x,cy-h/2,w,h,h/2,1,face,seamAlpha);
    storeMark(c,x+inset+markSize/2,cy,markSize,store);
    label(c,Face::extrabold,16,x+inset+markSize+10,cy,storeName(store),face);
    return w;
}

enum class Glyph { none, cross, circle, square, triangle, dpad, options, touchpad, stick, l1, r1, l2, r2, r3 };
#ifdef OPENNOW_PS4
// Consoles set to confirm with Circle (Japan/Asia): main.cpp swaps the two buttons for the menus, so
// every Cross/Circle hint and button name trades places with it.
bool circleConfirm=false;
const char* confirmName() {return circleConfirm?"Circle":"Cross";}
// "Press CROSS to sign in" and the like, from the login worker.
void swapButtonWords(char* text, std::size_t size) {
    if(!circleConfirm||!size)return;
    char out[640];std::size_t n=0;
    for(const char* p=text;*p&&n+1<sizeof(out);) {
        const bool cross=!std::strncmp(p,"CROSS",5), circle=!std::strncmp(p,"CIRCLE",6);
        const char* word=cross?"CIRCLE":circle?"CROSS":nullptr;
        if(word&&n+std::strlen(word)<sizeof(out)){std::memcpy(out+n,word,std::strlen(word));n+=std::strlen(word);p+=cross?5:6;}
        else out[n++]=*p++;
    }
    out[n]=0;localizedSnprintf(text,size,"%s",out);
}
// DualShock 4: Options is a small rounded key labelled OPTIONS, not the DualSense's three lines.
float optionsKeyWidth(float size) {return measureText(Face::black,std::round(size*0.36f),"OPTIONS",0.04f)+size*0.46f;}
#endif
bool badge(Glyph g) {return g==Glyph::l1||g==Glyph::r1||g==Glyph::l2||g==Glyph::r2||g==Glyph::r3;}
float glyphWidth(Glyph g, float size=30) {
#ifdef OPENNOW_PS4
    if(g==Glyph::options)return optionsKeyWidth(size);
#endif
    return g==Glyph::none?0:g==Glyph::touchpad?size*1.45f:badge(g)?size*1.35f:size;
}
float glyph(Canvas& c, Glyph g, float x, float cy, float size=30, Color fill=face, Color ink=faceText) {
#ifdef OPENNOW_PS4
    if(circleConfirm&&(g==Glyph::cross||g==Glyph::circle))g=g==Glyph::cross?Glyph::circle:Glyph::cross;
#endif
    const float w=glyphWidth(g,size), cx=x+w/2, s=size, t=std::max(2.0f,s*0.085f);
    if(g==Glyph::none)return 0;
#ifdef OPENNOW_PS4
    if(g==Glyph::options) {
        const float h=s*0.66f;
        c.roundRect(x,cy-h/2,w,h,h/2,fill);
        labelCenter(c,Face::black,std::round(s*0.36f),cx,cy,"OPTIONS",ink,0.04f);
        return w;
    }
#endif
    if(badge(g)) {
        const float h=s*0.82f;
        c.roundRect(x,cy-h/2,w,h,std::min(7.0f,h/2),fill);
        const char* text=g==Glyph::l1?"L1":g==Glyph::r1?"R1":g==Glyph::l2?"L2":g==Glyph::r2?"R2":"R3";
        labelCenter(c,Face::black,std::round(s*0.43f),cx,cy,text,ink);
        return w;
    }
    if(g==Glyph::touchpad) {
        const float h=s*0.82f;
        c.roundRect(x,cy-h/2,w,h,std::min(7.0f,h/2),fill);
        c.roundRectStroke(x+w*0.2f,cy-h*0.24f,w*0.6f,h*0.48f,3,t*0.8f,ink);
        return w;
    }
    c.disc(cx,cy,s/2,fill);
    switch(g) {
    case Glyph::cross: {const float a=s*0.2f;c.line(cx-a,cy-a,cx+a,cy+a,t,ink);c.line(cx+a,cy-a,cx-a,cy+a,t,ink);break;}
    case Glyph::circle: c.ring(cx,cy,s*0.23f,t,ink);break;
    case Glyph::square: {const float a=s*0.42f;c.roundRectStroke(cx-a/2,cy-a/2,a,a,s*0.05f,t,ink);break;}
    case Glyph::triangle: {
        const float p[]={cx,cy-s*0.22f,cx+s*0.23f,cy+s*0.17f,cx-s*0.23f,cy+s*0.17f};
        for(int i=0;i<3;++i)c.line(p[i*2],p[i*2+1],p[(i+1)%3*2],p[(i+1)%3*2+1],t,ink);
        break;
    }
    case Glyph::options: for(float row:{-0.15f,0.0f,0.15f})c.line(cx-s*0.2f,cy+row*s,cx+s*0.2f,cy+row*s,t*0.9f,ink);break;
    case Glyph::dpad: {
        const float a=s*0.13f, b=s*0.33f;
        c.roundRect(cx-a,cy-b,2*a,2*b,a*0.6f,ink);c.roundRect(cx-b,cy-a,2*b,2*a,a*0.6f,ink);
        c.disc(cx,cy,a*0.55f,fill);
        break;
    }
    case Glyph::stick: c.ring(cx,cy,s*0.27f,t,ink);c.disc(cx,cy,s*0.1f,ink);break;
    default: break;
    }
    return w;
}

struct Hint { Glyph glyph; const char* text; Glyph second=Glyph::none; const char* prefix=nullptr; Color ink=face; const char* join="+"; };
constexpr float hintSize=30, hintLabel=17;
float hintWidth(const Hint& h, float size=hintSize, float text=hintLabel) {
    float w=glyphWidth(h.glyph,size)+10+measureText(Face::extrabold,text,h.text);
    if(h.prefix)w+=measureText(Face::extrabold,text,h.prefix)+8;
    if(h.second!=Glyph::none)w+=6+measureText(Face::black,text,h.join)+6+glyphWidth(h.second,size);
    return w;
}
float drawHint(Canvas& c, const Hint& h, float x, float cy, float size=hintSize, float text=hintLabel) {
    const float start=x;
    if(h.prefix)x+=label(c,Face::extrabold,text,x,cy,h.prefix,muted)+8;
    x+=glyph(c,h.glyph,x,cy,size);
    if(h.second!=Glyph::none){x+=6;x+=label(c,Face::black,text,x,cy,h.join,muted)+6;x+=glyph(c,h.second,x,cy,size);}
    x+=10;
    x+=label(c,Face::extrabold,text,x,cy,h.text,h.ink);
    return x-start;
}
float hintRowWidth(const Hint* items, unsigned count, float gap=22, float size=hintSize, float text=hintLabel) {
    float w=0;for(unsigned i=0;i<count;++i)w+=hintWidth(items[i],size,text)+(i?gap:0);return w;
}
void hintRow(Canvas& c, const Hint* items, unsigned count, float x, float cy=hintY, float gap=22,
             float size=hintSize, float text=hintLabel) {
    for(unsigned i=0;i<count;++i)x+=drawHint(c,items[i],x,cy,size,text)+gap;
}

const char* tr(const Model& m, const char* en) {
    if(!m.arabic)return en;
    if(!std::strncmp(en,"HTTP 401:",9))return "رفضت NVIDIA رمز تسجيل الدخول (HTTP 401). حدّث تسجيل الدخول ثم أعد محاولة اللعبة.";
    if(std::strstr(en,"ENTITLEMENT_FAILURE_STATUS"))return "رفضت NVIDIA استحقاق تشغيل اللعبة (HTTP 403). تحقق من الاشتراك وربط متجر اللعبة، ثم أعد المحاولة بعد منح NVIDIA الصلاحية.";
    if(!std::strncmp(en,"HTTP 403:",9))return "رفضت NVIDIA هذا الطلب (HTTP 403). تحقق من استحقاق الحساب وربط متجر اللعبة، ثم أعد المحاولة.";
    struct Pair { const char* e; const char* a; };
    static constexpr Pair pairs[]={{"HOME","الرئيسية"},{"LIBRARY","مكتبتي"},{"RECENT","الأخيرة"},{"GAMES","الألعاب"},{"SETTINGS","الإعدادات"},{"ACCOUNTS","الحسابات"},
        {"Streaming","البث"},{"Display & audio","الشاشة والصوت"},{"Input & controllers","الإدخال ووحدات التحكم"},{"Cover art & cache","الأغلفة والتخزين"},{"Account","الحساب"},{"Network","الشبكة"},{"Language","اللغة"},
        {"Supported by GeForce NOW","منصات يدعمها GeForce NOW"},{"Store linking is managed by NVIDIA","إدارة ربط المتاجر تتم لدى NVIDIA"},
        {"Technical support","الدعم الفني"},{"PBOX-NOW Telegram channel","قناة PBOX-NOW على تيليجرام"},
        {"Support, updates and news","الدعم والتحديثات والأخبار"},
        {"For any issue, updates and news are posted there first.","لأي مشكلة أو للاطلاع على التحديثات والأخبار، ننشرها هناك أولًا بأول."},
        {"Telegram channel","قناة تيليجرام"},{"Scan to open Telegram","امسح الرمز لفتح تيليجرام"},
        {"Could not generate the Telegram QR code.","تعذر إنشاء رمز QR لقناة تيليجرام."},
        {"Use the QR code to open NVIDIA Connections and link or unlink accounts. PBOX-NOW cannot authorize store accounts directly.","امسح الرمز لفتح صفحة اتصالات NVIDIA وربط الحسابات أو إلغاء ربطها. لا يستطيع PBOX-NOW تفويض حسابات المتاجر مباشرةً."},
        {"Update notifications","إشعارات التحديث"},{"Show a notice when a newer version is available.","عرض تنبيه عند توفر إصدار أحدث."},
        {"Enabled","مفعّل"},{"Disabled","متوقف"},{"An update notice appears after sign-in.","يظهر تنبيه التحديث بعد تسجيل الدخول."},{"Disable notifications","إيقاف التنبيهات"},
        {"Update available","يتوفر تحديث"},{"PBOX-NOW update","تحديث PBOX-NOW"},{"NVIDIA Connections","اتصالات NVIDIA"},
        {"Version","الإصدار"},{"Release notes","مميزات الإصدار"},{"See the release page for changes.","راجع صفحة الإصدارات لمعرفة التغييرات."},{"Continue","متابعة"},
        {"Scan to open the download page","امسح الرمز لفتح صفحة التنزيل"},{"Could not render QR code","تعذر إنشاء رمز QR"},
        {"ACCOUNTS","الحسابات"},
        {"English","English"},{"Arabic","العربية"},{"Close app","إغلاق التطبيق"},{"Select","اختيار"},{"Sections","الأقسام"},{"All","الكل"},{"See all","عرض الكل"},
        {"Profiles could not be read","تعذرت قراءة الحسابات"},{"Profile renamed","تم تغيير اسم الملف"},{"Could not rename profile","تعذر تغيير الاسم"},{"Could not add profile","تعذرت إضافة الحساب"},{"Incorrect PIN","الرقم السري غير صحيح"},{"PIN saved","تم حفظ الرقم السري"},{"Could not save PIN","تعذر حفظ الرقم السري"},{"PIN removed","تمت إزالة الرقم السري"},{"Could not remove PIN","تعذرت إزالة الرقم السري"},{"Rename keyboard unavailable","لوحة إعادة التسمية غير متاحة"},{"Rename is available on PS4 keyboard","إعادة التسمية متاحة بلوحة PS4"},{"Switch to another profile before deleting this one","بدّل إلى حساب آخر قبل حذف هذا الحساب"},{"Profile deleted","تم حذف الملف الشخصي"},{"Could not delete profile","تعذر حذف الملف الشخصي"},
        {"Settings","الإعدادات"},{"Saved on this PS4","تم الحفظ على هذا الجهاز"},
        {"NVIDIA rejected your login token. Refresh it, then retry the game.","رفضت NVIDIA رمز تسجيل الدخول. حدّثه ثم أعد محاولة اللعبة."},
        {"NVIDIA denied this game entitlement. Check the account subscription and linked game store. Retry after NVIDIA grants access.","رفضت NVIDIA استحقاق هذه اللعبة. تحقق من الاشتراك وربط متجر اللعبة، ثم أعد المحاولة بعد منح NVIDIA الصلاحية."},
        {"Support PBOX-NOW","ادعم PBOX-NOW"},{"Thanks for using PBOX-NOW!","شكرًا لاستخدامك PBOX-NOW!"},
        {"Support the project","ادعم المشروع"},
        {"We're so excited you're here! Join our Telegram family for instant updates, real support, and an awesome community of players just like you!","نحن سعداء جدًا بوجودك معنا! انضم إلى عائلتنا على تيليجرام لتصلك أحدث التحديثات، وتحصل على دعم فوري، وتتعرف على مجتمع رائع من اللاعبين مثلك!"}};
    for(const auto& p:pairs)if(std::strcmp(en,p.e)==0)return p.a;
    return localized(en).data();
}

void topNavigation(Canvas& c, const Model& m) {
    struct Destination { const char* name; Section section; };
    // Match controller order: R1 from Home opens Library, then Games.
    const Destination items[]={{tr(m,"HOME"),Section::recent},{tr(m,"LIBRARY"),Section::library},
        {tr(m,"GAMES"),Section::browse},{tr(m,"SETTINGS"),Section::settings},{tr(m,"ACCOUNTS"),Section::accounts}};
    const auto navIndex=[](Section s) {
        return s==Section::recent?0:s==Section::library?1:s==Section::browse?2:s==Section::settings?3:4;
    };
    constexpr float first=795, step=180, pillX=557, pillW=1196, pillY=27, pillH=66, tabW=176, tabH=54;
    const float active=follow(m,motionKey(navAnim),static_cast<float>(navIndex(m.section)),30,0.001f);
    c.roundRect(pillX,pillY,pillW,pillH,33,black,165);
    c.roundRect(pillX,pillY,pillW,pillH,33,face,10);
    c.roundRectStroke(pillX,pillY,pillW,pillH,33,1,face,40);
    const float ax=first+active*step-tabW/2;
    c.roundRect(ax-8,pillY+2,tabW+16,tabH+8,33,accent,20);
    c.roundRect(ax,pillY+6,tabW,tabH,27,rgb(0x17330A),240);
    c.roundRectStroke(ax,pillY+6,tabW,tabH,27,1,accent,70);
    c.roundRect(ax+tabW/2-44,pillY+pillH-9,88,3,1.5f,accent,130);
    for(unsigned i=0;i<5;++i)
        labelCenter(c,Face::extrabold,22,first+i*step,pillY+pillH/2,items[i].name,items[i].section==m.section?accent:muted,0.02f);
}

const char* queryText(const Model& m) {return m.searchText?m.searchText:"";}
void searchButton(Canvas& c, const Model& m) {
    constexpr float cx=1711, cy=60;
    const char* query=queryText(m);
    if(*query) {
        // Keep the current search visible next to the icon without the old
        // boxed header field; the reference keeps only a magnifier here.
        char text[128];localizedSnprintf(text,sizeof(text),"%s",query);
        const float w=std::min(210.0f,measureText(Face::semibold,14,text)+70);
        c.roundRect(cx-34-w,30,w,60,30,shell,230);
        c.roundRectStroke(cx-34-w,30,w,60,30,1,accent,90);
        fitted(c,Face::semibold,14,cx-34-w+18,60,text,w-54,muted);
    }
    c.ring(cx-5,cy-5,8,2.4f,face);
    c.line(cx+2,cy+2,cx+10,cy+10,2.6f,face);
}

void chrome(Canvas& c, const Model& m, string_view title, bool nav, const Hint* left, unsigned leftCount, const Hint* right, unsigned rightCount, bool bottom=true) {
    layer(c,1,0,0);
    // Full-width dashboard bar, like the reference: logo left, navigation in
    // the middle, a search icon and the account avatar at the right edge.
    for(unsigned band=0;band<6;++band)c.roundRect(0,static_cast<float>(band)*24,1920,24,0,shell,static_cast<unsigned>(215-band*36));
    c.imageScaled(56,16,80,80,pboxLogoPixels,180,180,10);
    {
        const float nameSize=std::floor(44*283.0f/measureText(Face::black,44,PBOX_APP_NAME,0.01f));
        const float wp=measureText(Face::black,nameSize,"PBOX-",0.01f);
        label(c,Face::black,nameSize,142,52,"PBOX-",face,0.01f);
        label(c,Face::black,nameSize,142+wp,52,"NOW",accent,0.01f);
        labelRight(c,Face::semibold,15,142+283,88,"BY PBOX-NOW",face,0.02f);
        if(m.arabic) labelRight(c,Face::semibold,16,425,120,"ألعاب بلا حدود",face);
        else labelRight(c,Face::semibold,15,425,120,"CLOUD GAMING",face,0.02f);
    }
    if(nav)topNavigation(c,m);
    else fitted(c,Face::black,24,560,60,title,900,face);
    searchButton(c,m);
    const bool signedIn=m.login.state==State::authenticated;
    char initial[2]={signedIn?(*m.login.displayName?m.login.displayName[0]:'N'):'G',0};
    if(static_cast<unsigned char>(initial[0])>=128)initial[0]=signedIn?'N':'G';
    if(initial[0]>='a'&&initial[0]<='z')initial[0]=static_cast<char>(initial[0]-32);
    c.disc(1827,60,38,black,190);
    c.disc(1827,60,34,violet);
    c.ring(1827,60,36,2,face,80);
    labelCenter(c,Face::black,26,1827,60,initial,face);
    dot(c,1827+25,60+25,signedIn?(m.login.sessionSaved?mint:yellow):muted);
    if(!bottom)return;
    // A slim bottom strip keeps controller hints readable over the library row.
    c.roundRect(0,1044,1920,36,0,shell,220);
    c.roundRect(64,1043,1792,1,0,violet,60);
    hintRow(c,left,leftCount,64,1068,18,20,12);
    hintRow(c,right,rightCount,1856-hintRowWidth(right,rightCount,18,20,12),1068,18,20,12);
    if(nav) {
        const Hint sections{Glyph::l1,tr(m,"Sections"),Glyph::r1,nullptr,muted,"/"};
        drawHint(c,sections,960-hintWidth(sections,20,12)/2,1068,20,12);
    }
}

struct Button { Glyph glyph; const char* text; bool primary=false, danger=false; };
float buttonWidth(const Button& b, float labelSize=22, float glyphSize=32) {
    const float content=(b.glyph!=Glyph::none?glyphWidth(b.glyph,glyphSize)+14:0)+measureText(Face::black,labelSize,b.text);
    return std::max(160.0f,content+(b.glyph!=Glyph::none?18:24)+24+2);
}
float actionButton(Canvas& c, const Button& b, float x, float y, float h=72, float w=0, float labelSize=22, float glyphSize=32, bool enabled=true) {
    if(w<=0)w=buttonWidth(b,labelSize,glyphSize);
    const float r=std::min(26.0f,h/2);
    const Color ink=b.primary?faceText:b.danger?coral:face;
    if(b.primary)c.roundRect(x,y,w,h,r,face,enabled?255:107);
    else if(b.danger){c.roundRect(x,y,w,h,r,coral,enabled?31:13);c.roundRectStroke(x,y,w,h,r,1.5f,coral,153);}
    else {c.roundRect(x,y,w,h,r,face,18);c.roundRectStroke(x,y,w,h,r,1,face,seamAlpha);}
    float at=x+(b.glyph!=Glyph::none?18:24);
    const float cy=y+h/2;
    if(b.glyph!=Glyph::none)at+=glyph(c,b.glyph,at,cy,glyphSize,b.primary?faceText:b.danger?coral:face,b.primary?face:faceText)+14;
    fitted(c,Face::black,labelSize,at,cy,b.text,x+w-24-at,enabled?ink:mix(ink,b.primary?face:shell,0.5f));
    return w;
}

float lerp(float a, float b, float t) {return a+(b-a)*t;}
void screenBase(Canvas& c, Color tint) {
    // The row colours only depend on the tint; cache them so a dashboard frame
    // does not repeat 1080 colour mixes.
    static Color rows[1080];
    static Color cached=static_cast<Color>(0);
    static bool ready=false;
    if(!ready||cached!=tint) {
        const Color base=mix(shell,tint,0.06f);
        for(unsigned row=0;row<1080;++row) {
            Color v=row<432?mix(base,accent,0.04f*(1-row/432.0f)):base;
            if(row>700)v=mix(v,rgb(0x0F3304),0.40f*(row-700)/380.0f);
            rows[row]=v;
        }
        cached=tint;ready=true;
    }
    // Four-pixel cached bands preserve the soft gradient while cutting 1,080
    // immediate-mode rectangle submissions to 270 per dashboard frame.
    for(unsigned row=0;row<1080;row+=4)c.rectangle(0,row,1920,std::min(4U,1080U-row),rows[row]);
}
bool wantHero(const Model& m, const Game* game) {
    return game&&m.art&&*game->hero&&m.art->want(game->hero,art::Kind::hero,m.frame)==art::State::ready;
}
enum class Backdrop : std::uint32_t { screen, detail, stage };
constexpr unsigned backdropWidth=art::heroWidth, backdropHeight=art::heroHeight;
struct BackdropFrame { std::uint32_t key=0; std::uint32_t pixels[backdropWidth*backdropHeight]; };
BackdropFrame backdrops[2];
unsigned shownBackdrop=0;
unsigned backdropColumn(Backdrop style, int x) {
    const float fx=static_cast<float>(x);
    switch(style) {
    case Backdrop::screen: {
        const float t=fx/1919.0f;
        const float scrim=t<0.48f?lerp(1.0f,0.60f,t/0.48f):lerp(0.60f,0.88f,(t-0.48f)/0.52f);
        return alphaOf(0.58f*0.88f*(1-scrim));
    }
    case Backdrop::detail: {
        if(x<653)return 0;
        const float t=(fx-653)/1267;
        const float scrim=t<0.32f?lerp(1.0f,0.55f,t/0.32f):t<0.6f?lerp(0.55f,0.0f,(t-0.32f)/0.28f):0.0f;
        return alphaOf(1-scrim);
    }
    case Backdrop::stage: {
        if(x<576)return 0;
        const float t=fx/1920.0f;
        const float scrim=t<0.34f?1.0f:t<0.62f?lerp(1.0f,0.66f,(t-0.34f)/0.28f):lerp(0.66f,0.34f,(t-0.62f)/0.38f);
        return alphaOf(0.62f*(1-scrim));
    }
    }
    return 0;
}
float backdropRow(Backdrop style, int y) {
    const float fy=static_cast<float>(y);
    return style==Backdrop::detail?(y<800?1.0f:1-0.9f*(fy-800)/280.0f):style==Backdrop::stage?(y<756?1.0f:1-(fy-756)/324.0f):1.0f;
}
void buildBackdrop(BackdropFrame& frame, Backdrop style, Color tint, const Model& m, const char* hero) {
    static std::uint8_t columns[3][backdropWidth], rows[3][backdropHeight];
    static bool tables=false;
    if(!tables) {
        for(unsigned s=0;s<3;++s) {
            for(unsigned x=0;x<backdropWidth;++x)columns[s][x]=static_cast<std::uint8_t>(backdropColumn(static_cast<Backdrop>(s),static_cast<int>(x*2)));
            for(unsigned y=0;y<backdropHeight;++y)rows[s][y]=static_cast<std::uint8_t>(alphaOf(backdropRow(static_cast<Backdrop>(s),static_cast<int>(y*2))));
        }
        tables=true;
    }
    const unsigned styleIndex=static_cast<unsigned>(style);
    const Color base=style==Backdrop::screen?mix(shell,tint,0.12f):shell;
    const bool art=hero&&m.art->copy(hero,art::Kind::hero,frame.pixels);
    const int origin=style==Backdrop::detail?326:style==Backdrop::stage?288:0;
    static std::uint32_t source[backdropWidth];
    for(unsigned y=0;y<backdropHeight;++y) {
        const int row=static_cast<int>(y*2);
        const auto under=static_cast<std::uint32_t>(style==Backdrop::screen&&row<432?mix(base,accent,0.07f*(1-row/432.0f)):base);
        std::uint32_t* out=frame.pixels+std::size_t(y)*backdropWidth;
        if(art)std::memcpy(source,out,sizeof(source));
        for(unsigned x=0;x<backdropWidth;++x) {
            const int column=static_cast<int>(x*2), sourceX=(column-origin)/2;
            const unsigned a=art&&column>=origin?(columns[styleIndex][x]*rows[styleIndex][y]+127U)/255U:0;
            if(!a){out[x]=under;continue;}
            const std::uint32_t over=source[sourceX];
            std::uint32_t mixed=0xff000000U;
            for(unsigned shift:{0U,8U,16U})
                mixed|=((((over>>shift)&255U)*a+((under>>shift)&255U)*(255-a)+127)/255)<<shift;
            out[x]=mixed;
        }
    }
}
void backdrop(Canvas& c, const Model& m, Backdrop style, const Game* game, Color tint) {
    const char* hero=wantHero(m,game)?game->hero:nullptr;
    std::uint32_t name=2166136261U;
    for(const char* p=hero?hero:"";*p;++p)name=(name^static_cast<unsigned char>(*p))*16777619U;
    const std::uint32_t key=motionKey(backdropAnim+static_cast<std::uint32_t>(style),static_cast<std::uint32_t>(tint),name)|1U;
    static std::uint32_t pendingKey=0;
    static unsigned stableFrames=0;
    if(backdrops[shownBackdrop].key!=key) {
        if(pendingKey!=key){pendingKey=key;stableFrames=0;}
        if(backdrops[shownBackdrop].key==0&&backdrops[shownBackdrop^1].key==0)stableFrames=6;
        if(stableFrames<6)++stableFrames;
        if(stableFrames>=6) {
            shownBackdrop^=1;
            if(backdrops[shownBackdrop].key!=key) {
                buildBackdrop(backdrops[shownBackdrop],style,tint,m,hero);
                backdrops[shownBackdrop].key=key;
            }
            pendingKey=0;stableFrames=0;
        }
    } else {pendingKey=0;stableFrames=0;}
    if(backdrops[shownBackdrop].key!=key) {
        c.imageDoubled(backdrops[shownBackdrop].pixels,backdropWidth,backdropHeight,255,nullptr);
        return;
    }
    const auto& previous=backdrops[shownBackdrop^1];
    const float p=previous.key?reveal(m,key,14):1;
    c.imageDoubled(backdrops[shownBackdrop].pixels,backdropWidth,backdropHeight,alphaOf(p),p<1?previous.pixels:nullptr);
}
void screenBackground(Canvas& c, const Model& m, const Game* game, Color tint) {backdrop(c,m,Backdrop::screen,game,tint);}
void detailBackground(Canvas& c, const Model& m, const Game* game) {backdrop(c,m,Backdrop::detail,game,shell);}
void stageBackground(Canvas& c, const Model& m, const Game* game) {backdrop(c,m,Backdrop::stage,game,shell);}

constexpr float posterW=art::tileWidth, posterH=art::tileHeight, posterRadius=22;
void shimmer(Canvas& c, const Model& m, float x, float y, float w, float h, float radius) {
    const float t=loopPhase(m,1.4f);
    if(!m.motion||m.streaming)return;
    const Clip saved=c.clip();
    const float band=w*0.55f, center=x-band+(w+2*band)*t;
    for(int i=-2;i<=2;++i) {
        c.setClip(saved);
        c.setClip(center+i*band/5-band/10,y,band/5,h);
        c.roundRect(x,y,w,h,radius,face,static_cast<unsigned>(14-4*std::abs(i)));
    }
    c.setClip(saved);
}
void poster(Canvas& c, const Model& m, const Game& game, unsigned index, float x, float y, bool focused) {
    art::State state=art::State::missing;
    if(m.art&&*game.art)state=m.art->want(game.art,art::Kind::tile,m.frame);
    const bool ready=state==art::State::ready;
    const std::uint32_t section=static_cast<std::uint32_t>(m.section);
    const float zoom=follow(m,motionKey(zoomAnim,section,index),focused?1.04f:1.0f,46,0.0005f);
    const float shown=follow(m,motionKey(coverAnim,section,index),ready?1.0f:0.0f,14,0.004f);
    const float w=posterW*zoom, h=posterH*zoom, px=x-(w-posterW)/2, py=y-(h-posterH)/2, radius=posterRadius*zoom;
    if(shown<1) {
        c.roundRect(px,py,w,h,radius,storeInfo(game.store).color);
        if(state==art::State::loading)shimmer(c,m,px,py,w,h,radius);
        const unsigned lines=wrappedText(c,Face::black,15,0,0,19,game.title,posterW-24,3,face,255,false);
        wrappedText(c,Face::black,15,px+12,py+h-8-32-8-lines*19.0f,19,game.title,posterW-24,3,face,alphaOf(1-shown));
    }
    if(shown>0&&m.art)m.art->draw(c,game.art,art::Kind::tile,px,py,w,h,radius,alphaOf(shown));
    c.scrim(px,py,w,h,radius,0.6f,black,alphaOf(0.82f));
    c.roundRect(px+8,py+h-8-32,32,32,16,black,140);
    storeMark(c,px+8+16,py+h-8-16,24,game.store);
    if(!focused)c.roundRectStroke(px,py,w,h,radius,1,face,seamAlpha);
}
void pageTile(Canvas& c, float x, float y, bool loading) {
    c.roundRect(x,y,posterW,posterH,posterRadius,face,5);
    c.roundRectStroke(x,y,posterW,posterH,posterRadius,2,face,97);
    const float cx=x+posterW/2, cy=y+posterH/2-14;
    if(loading){for(int i=0;i<3;++i)c.disc(cx-14+i*14.0f,cy,4,face,i==0?255:90);}
    else {c.roundRect(cx-10,cy-1.5f,20,3,1.5f,face);c.roundRect(cx-1.5f,cy-10,3,20,1.5f,face);}
    labelCenter(c,Face::extrabold,15,cx,cy+30,loading?"Loading\xE2\x80\xA6":"Next page",face);
}
struct GridLayout { float x, y, stepX, stepY, clip; unsigned columns; };
void posterGrid(Canvas& c, const Model& m, const CloudView& v, unsigned focus, const GridLayout& g) {
    const unsigned focusRow=focus/g.columns, top=focusRow>0?focusRow-1:0;
    // Page boundaries are traversed by navigation; show only a temporary loader,
    // not a separate "Next page" card that looks like another manual action.
    const bool pageTileShown=v.state==CloudState::loading;
    const unsigned slots=v.count+(pageTileShown?1:0), rows=(slots+g.columns-1)/g.columns;
    const std::uint32_t section=static_cast<std::uint32_t>(m.section);
    constexpr float rowOmega=22;
    const float scroll=follow(m,motionKey(scrollAnim,section),static_cast<float>(top),rowOmega,0.002f);
    const float ringRow=follow(m,motionKey(ringAnim,section),static_cast<float>(focusRow),rowOmega,0.002f);
    const float ringColumn=follow(m,motionKey(ringAnim,section,1),static_cast<float>(focus%g.columns),36,0.002f);
    const float clipTop=g.y-24;
    const Clip saved=c.clip();
    c.setClip(0,clipTop,1920,g.clip-clipTop);
    bool below=false;
    for(unsigned row=static_cast<unsigned>(std::max(0.0f,std::floor(scroll)-1));row<rows&&!below;++row) {
        const float y=std::round(g.y+(static_cast<float>(row)-scroll)*g.stepY);
        below=y>=g.clip;
        const bool visible=!below&&y+posterH>clipTop;
        for(unsigned col=0;col<g.columns;++col) {
            const unsigned index=row*g.columns+col;
            if(index>=slots)break;
            const float x=g.x+col*g.stepX;
            if(!visible) {
                if(index<v.count&&m.art&&*v.games[index].art)m.art->want(v.games[index].art,art::Kind::tile,m.frame,true);
            } else if(index<v.count)poster(c,m,v.games[index],index,x,y,index==focus);
            else pageTile(c,x,y,v.state==CloudState::loading);
        }
    }
    if(focus<v.count) {
        const float w=posterW*1.04f, h=posterH*1.04f;
        focusFrame(c,g.x+ringColumn*g.stepX-(w-posterW)/2,g.y+(ringRow-scroll)*g.stepY-(h-posterH)/2,w,h,posterRadius*1.04f);
    }
    c.setClip(saved);
}

void keycap(Canvas& c, float rightX, float cy, string_view text) {
    const float w=measureText(Face::black,13,text,0.04f)+20;
    c.roundRect(rightX-w,cy-14,w,28,8,black,210);
    c.roundRectStroke(rightX-w,cy-14,w,28,8,1,face,70);
    labelCenter(c,Face::black,13,rightX-w/2,cy,text,muted,0.04f);
}
void bilingualHeading(Canvas& c, const Model& m, float x, float cy, const char* en, const char* ar, float size) {
    if(m.arabic) label(c,Face::semibold,size,x,cy,ar,face);
    else label(c,Face::black,size,x,cy,en,face,0.01f);
}
constexpr float landscapeW=256, landscapeH=170;
void landscapeCard(Canvas& c, const Model& m, const Game& game, float x, float y, bool focused) {
    c.roundRect(x,y,landscapeW,landscapeH,18,storeInfo(game.store).color);
    art::State state=art::State::missing;
    if(m.art&&*game.art)state=m.art->want(game.art,art::Kind::tile,m.frame);
    const Clip saved=c.clip();
    c.setClip(x,y,landscapeW,landscapeH);
    if(state==art::State::ready&&m.art) {
        // Center-crop the portrait cover into the landscape card; stretching it
        // would distort every real catalog image.
        const float artH=landscapeW*art::tileHeight/art::tileWidth;
        m.art->draw(c,game.art,art::Kind::tile,x,y-(artH-landscapeH)*0.1f,landscapeW,artH,18,255);
    } else {
        if(state==art::State::loading)shimmer(c,m,x,y,landscapeW,landscapeH,18);
        wrappedText(c,Face::black,18,x+14,y+24,24,game.title,landscapeW-28,2,face);
    }
    c.scrim(x,y+landscapeH-58,landscapeW,58,0,0.0f,black,225);
    fitted(c,Face::extrabold,14,x+12,y+landscapeH-20,game.title,landscapeW-62,face);
    storeMark(c,x+landscapeW-24,y+landscapeH-22,22,game.store);
    c.setClip(saved);
    c.roundRectStroke(x,y,landscapeW,landscapeH,18,focused?3:1,focused?accent:face,focused?255:35);
    if(focused) {
        c.roundRectStroke(x-4,y-4,landscapeW+8,landscapeH+8,22,3,accent,150);
        c.roundRectStroke(x-8,y-8,landscapeW+16,landscapeH+16,26,4,accent,70);
        c.roundRectStroke(x-13,y-13,landscapeW+26,landscapeH+26,31,5,accent,28);
    }
}
void landscapePageCard(Canvas& c, float x, float y, bool loading, bool failed) {
    panel(c,x,y,landscapeW,landscapeH,12,true);
    const float cx=x+landscapeW/2, cy=y+landscapeH/2-14;
    if(loading)for(int i=0;i<3;++i)c.disc(cx-16+i*16.0f,cy,4,accent,i==0?255:90);
    else {
        c.line(cx-10,cy,cx+10,cy,3,accent);
        c.line(cx+4,cy-6,cx+10,cy,3,accent);
        c.line(cx+4,cy+6,cx+10,cy,3,accent);
    }
    labelCenter(c,Face::extrabold,17,cx,cy+31,loading?"Loading\xE2\x80\xA6":failed?"Retry next page":"Next page",face);
}
void landscapeGrid(Canvas& c, const Model& m, const CloudView& v) {
    const unsigned columns=gridColumns(m.section);
    const bool hasPage=v.state==CloudState::loading;
    const unsigned slots=v.count+(hasPage?1:0);
    if(!slots)return;
    const unsigned focus=std::min(m.focus,slots-1), focusRow=focus/columns;
    const std::uint32_t section=static_cast<std::uint32_t>(m.section);
    const float scroll=follow(m,motionKey(scrollAnim,section),static_cast<float>(focusRow?focusRow-1:0),22,0.002f);
    const float ringRow=follow(m,motionKey(ringAnim,section),static_cast<float>(focusRow),22,0.002f);
    const float ringColumn=follow(m,motionKey(ringAnim,section,1),static_cast<float>(focus%columns),36,0.002f);
    constexpr float x=56, y=228, stepX=300, stepY=198, clipBottom=1032;
    const Clip saved=c.clip();
    c.setClip(0,y-16,1920,clipBottom-y+16);
    const unsigned rows=(slots+columns-1)/columns;
    const unsigned firstRow=scroll>1?static_cast<unsigned>(std::floor(scroll))-1:0;
    const unsigned endRow=std::min(rows,static_cast<unsigned>(std::ceil(scroll+(clipBottom-y)/stepY))+2);
    for(unsigned row=firstRow;row<endRow;++row) {
        const float py=std::round(y+(static_cast<float>(row)-scroll)*stepY);
        const bool visible=py+landscapeH>=y-10&&py<clipBottom;
        for(unsigned col=0;col<columns;++col) {
            const unsigned i=row*columns+col;
            if(i>=slots)break;
            const float px=x+col*stepX;
            if(i<v.count) {
                if(visible)landscapeCard(c,m,v.games[i],px,py,i==focus);
                else if(m.art&&*v.games[i].art)m.art->want(v.games[i].art,art::Kind::tile,m.frame,true);
            } else landscapePageCard(c,px,py,v.state==CloudState::loading,v.state==CloudState::failed);
        }
    }
    {
        const float fx=x+ringColumn*stepX, fy=y+(ringRow-scroll)*stepY;
        c.roundRectStroke(fx-9,fy-9,landscapeW+18,landscapeH+18,27,5,accent,60);
        focusFrame(c,fx,fy,landscapeW,landscapeH,18,150);
    }
    c.setClip(saved);
}

void searchField(Canvas& c, float x, float y, float w, string_view text, bool query) {
    c.roundRect(x,y,w,60,30,shell,158);
    c.roundRectStroke(x,y,w,60,30,1,face,seamAlpha);
    const float cy=y+30;
    glyph(c,Glyph::triangle,x+15,cy);
    c.ring(x+84,cy-3,7,2.4f,face);c.line(x+89,cy+2,x+95,cy+8,2.6f,face);
    fitted(c,Face::bold,18,x+110,cy,text,w-110-24,query?face:muted);
}
struct Message { const char* title; const char* body; Button primary; Button secondary; };
void centeredMessage(Canvas& c, float cx, float cy, float width, const Message& msg) {
    const unsigned lines=wrappedText(c,Face::semibold,18,0,0,26,msg.body?msg.body:"",width,3,muted,255,false);
    const bool buttons=msg.primary.text||msg.secondary.text;
    const float h=42+(lines?14+lines*26.0f:0)+(buttons?28+72:0);
    float y=cy-h/2;
    fitted(c,Face::black,30,cx-width/2,y+21,msg.title,width,face);
    y+=42;
    if(lines) {
        y+=14;
        const float bw=std::min(width,measureText(Face::semibold,18,msg.body));
        wrappedText(c,Face::semibold,18,lines>1?cx-width/2:cx-bw/2,y,26,msg.body,width,3,muted);
        y+=lines*26.0f;
    }
    if(!buttons)return;
    y+=28;
    const float pw=msg.primary.text?buttonWidth(msg.primary):0, sw=msg.secondary.text?buttonWidth(msg.secondary):0;
    float x=cx-(pw+sw+(pw&&sw?14:0))/2;
    if(msg.primary.text)x+=actionButton(c,msg.primary,x,y)+14;
    if(msg.secondary.text)actionButton(c,msg.secondary,x,y);
}
Message catalogMessage(const Model& m, char* buffer, std::size_t size) {
    const auto& v=catalogFor(m.section,m.session,m.library,m.recent);
    const bool library=m.section==Section::library;
    const char* query=queryText(m);
    if(m.screen==Screen::catalogLoading)
        return {library?"Loading your library\xE2\x80\xA6":"Loading the live catalog\xE2\x80\xA6",
                library?PBOX_APP_NAME " is asking NVIDIA for the games on your account.":PBOX_APP_NAME " is asking NVIDIA for the games you can stream.",{},{}};
    if(m.screen==Screen::catalogError) {
        const char* retry=std::strstr(v.message,"HTTP 401")?"Refresh NVIDIA login":"Try again";
        return {library?"Your library didn\xE2\x80\x99t load":"Catalog unavailable",*v.message?tr(m,v.message):"No details reported",{Glyph::cross,retry,true},{}};
    }
    if(v.hasNext) {
        localizedSnprintf(buffer,size,PBOX_APP_NAME " looked through catalog page %u without finding a game you own. More pages remain, so your library may continue further on.",v.page+1);
        return {"No owned games found yet",buffer,{Glyph::cross,"Keep looking",true},{Glyph::square,"Refresh"}};
    }
    if(library)return {"Nothing in your library yet","Games you add to your GeForce NOW library on your NVIDIA account show up here. The Store has the full catalog.",{Glyph::cross,"Open Store",true},{Glyph::square,"Refresh"}};
    if(*query)localizedSnprintf(buffer,size,"Nothing matched \xE2\x80\x9C%.100s\xE2\x80\x9D. Try a shorter title.",query);
    else localizedSnprintf(buffer,size,"%s",v.message);
    return {"No games found",buffer,{Glyph::triangle,"Search",true},{Glyph::square,"Refresh"}};
}

void arabicLabel(Canvas& c, const PboxArabicMask& mask, float x, float y, Color color=face) {
    // These are pre-shaped static masks only; dynamic catalog/user strings keep the existing text path.
    c.coverage(static_cast<int>(std::lround(x)),static_cast<int>(std::lround(y)),mask.width,mask.height,mask.data,mask.width,color);
}
void featuredHero(Canvas& c, const Model& m, const CloudView& v, unsigned focus) {
    const unsigned selected=v.count?std::min(focus,v.count-1):0;
    const Game* game=v.count?&v.games[selected]:nullptr;
    constexpr float x=0, y=0, w=1920, h=590, ix=64;
    c.rectangle(0,0,1920,590,shell);
    const Clip saved=c.clip();
    c.setClip(x,y,w,h);
    if(game&&wantHero(m,game)) {
        // A full-bleed 16:9 banner, cropped vertically rather than stretched.
        constexpr float aw=1920, ah=1080;
        m.art->draw(c,game->hero,art::Kind::hero,0,y-(ah-h)*0.08f,aw,ah,0,255);
    } else if(game&&m.art&&*game->art) {
        const auto state=m.art->want(game->art,art::Kind::tile,m.frame);
        if(state==art::State::ready) {
            constexpr float aw=560, ah=aw*art::tileHeight/art::tileWidth;
            m.art->draw(c,game->art,art::Kind::tile,1300,y-(ah-h)*0.12f,aw,ah,0,235);
        }
        if(state==art::State::loading)shimmer(c,m,700,y+40,1150,h-80,0);
    }
    // Left fade built once: a 1-pixel-tall alpha mask repeated down the hero.
    static unsigned char scrim[1920];
    static bool scrimReady=false;
    if(!scrimReady) {
        for(unsigned column=0;column<1920;++column) {
            const float t=static_cast<float>(column)/1919.0f;
            const float a=std::clamp((0.62f-t)/0.55f,0.0f,1.0f);
            scrim[column]=static_cast<unsigned char>(0.97f*std::pow(a,0.9f)*255.0f+0.5f);
        }
        scrimReady=true;
    }
    c.coverage(0,static_cast<int>(y),1920,static_cast<unsigned>(h),scrim,0,shell,255);
    c.scrim(x,y+h-260,w,260,0,0.0f,shell,250);
    c.setClip(saved);
    // Badges.
    c.roundRect(1440,150,160,44,12,shell,210);
    c.roundRectStroke(1440,150,160,44,12,1,accent,160);
    labelCenter(c,Face::black,16,1520,172,"PBOX PASS",accent,0.06f);
    c.roundRect(1612,150,196,44,12,rgb(0xFF9A1F),240);
    labelCenter(c,Face::black,15,1710,172,"CLOUD STREAM",faceText,0.06f);
    if(!game)return;
    float titleSize=66;
    while(titleSize>44&&wrappedText(c,Face::black,titleSize,0,0,titleSize*1.02f,game->title,860,2,face,255,false)>2)titleSize-=6;
    const float pitch=std::round(titleSize*1.02f);
    const unsigned lines=wrappedText(c,Face::black,titleSize,ix,196,pitch,game->title,860,2,face);
    const float ty=196+lines*pitch+30;
    fitted(c,Face::semibold,24,ix,ty,m.arabic?"بث مباشر بجودة عالية إلى جهازك، دون تنزيل أو انتظار.":"Stream directly to your PS4 in high quality, with no downloads.",800,face);
    const bool nextPage=m.focus>=v.count;
    const bool retry=v.state==CloudState::failed;
    constexpr float by=402, bw=450, bh=64;
    c.roundRect(ix-14,by-14,bw+28,bh+28,46,accent,20);
    c.roundRect(ix-8,by-8,bw+16,bh+16,40,accent,42);
    c.roundRect(ix-3,by-3,bw+6,bh+6,35,accent,80);
    c.roundRect(ix,by,bw,bh,32,accent);
    const float cy=by+bh/2;
    if(!nextPage&&!retry) {
        // Play triangle, then the two scripts in separate draw calls (the shaper reverses a whole mixed run).
        for(unsigned r=0;r<28;++r) {
            const float t=1-std::abs(static_cast<float>(r)-13.5f)/14.0f;
            c.rectangle(static_cast<unsigned>(ix+50),static_cast<unsigned>(cy-14+r),static_cast<unsigned>(24*t+0.5f),1,faceText);
        }
        const char* play=m.arabic?"العب الآن":"PLAY NOW";
        labelCenter(c,m.arabic?Face::semibold:Face::black,24,ix+bw/2+12,cy,play,faceText,0.02f);
    } else fitted(c,Face::extrabold,19,ix+40,cy,retry?"Retry catalog page":v.state==CloudState::loading?"Loading next page":"Load next page",360,faceText);
    for(unsigned i=0;i<3;++i)
        c.roundRect(874+i*62.0f,523,44,5,2.5f,i==0?accent:face,i==0?255:80);
}
void collectionHeading(Canvas& c, const Model& m, const CloudView& v) {
    (void)v;
    const bool recent=m.section==Section::recent;
    const char* en=recent?"RECENTLY PLAYED":"MY FAVORITES";
    const char* ar=recent?"الأخيرة":"مفضلاتي";
    constexpr float y=573;
    bilingualHeading(c,m,49,y,en,ar,28);
    const float capW=measureText(Face::black,13,"R1",0.04f)+20;
    keycap(c,1874,y,"R1");
    const char* all=m.arabic?"الكل":"SEE ALL";
    const float allW=measureText(m.arabic?Face::semibold:Face::black,m.arabic?24:14,all);
    label(c,m.arabic?Face::semibold:Face::black,m.arabic?24:14,1874-capW-14-allW,y,all,face);
    keycap(c,1874-capW-14-allW-14,y,"L1");
}

const Hint closeAppHint{Glyph::circle,"Back"};
void catalogChrome(Canvas& c, const Model& m, const char* title, const CloudView& v, bool hasGames, const Message& msg) {
    const Hint left[]={{Glyph::triangle,"Search"},closeAppHint};
    Hint right[2]{};
    unsigned n=0;
    if(m.screen!=Screen::catalogLoading)right[n++]={Glyph::square,"Refresh"};
    if(hasGames)right[n++]={Glyph::cross,v.state==CloudState::failed?"Try again":"Details"};
    else if(msg.primary.glyph==Glyph::cross)right[n++]={Glyph::cross,msg.primary.text};
    chrome(c,m,title,true,left,2,right,n);
}
void libraryScreen(Canvas& c, const Model& m) {
    const auto& v=m.library;
    // Keep already-loaded rows visible while background pagination continues.
    const bool hasGames=v.count&&(m.screen==Screen::grid||m.screen==Screen::catalogLoading||m.screen==Screen::catalogError);
    const unsigned focus=hasGames?std::min(m.focus,v.count-1):0;
    screenBase(c,rgb(0x0A0D0A));
    pageLayer(c,m);
    const char* query=queryText(m);
    bilingualHeading(c,m,56,166,"MY LIBRARY","مكتبتي",34);
    searchField(c,530,136,520,*query?query:"Search your library",*query!=0);
    if(v.count) {
        char summary[96];
        if(m.arabic)localizedSnprintf(summary,sizeof(summary),v.hasNext||v.state==CloudState::loading?"%u لعبة · جارٍ التحميل":"%u لعبة",v.count);
        else localizedSnprintf(summary,sizeof(summary),v.hasNext||v.state==CloudState::loading?"%u GAMES · LOADING MORE":"%u GAMES",v.count);
        labelRight(c,Face::mono,15,1874,166,summary,muted,0.08f);
    }
    char body[256];
    const Message msg=hasGames?Message{}:catalogMessage(m,body,sizeof(body));
    if(hasGames) {
        landscapeGrid(c,m,v);
        if(v.state==CloudState::failed) {
            char error[256];localizedSnprintf(error,sizeof(error),"Couldn\xE2\x80\x99t load that page \xC2\xB7 %s",v.message);
            panel(c,96,988,1728,34,10,true);
            fitted(c,Face::semibold,15,114,1005,error,1692,coral);
        }
    } else {
        centeredMessage(c,960,620,1100,msg);
    }
    catalogChrome(c,m,"Library",v,hasGames,msg);
}
// Home: one page, four focusable rows. The hero (row 0) is the selected Recently
// Played game; below it sit Recently Played, My Favorites and the merged Library.
// This replaces the old single-grid Recent screen, which is why it opens first.
void homeHeart(Canvas& c,float x,float y,Color color) {
    c.disc(x-4,y-3,5,color);c.disc(x+4,y-3,5,color);
    c.triangle(static_cast<unsigned>(std::lround(x)),static_cast<unsigned>(std::lround(y-1)),9,11,color);
}
void homeCard(Canvas& c,const Model& m,const Game& game,float x,float y,bool focused) {
    constexpr float w=236,h=132;
    c.roundRect(x,y,w,h,14,storeInfo(game.store).color);
    art::State state=art::State::missing;
    if(m.art&&*game.art)state=m.art->want(game.art,art::Kind::tile,m.frame);
    const Clip saved=c.clip();
    c.setClip(x,y,w,h);
    if(state==art::State::ready&&m.art) {
        const float artH=w*art::tileHeight/art::tileWidth;
        m.art->draw(c,game.art,art::Kind::tile,x,y-(artH-h)*0.1f,w,artH,14,255);
    } else {
        if(state==art::State::loading)shimmer(c,m,x,y,w,h,14);
        wrappedText(c,Face::black,15,x+12,y+18,20,game.title,w-24,2,face);
    }
    c.scrim(x,y+h-44,w,44,0,0.0f,black,225);
    fitted(c,Face::extrabold,13,x+11,y+h-17,game.title,w-52,face);
    storeMark(c,x+w-19,y+h-19,18,game.store);
    if(game.favorite)homeHeart(c,x+w-14,y+14,accent);
    c.setClip(saved);
    c.roundRectStroke(x,y,w,h,14,focused?3:1,focused?accent:face,focused?255:35);
    if(focused) {
        c.roundRectStroke(x-3,y-3,w+6,h+6,17,3,accent,150);
        c.roundRectStroke(x-7,y-7,w+14,h+14,21,4,accent,70);
    }
}
void homeHero(Canvas& c,const Model& m,const Game* game,bool focused) {
    constexpr float h=430;
    c.rectangle(0,0,1920,h,shell);
    const Clip saved=c.clip();
    c.setClip(0,0,1920,h);
    if(game&&m.art&&*game->hero&&wantHero(m,game)) {
        m.art->draw(c,game->hero,art::Kind::hero,0,-70,1920,1080,0,255);
    } else if(game&&m.art&&*game->art) {
        const auto state=m.art->want(game->art,art::Kind::tile,m.frame);
        if(state==art::State::ready) {
            constexpr float aw=520,ah=aw*art::tileHeight/art::tileWidth;
            m.art->draw(c,game->art,art::Kind::tile,1340,-40,aw,ah,0,220);
        }
        if(state==art::State::loading)shimmer(c,m,1300,30,520,h-60,0);
    }
    c.scrim(0,0,1180,h,0,0.0f,shell,232);
    c.scrim(0,h-140,1920,140,0,0.0f,shell,220);
    c.setClip(saved);
    eyebrow(c,64,132,m.arabic?"مميزة":"FEATURED",accent,16);
    if(!game) {
        fitted(c,Face::black,58,64,190,m.arabic?"مرحبًا بك في PBOX-NOW":"Welcome to PBOX-NOW",1180,face);
        wrappedText(c,Face::semibold,24,64,290,34,m.arabic?"اختر لعبة من المكتبة لتبدأ البث.":"Choose a game from your library to start streaming.",1000,2,muted);
        return;
    }
    float size=58;
    while(size>40&&wrappedText(c,Face::black,size,0,0,size*1.02f,game->title,1000,2,face,255,false)>2)size-=6;
    const float pitch=std::round(size*1.02f);
    const unsigned lines=wrappedText(c,Face::black,size,64,170,pitch,game->title,1000,2,face);
    const float metaY=170+lines*pitch+18;
    char meta[128];
    localizedSnprintf(meta,sizeof(meta),"%s \xC2\xB7 %s",storeName(game->store),game->owned?(m.arabic?"في مكتبتك":"In your library"):(m.arabic?"من الكتالوج":"From the catalog"));
    fitted(c,Face::semibold,19,64,metaY,meta,760,muted);
    constexpr float by=330,bw=300,bh=62;
    const Button details{Glyph::cross,m.arabic?"التفاصيل":"Details",true};
    actionButton(c,details,64,by,bh,bw,22,30);
    focusRing(c,m,0,64,by,bw,bh,26,140);
    if(focused) {
        c.roundRectStroke(58,by-6,bw+12,bh+12,31,2,accent,170);
        c.roundRectStroke(52,by-12,bw+24,bh+24,35,3,accent,70);
    }
    if(game->favorite)homeHeart(c,64+bw+30,by+30,accent);
}
void homeShelf(Canvas& c,const Model& m,const CloudView& v,float y,const char* en,const char* ar,unsigned row,bool focused) {
    bilingualHeading(c,m,64,y-22,m.arabic?ar:en,m.arabic?ar:en,24);
    const unsigned selected=v.count?std::min(m.homeCol[row],v.count-1):0;
    if(!v.count) {
        fitted(c,Face::semibold,16,64,y+18,row==2?(m.arabic?"لا مفضلات بعد \xE2\x80\x94 اضغط مربع على أي لعبة":"No favorites yet \xE2\x80\x94 press SQUARE on any game"):(m.arabic?"لا توجد ألعاب بعد":"No games here yet"),1000,muted);
        return;
    }
    constexpr unsigned visible=7;
    const unsigned start=selected>=visible/2?selected-visible/2:0;
    const unsigned end=std::min(v.count,start+visible);
    for(unsigned i=start;i<end;++i) {
        const float x=64+static_cast<float>(i-start)*252.0f;
        homeCard(c,m,v.games[i],x,y,i==selected&&focused);
    }
    if(v.count>visible) {
        char count[48];
        localizedSnprintf(count,sizeof(count),"%u \xC2\xB7 %u",selected+1,v.count);
        labelRight(c,Face::black,14,1856,y-22,count,accent,0.04f);
    }
}
const CloudView& emptyCatalogView() noexcept {
    // CloudView is ~2 MB; a function-local static keeps the fallback off the stack.
    static CloudView view;
    view.state=CloudState::catalog;
    return view;
}
void homeScreen(Canvas& c,const Model& m) {
    const CloudView& favorites=m.favorites?*m.favorites:emptyCatalogView();
    screenBase(c,rgb(0x0A1A06));
    pageLayer(c,m);
    const Game* featured=m.recent.count?&m.recent.games[std::min(m.homeCol[0],m.recent.count-1)]:
        m.library.count?&m.library.games[std::min(m.homeCol[0],m.library.count-1)]:nullptr;
    homeHero(c,m,featured,m.homeRow==0);
    homeShelf(c,m,m.recent,470,"RECENTLY PLAYED","الأخيرة",1,m.homeRow==1);
    homeShelf(c,m,favorites,650,"MY FAVORITES","مفضلاتي",2,m.homeRow==2);
    homeShelf(c,m,m.library,830,"MY LIBRARY","مكتبتي",3,m.homeRow==3);
    const Hint left[]={{Glyph::triangle,"Search"},closeAppHint};
    const Hint right[]={{Glyph::square,"Favorite"},{Glyph::cross,"Details"}};
    chrome(c,m,"Home",true,left,2,right,2);
}
void storeStrip(Canvas& c, const CloudView& v, unsigned focus) {
    if(!v.count)return;
    focus=std::min(focus,v.count-1);
    const Game& game=v.games[focus];
    const float x=96, y=820, w=1728, h=96, cy=y+h/2;
    panel(c,x,y,w,h,32,true);
    unsigned siblings[4];
    const unsigned count=storeSiblings(v,focus,siblings,4);
    float facts=measureText(Face::mono,13,"AVAILABLE ON",0.12f)+22;
    for(unsigned i=0;i<count;++i)facts+=storeChipWidth(v.games[siblings[i]].store,32,6)+(i?8:0);
    char text[160];
    localizedSnprintf(text,sizeof(text),"In your %s library",storeName(game.store));
    if(game.owned)facts+=22+1+22+17+measureText(Face::extrabold,17,text);
    fitted(c,Face::black,26,x+29,cy-12,game.title,w-facts-80,face);
    char sub[96];localizedSnprintf(sub,sizeof(sub),"%s \xC2\xB7 game %u of %u \xC2\xB7 page %u",storeName(game.store),focus+1,v.count,v.page+1);
    label(c,Face::bold,16,x+29,cy+18,sub,muted);
    float at=x+w-29-facts;
    at+=label(c,Face::mono,13,at,cy,"AVAILABLE ON",muted,0.12f)+22;
    for(unsigned i=0;i<count;++i)at+=storeChip(c,at,cy,v.games[siblings[i]].store,32,6)+8;
    if(game.owned) {
        at+=14;c.roundRect(at,cy-22,1,44,0,face,seamAlpha);at+=23;
        dot(c,at+4.5f,cy,mint);
        label(c,Face::extrabold,17,at+17,cy,text,mint);
    }
}
void storeScreen(Canvas& c, const Model& m, bool hints=true) {
    const auto& v=m.session;
    const bool hasGames=(m.screen==Screen::grid||m.screen==Screen::search)&&v.count;
    const unsigned focus=hasGames?std::min(m.focus,v.count-1):0;
    screenBackground(c,m,hasGames?&v.games[focus]:nullptr,rgb(0x102B52));
    pageLayer(c,m);
    const char* query=queryText(m);
    eyebrow(c,96,130,*query?"Search results":"GeForce NOW catalog");
    char text[160],body[256];
    const Message msg=hasGames?Message{}:catalogMessage(m,body,sizeof(body));
    if(*query)localizedSnprintf(text,sizeof(text),"\xE2\x80\x9C%.100s\xE2\x80\x9D",query);
    else localizedSnprintf(text,sizeof(text),"Available games");
    const float tw=fitted(c,Face::black,40,96,166,text,900,face,-0.02f);
    searchField(c,96+tw+28,136,std::min(560.0f,1824-420-(96+tw+28)),*query?"New search":"Search all games",false);
    if(v.count) {
        if(v.hasNext)localizedSnprintf(text,sizeof(text),"Page %u \xC2\xB7 %u loaded \xC2\xB7 more available",v.page+1,v.count);
        else localizedSnprintf(text,sizeof(text),"Page %u \xC2\xB7 %u loaded",v.page+1,v.count);
        upper(text);
        labelRight(c,Face::mono,15,1824,173,text,muted,0.09f);
    }
    if(hasGames) {
        posterGrid(c,m,v,focus,{100,208,174,256,812,gridColumns(Section::browse)});
        if(v.state==CloudState::failed) {
            char error[256];localizedSnprintf(error,sizeof(error),"Couldn\xE2\x80\x99t load that page \xC2\xB7 %s",v.message);
            const float ew=std::min(measureText(Face::semibold,17,error)+56,1728.0f);
            panel(c,960-ew/2,760,ew,44,22,true);
            fitted(c,Face::semibold,17,960-ew/2+28,782,error,ew-56,coral);
        }
        storeStrip(c,v,focus);
    } else centeredMessage(c,960,502,900,msg);
    if(hints)catalogChrome(c,m,"Store",v,hasGames,msg);
}

string_view profileName(StreamProfile p, char* buffer, std::size_t size) {
    const auto s=settingsFor(p);
    if(p==StreamProfile::internet_weak||p==StreamProfile::internet_medium) {
        localizedSnprintf(buffer,size,"%s internet %dp%d / %d Mb/s",p==StreamProfile::internet_weak?"Weak":"Medium",s.height,s.fps,s.bitrate_kbps/1000);
        return buffer;
    }
    const char* prefix=p==StreamProfile::quality?"Quality ":p==StreamProfile::smooth?"Smooth ":p==StreamProfile::experimental?"Experimental ":p==StreamProfile::compatibility?"Compatibility ":"";
    if(s.height>=2160)localizedSnprintf(buffer,size,"%s4K%d %s",prefix,s.fps,s.hdr()?"HDR":"SDR");
    else localizedSnprintf(buffer,size,"%s%dp%d",prefix,s.height,s.fps);
    return buffer;
}
bool isPreset(const StreamSettings& s) {
    for(unsigned i=0;i<static_cast<unsigned>(StreamProfile::count);++i)if(presetFor(static_cast<StreamProfile>(i),s)==s)return true;
    return false;
}
string_view settingsName(const StreamSettings& s, char* buffer, std::size_t size) {
    for(unsigned i=0;i<static_cast<unsigned>(StreamProfile::count);++i)
        if(presetFor(static_cast<StreamProfile>(i),s)==s)return profileName(static_cast<StreamProfile>(i),buffer,size);
    if(s.height>=2160)localizedSnprintf(buffer,size,"Custom 4K%d %s",s.fps,s.hdr()?"HDR":"SDR");
    else localizedSnprintf(buffer,size,"Custom %dp%d%s",s.height,s.fps,s.hdr()?" HDR":"");
    return buffer;
}
const char* codecLabel(const StreamSettings& s) {return s.hdr()?"HEVC \xC2\xB7 10-bit \xC2\xB7 HDR":s.tenBit()?"HEVC \xC2\xB7 10-bit":"H.264 \xC2\xB7 8-bit";}
string_view outputLabel(const Model& m) {
    string_view output(m.output?m.output:"");
    if(output.rfind("OUTPUT ",0)==0)output.remove_prefix(7);
    return output;
}

void factRow(Canvas& c, float x, float cy, float w, string_view key, string_view value, Color valueColor=face) {
    label(c,Face::bold,19,x,cy,key,muted);
    const float vw=std::min(measureText(Face::extrabold,19,value),w*0.66f);
    fitted(c,Face::extrabold,19,x+w-vw,cy,value,vw+1,valueColor);
}
void detail(Canvas& c, const Model& m) {
    const auto& cv=catalogFor(m.section,m.session,m.library,m.recent);
    if(!cv.count)return;
    const unsigned focus=std::min(m.focus,cv.count-1);
    const Game& game=cv.games[focus];
    detailBackground(c,m,&game);
    pageLayer(c,m);
    char text[256];
    localizedSnprintf(text,sizeof(text),"%s \xC2\xB7 %s",storeName(game.store),m.section==Section::library?"In your library":m.section==Section::recent?"Recently played":"From the catalog");
    eyebrow(c,120,209,text,muted,15,860);
    float size=88;
    while(size>56&&wrappedText(c,Face::black,size,0,0,size*1.02f,game.title,860,3,face,255,false)>2)size-=8;
    const float pitch=std::round(size*1.02f);
    const unsigned lines=wrappedText(c,Face::black,size,120,222,pitch,game.title,860,2,face);
    const float copyBottom=222+lines*pitch;
    const float chipsTop=std::max(476.0f,copyBottom+40);
    eyebrow(c,120,chipsTop+9,"Play on");
    unsigned siblings[16];
    const unsigned count=storeSiblings(cv,focus,siblings,16);
    float x=120;
    const float chipY=chipsTop+31;
    for(unsigned i=0;i<count&&x<1300;++i) {
        const Game& entry=cv.games[siblings[i]];
        const bool selected=siblings[i]==focus, owned=m.section==Section::library||entry.owned;
        const char* ownership=owned?"Owned":"Not owned";
        const float textW=std::max(measureText(Face::black,19,storeName(entry.store)),measureText(Face::bold,15,ownership));
        const float w=14+42+14+textW+(selected?14+22:0)+24;
        if(selected){c.roundRect(x,chipY,w,72,24,face,41);c.roundRectStroke(x,chipY,w,72,24,1.5f,face,120);}
        else {c.roundRect(x,chipY,w,72,24,shell,179);c.roundRectStroke(x,chipY,w,72,24,1,face,seamAlpha);}
        storeMark(c,x+14+21,chipY+36,42,entry.store);
        label(c,Face::black,19,x+14+42+14,chipY+26,storeName(entry.store),face);
        label(c,Face::bold,15,x+14+42+14,chipY+48,ownership,owned?mint:muted);
        if(selected){const float cx=x+14+42+14+textW+14+11;c.line(cx-7,chipY+37,cx-2,chipY+42,3,accent);c.line(cx-2,chipY+42,cx+8,chipY+31,3,accent);}
        x+=w+12;
    }
    const float actionsY=chipY+72+34;
    localizedSnprintf(text,sizeof(text),"Play on %s",storeName(game.store));
    Button play{Glyph::cross,text,true};
    const float pw=buttonWidth(play,24,34)+12;
    actionButton(c,play,120,actionsY,72,pw,24,34);
    focusRing(c,m,0,120,actionsY,pw,72,36,140);
    if(m.detailAction)actionButton(c,{Glyph::triangle,m.detailAction},120+pw+14,actionsY,72,0,20,30);
    const float cardX=1352, cardY=470, cardW=472, ix=cardX+29, iw=cardW-58;
    const unsigned available=m.choiceCount, selected=std::min(m.choice,available?available-1:0);
    const StreamSettings& chosen=available?m.choices[selected]:m.defaults;
    char name[48],value[96];
    const float cardH=29+18+16+76+16+5*34+6+46+29;
    panel(c,cardX,cardY,cardW,cardH,32,true);
    float y=cardY+29;
    eyebrow(c,ix,y+9,"Next launch requests",muted,13);
    labelRight(c,Face::extrabold,15,ix+iw,y+9,"Settings \xC2\xB7 Streaming",muted);
    y+=18+16;
    c.roundRect(ix,y,iw,76,22,face,18);
    c.roundRectStroke(ix,y,iw,76,22,1,face,seamAlpha);
    fitted(c,Face::black,21,ix+20,y+26,selected==0?string_view("Your default"):settingsName(chosen,name,sizeof(name)),iw-130,face);
    localizedSnprintf(value,sizeof(value),"%u of %u \xC2\xB7 %s",selected+1,available,selected==0?settingsName(chosen,name,sizeof(name)).data():"this launch only");
    fitted(c,Face::semibold,15,ix+20,y+52,value,iw-110,muted);
    const float ax=ix+iw-36;
    c.disc(ax,y+38,22,face,selected>0?255:60);
    c.line(ax-6,y+33,ax,y+27,2.6f,faceText);c.line(ax,y+27,ax+6,y+33,2.6f,faceText);
    c.line(ax-6,y+43,ax,y+49,2.6f,faceText);c.line(ax,y+49,ax+6,y+43,2.6f,faceText);
    y+=76+16;
    if(chosen.height>=2160)localizedSnprintf(value,sizeof(value),"4K \xC2\xB7 %d FPS",chosen.fps);
    else localizedSnprintf(value,sizeof(value),"%dp \xC2\xB7 %d FPS",chosen.height,chosen.fps);
    factRow(c,ix,y+12,iw,"Picture",value);y+=34;
    factRow(c,ix,y+12,iw,"Codec",codecLabel(chosen));y+=34;
    factRow(c,ix,y+12,iw,"Decoding",chosen.hardware()?"Hardware":"Software");y+=34;
    localizedSnprintf(value,sizeof(value),"%d Mb/s max",chosen.bitrate_kbps/1000);
    factRow(c,ix,y+12,iw,"Bitrate",value);y+=34;
    factRow(c,ix,y+12,iw,"Output",outputLabel(m));y+=34+6;
    wrappedText(c,Face::semibold,15,ix,y,21,"The rig decides the final stream. These are requests, shown before launch only.",iw,2,muted);
    const Hint left[]={{Glyph::circle,"Back"},{Glyph::dpad,count>1?"Store \xC2\xB7 stream":"Stream"}};
    const Hint right[]={{Glyph::triangle,m.detailAction?m.detailAction:""},{Glyph::cross,play.text}};
    chrome(c,m,"",false,left,2,m.detailAction?right:right+1,m.detailAction?2:1,m.tile.stage==HomeTile::Stage::hidden);
}

void rowFrame(Canvas& c, const Model& m, float x, float y, float w, float h, bool focused) {
    if(!focused) {
        c.roundRect(x+18,y+h-1,w-36,1,0,face,23);
        return;
    }
    const std::uint32_t key=motionKey(focusAnim,pageKey(m),static_cast<std::uint32_t>(m.pane)+8);
    const float fy=follow(m,key,y,36), fh=follow(m,key+1,h,36);
    c.roundRect(x,fy,w,fh,24,face,26);
    c.roundRectStroke(x-5,fy-5,w+10,fh+10,29,5,accent,102);
    c.roundRectStroke(x,fy,w,fh,24,3,face);
}
void rowText(Canvas& c, float x, float y, float h, string_view title, string_view description, Color descColor=muted, bool dirty=false, Color titleColor=face, float maxWidth=700) {
    const bool desc=!description.empty();
    const float top=y+(h-(desc?51:26))/2;
    const float tw=fitted(c,Face::black,21,x+22,top+13,title,maxWidth,titleColor);
    if(dirty)c.disc(x+22+tw+12,top+13,5,yellow);
    if(desc)fitted(c,Face::semibold,16,x+22,top+29+11,description,maxWidth,descColor);
}
struct Option { const char* text; bool on, disabled; };
void unavailableIcon(Canvas& c, float cx, float cy, Color color) {c.ring(cx,cy,7,2.2f,color);c.line(cx-5,cy+5,cx+5,cy-5,2.2f,color);}
float segments(Canvas& c, const Model& m, unsigned id, float rightX, float cy, const Option* options, unsigned count) {
    float widths[4],starts[4],total=6*(count-1.0f);
    for(unsigned i=0;i<count;++i){widths[i]=36+measureText(Face::black,16,options[i].text)+(options[i].disabled?22:0);total+=widths[i];}
    float x=rightX-total;
    int on=-1;
    for(unsigned i=0;i<count;++i) {
        starts[i]=x;
        if(options[i].on)on=static_cast<int>(i);
        c.roundRectStroke(x,cy-22,widths[i],44,22,1,face,46);
        x+=widths[i]+6;
    }
    float pill=0,pillW=0;
    if(on>=0) {
        const std::uint32_t key=motionKey(segmentAnim,id);
        pill=follow(m,key,starts[on],34);pillW=follow(m,key+1,widths[on],34);
        c.roundRect(pill,cy-22,pillW,44,22,face);
    }
    for(unsigned i=0;i<count;++i) {
        const auto& o=options[i];
        const float overlap=std::clamp((std::min(pill+pillW,starts[i]+widths[i])-std::max(pill,starts[i]))/widths[i],0.0f,1.0f);
        const Color ink=mix(o.disabled?dim:face,faceText,overlap);
        float tx=starts[i]+18;
        if(o.disabled){unavailableIcon(c,tx+7,cy,ink);tx+=22;}
        label(c,Face::black,16,tx,cy,o.text,ink);
    }
    return total;
}
void toggle(Canvas& c, const Model& m, unsigned id, float rightX, float cy, bool on) {
    const float t=follow(m,motionKey(toggleAnim,id),on?1.0f:0.0f,34,0.002f);
    const float x=rightX-64;
    c.roundRect(x,cy-18,64,36,18,face,46);
    if(t>0)c.roundRect(x,cy-18,64,36,18,mint,alphaOf(t));
    c.disc(x+4+28*t+14,cy,14,face);
}
void chevron(Canvas& c, float cx, float cy, int direction, Color color) {
    const float d=4.5f*static_cast<float>(direction);
    c.line(cx-d,cy-8,cx+d,cy,3,color);c.line(cx+d,cy,cx-d,cy+8,3,color);
}
float cycler(Canvas& c, float rightX, float cy, string_view text, bool focused, int index=-1, unsigned count=0) {
    const float w=44+6+190+6+44, x=rightX-w;
    for(int side=0;side<2;++side) {
        const float cx=side?rightX-22:x+22;
        if(focused)c.disc(cx,cy,22,face);
        else c.ring(cx,cy,21.5f,1,face,56);
        chevron(c,cx,cy,side?1:-1,focused?faceText:face);
    }
    const bool dots=count>1&&count<=12;
    labelCenter(c,Face::black,20,x+50+95,dots?cy-7:cy,text,face);
    if(dots) {
        float dw=0;for(unsigned i=0;i<count;++i)dw+=(static_cast<int>(i)==index?18:6)+(i?5:0);
        float dx=x+50+95-dw/2;
        for(unsigned i=0;i<count;++i){const bool on=static_cast<int>(i)==index;c.roundRect(dx,cy+12,on?18:6,6,3,face,on?255:90);dx+=(on?18:6)+5;}
    }
    return w;
}
float valuePill(Canvas& c, float rightX, float cy, string_view text, bool danger, bool enabled=true) {
    const float w=std::min(460.0f,measureText(Face::black,18,text)+66), x=rightX-w;
    const Color ink=!enabled?dim:danger?coral:face;
    if(danger){c.roundRect(x,cy-24,w,48,24,coral,26);c.roundRectStroke(x,cy-24,w,48,24,1.5f,coral,153);}
    else {c.roundRect(x,cy-24,w,48,24,face,26);c.roundRectStroke(x,cy-24,w,48,24,1,face,46);}
    fitted(c,Face::black,18,x+20,cy,text,w-66,ink);
    chevron(c,rightX-25,cy,1,ink);
    return w;
}
float infoValue(Canvas& c, float rightX, float cy, string_view text, Color color=muted, float maxWidth=560) {
    const float w=std::min(measureText(Face::black,18,text),maxWidth);
    fitted(c,Face::black,18,rightX-w,cy,text,maxWidth,color);
    return w;
}

constexpr float rowsX=515, rowsW=1274, rowsTop=213;
struct DraftStatus { const char* title; const char* body; Color tone; char buffer[96]; };
DraftStatus draftStatus(const Model& m) {
    DraftStatus s{};
    const unsigned dirty=changedRows(m.draft,m.defaults);
    const char* problem=settingsProblem(m.draft,m.draftAvailable);
#ifdef OPENNOW_PS4
    // Changes apply on their own; a valid change is only "dirty" until the worker saves it.
    if(dirty&&problem){s.title="Not applied";s.body=problem;s.tone=coral;return s;}
    if(dirty&&m.adjusted){localizedSnprintf(s.buffer,sizeof(s.buffer),"%u setting%s adjusted",m.adjusted,m.adjusted==1?"":"s");s.title=s.buffer;s.body="Changed to fit Software decoding. Applied right away.";s.tone=yellow;return s;}
    if(dirty){s.title="Applied";s.body="Saved on this PS4. Used when you press Play.";s.tone=mint;return s;}
#endif
    if(dirty&&problem){s.title="Can\xE2\x80\x99t save yet";s.body=problem;s.tone=coral;}
    else if(dirty&&m.adjusted){localizedSnprintf(s.buffer,sizeof(s.buffer),"%u setting%s adjusted",m.adjusted,m.adjusted==1?"":"s");s.title=s.buffer;s.body="Changed to fit Software decoding. Kept until you Save or Revert.";s.tone=yellow;}
    else if(dirty){localizedSnprintf(s.buffer,sizeof(s.buffer),"%u unsaved change%s",rowCount(dirty),rowCount(dirty)==1?"":"s");s.title=s.buffer;s.body="Kept until you Save or Revert, even if you leave.";s.tone=yellow;}
    else if(m.settings.saveError){localizedSnprintf(s.buffer,sizeof(s.buffer),"Couldn\xE2\x80\x99t save on this PS4 \xC2\xB7 error %d",m.settings.saveError);s.title="Not saved";s.body=s.buffer;s.tone=coral;}
    else if(m.settings.savedUnavailable){s.title="Saved choice not qualified";s.body="It doesn\xE2\x80\x99t work on this PS4 or output now. Using the best available.";s.tone=yellow;}
    else if(m.settings.loadCorrupt||m.settings.loadUnreadable){s.title="Saved settings ignored";s.body="They couldn\xE2\x80\x99t be read. Using the best available.";s.tone=yellow;}
#ifdef OPENNOW_PS4
    else {s.title=m.settings.saved?"Saved on this PS4":"Best available";s.body="Changes apply right away. Used when you press Play.";s.tone=mint;}
#else
    else {s.title=m.settings.saved?"Saved on this PS4":"Best available";s.body=m.settings.saved?"Used when you press Play.":"Used when you press Play. Not saved yet.";s.tone=mint;}
#endif
    return s;
}
// Sidebar rows: 52 px apart (58 left the 7th pane, Network, under the summary card).
constexpr float navTop=168, navStep=52;
void draftCard(Canvas& c, const Model& m) {
    const StreamSettings& d=m.draft;
    // Below the last pane row, down to the sidebar panel's inner edge (y 900).
    const float x=119, y=navTop+(settingsPanes-1)*navStep+38, w=314, h=900-y, ix=x+22, iw=w-44;
    c.roundRect(x,y,w,h,26,face,10);
    c.roundRectStroke(x,y,w,h,26,1,face,seamAlpha);
    char text[96];
    float at=y+30;
    const bool input=m.pane==SettingsPane::controller;
    eyebrow(c,ix,at,input?"Next stream":"Requested",accent,13);at+=30;
    if(input) {
        localizedSnprintf(text,sizeof(text),"Dead zones L %d%% \xC2\xB7 R %d%%",d.controller_left_deadzone,d.controller_right_deadzone);
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=26;
        localizedSnprintf(text,sizeof(text),"Vibration %d%%",d.vibration_intensity);
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=26;
        localizedSnprintf(text,sizeof(text),"Mouse speed %d%%",d.mouse_sensitivity);
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=26;
        fitted(c,Face::mono,15,ix,at,d.persist_game_settings?"Keep game settings":"Fresh game settings",iw,face);at+=22;
        rule(c,ix,at,iw);at+=26;
        eyebrow(c,ix,at,"Applies to",muted,13);at+=14;
        at+=wrappedText(c,Face::semibold,14,ix,at,22,"Every controller on this PS4, from the next stream",iw,2,muted)*22.0f+12;
    } else {
        localizedSnprintf(text,sizeof(text),"%d\xC3\x97%d \xC2\xB7 %d FPS",d.width,d.height,d.fps);
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=26;
        localizedSnprintf(text,sizeof(text),"%s \xC2\xB7 %s \xC2\xB7 %d Mb/s",d.tenBit()?"HEVC":"H.264",d.hdr()?"HDR":"SDR",d.bitrate_kbps/1000);
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=26;
        fitted(c,Face::mono,15,ix,at,d.hardware()?"Hardware decoding":"Software decoding",iw,face);at+=26;
        localizedSnprintf(text,sizeof(text),"%s audio",d.audio_mode==audio::Mode::automatic?"Auto":d.audio_mode==audio::Mode::stereo?"Stereo":audio::modeLabel(d.audio_mode));
        fitted(c,Face::mono,15,ix,at,text,iw,face);at+=22;
        rule(c,ix,at,iw);at+=26;
        eyebrow(c,ix,at,"This PS4 output",muted,13);at+=14;
        at+=wrappedText(c,Face::mono,14,ix,at,22,outputLabel(m),iw,2,muted)*22.0f+12;
    }
    const auto s=draftStatus(m);
    c.roundRect(ix-8,at,iw+16,y+h-14-at,18,s.tone,20);
    c.disc(ix+8,at+24,5,s.tone);
    fitted(c,Face::black,18,ix+22,at+24,s.title,iw-26,face);
    wrappedText(c,Face::semibold,15,ix+4,at+42,20,s.body,iw-8,3,muted);
}
void streamPane(Canvas& c, const Model& m) {
    const StreamSettings& d=m.draft;
    const unsigned dirty=changedRows(d,m.defaults);
    const char* problem=settingsProblem(d,m.draftAvailable);
    const bool anyHardware=m.caps.h264Hardware||m.caps.hevcSdr||m.caps.hevcHdr;
    char text[96],name[48];
#ifdef OPENNOW_PS4
    char help[128];
#endif
    for(unsigned i=0;i<static_cast<unsigned>(StreamRow::count);++i) {
        const auto row=static_cast<StreamRow>(i);
        const float h=80, y=rowsTop+i*(h+4), cy=y+h/2, rx=rowsX+rowsW-22;
        const bool focused=m.settingsContent&&m.settingsRow==i;
        rowFrame(c,m,rowsX,y,rowsW,h,focused);
        const char* head="";const char* sub="";Color subColor=muted;
        switch(row) {
        case StreamRow::preset: {
            head="Preset";
            int index=-1;
            for(unsigned p=1;p<m.choiceCount;++p){char a[48],b[48];if(settingsName(m.choices[p],a,sizeof(a))==settingsName(d,b,sizeof(b)))index=static_cast<int>(p-1);}
            localizedSnprintf(text,sizeof(text),"%u qualified presets \xC2\xB7 edits make it Custom",m.choiceCount?m.choiceCount-1:0);
            sub=text;
            cycler(c,rx,cy,isPreset(d)?settingsName(d,name,sizeof(name)):string_view("Custom"),focused,index,m.choiceCount?m.choiceCount-1:0);
            break;
        }
        case StreamRow::decoding: {
            head="Decoding";
            sub=!anyHardware?"Hardware decoding isn\xE2\x80\x99t qualified on this PS4":d.hardware()?"PS4 video decoder":"CPU decoding, H.264 only";
            if(!anyHardware)subColor=yellow;
            const Option o[]={{"Hardware accelerated",d.hardware(),!anyHardware},{"Software",!d.hardware(),false}};
            segments(c,m,0,rx,cy,o,2);
            break;
        }
        case StreamRow::codec: {
            head="Codec";
            const bool hevc=m.caps.hevcSdr||m.caps.hevcHdr;
#ifdef OPENNOW_PS4
            sub=!d.hardware()?"Software decodes H.264 only":!hevc?"HEVC needs a PS4 Pro":"AV1 is unavailable in this port";
#else
            sub=!d.hardware()?"Software decodes H.264 only":!hevc?"HEVC isn\xE2\x80\x99t qualified on this PS4":"AV1 is unavailable in this port";
#endif
            if(!d.hardware()||!hevc)subColor=yellow;
            const Option o[]={{"H.264",!d.tenBit(),d.hardware()&&!m.caps.h264Hardware},{"HEVC",d.tenBit(),!d.hardware()||!hevc},{"AV1",false,true}};
            segments(c,m,1,rx,cy,o,3);
            break;
        }
        case StreamRow::resolution:
            head="Resolution";
#ifdef OPENNOW_PS4
            if(d.hardware())localizedSnprintf(help,sizeof(help),"Even sizes up to 1920\xC3\x97" "1080 \xC2\xB7 %s types an exact size",confirmName());
            else localizedSnprintf(help,sizeof(help),"Software: 1920\xC3\x97" "1080 at 30 FPS, 1280\xC3\x97" "720 at 60 \xC2\xB7 %s types an exact size",confirmName());
            sub=help;
#else
            sub=d.hardware()?"Even sizes, 320\xC3\x97" "180 to 3840\xC3\x97" "2160 \xC2\xB7 Cross types an exact size":"Software: up to 1920\xC3\x97" "1080 \xC2\xB7 Cross types an exact size";
#endif
            if(!d.hardware())subColor=yellow;
            if(validateSettings(d)==SettingsError::dimensions){sub=problem;subColor=coral;}
            localizedSnprintf(text,sizeof(text),"%d \xC3\x97 %d",d.width,d.height);
            cycler(c,rx,cy,text,focused);
            break;
        case StreamRow::fps:
            head="Frame rate";
#ifdef OPENNOW_PS4
            if(d.hardware())sub="Any whole number, 30 to 60";
            else {
                // More than 1080p30-sized work: offered while the GPU draws the screen, and on a Pro in
                // NEO mode (its faster CPU draws it there) as a test.
                const bool test=static_cast<long long>(d.width)*d.height*d.fps>1920LL*1080*30;
                localizedSnprintf(help,sizeof(help),"Software: up to %d FPS at %d\xC3\x97%d%s",maxFps(d),d.width,d.height,test?" \xC2\xB7 a test above 1080p30":"");sub=help;
            }
#else
            sub=d.hardware()?"Any whole number, 30 to 120":"Software: 30 to 60";
#endif
            if(!d.hardware())subColor=yellow;
            if(validateSettings(d)==SettingsError::fps){sub=problem;subColor=coral;}
            localizedSnprintf(text,sizeof(text),"%d FPS",d.fps);
            cycler(c,rx,cy,text,focused);
            break;
        case StreamRow::bitrate:
            head="Bitrate limit";
            sub="4 to 100 Mb/s \xC2\xB7 the cloud may send less";
            localizedSnprintf(text,sizeof(text),"%d Mb/s",d.bitrate_kbps/1000);
            cycler(c,rx,cy,text,focused);
            break;
        case StreamRow::hdr: {
            head="HDR";
            sub=!d.tenBit()?"Needs HEVC and hardware decoding":!m.caps.hevcHdr?"HDR isn\xE2\x80\x99t qualified on this PS4":"HEVC Main10 with HDR10";
            if(d.tenBit()&&!m.caps.hevcHdr)subColor=yellow;
            const Option o[]={{"Off",!d.hdr(),d.tenBit()&&!m.caps.hevcSdr},{"On",d.hdr(),!d.tenBit()||!m.caps.hevcHdr}};
            segments(c,m,2,rx,cy,o,2);
            break;
        }
        case StreamRow::reset:
            head="Reset to best available";
            sub="Forgets the saved default. Your NVIDIA login stays.";
            valuePill(c,rx,cy,"Reset",true);
            break;
        case StreamRow::count: break;
        }
        rowText(c,rowsX,y,h,head,sub,subColor,dirty&rowBit(row));
    }
}
void displayPane(Canvas& c, const Model& m) {
    float y=rowsTop;
    const auto info=[&](const char* title,const char* desc,string_view value,float h=84){
        rowFrame(c,m,rowsX,y,rowsW,h,false);
        rowText(c,rowsX,y,h,title,desc,muted,false,face,560);
        infoValue(c,rowsX+rowsW-22,y+h/2,value,face,600);
        y+=h+4;
    };
#ifdef OPENNOW_PS4
    {
        // Who draws the screen in this run (stream/ps4_gpu_presenter.cpp), and the choice for the next start.
        const float h=96;
        rowFrame(c,m,rowsX,y,rowsW,h,m.settingsContent&&m.settingsRow==0);
        const bool gpuNow=std::strncmp(m.screenDrawing?m.screenDrawing:"","GPU",3)==0;
        char line[200];
        localizedSnprintf(line,sizeof(line),"Now: %s%s",m.screenDrawing?m.screenDrawing:"",
                      m.gpuDraw!=gpuNow?(m.arabic?" · يسري التغيير بعد إعادة تشغيل PBOX-NOW":" · your change applies when " PBOX_APP_NAME " starts again"):"");
        rowText(c,rowsX,y,h,"Draw the screen with the GPU",line,muted,false,face,760);
        toggle(c,m,3,rowsX+rowsW-22,y+h/2,m.gpuDraw);
        y+=h+4;
    }
    // No startup test streams on PS4: the output is what VideoOut reported, the decoder is Videodec2.
    info("Video output","Reported by the PS4 at startup \xC2\xB7 " PBOX_APP_NAME " draws 1920\xC3\x97" "1080 SDR",outputLabel(m));
    info("Hardware video","PS4 video decoder \xC2\xB7 Settings > Streaming > Decoding",
         m.caps.hevcSdr?"H.264 \xC2\xB7 HEVC up to 1080p60":m.caps.h264Hardware?"H.264 up to 1080p60":"Software decoding only");
#else
    info("Video output","VideoOut mode chosen at startup",outputLabel(m));
    char codecs[96]{};
    for(const auto& [on,text]:{std::pair{m.caps.hevcHdr,"HEVC Main10 HDR"},std::pair{m.caps.hevcSdr,"HEVC Main10"},std::pair{m.caps.h264Hardware,"H.264"}})
        if(on)localizedSnprintf(codecs+std::strlen(codecs),sizeof(codecs)-std::strlen(codecs),"%s%s",*codecs?" \xC2\xB7 ":"",text);
    info("Hardware video","Modes that passed the startup test streams",*codecs?codecs:"Software decoding only");
#endif
    info("Audio channels","Surround is turned off for now","Stereo");
    const auto& a=m.audio;
    const float h=150;
    rowFrame(c,m,rowsX,y,rowsW,h,false);
    const float ix=rowsX+22;
    label(c,Face::black,21,ix,y+30,"Last session audio",face);
    if(!a.requested) {
        wrappedText(c,Face::semibold,16,ix,y+52,24,"No stream yet since " PBOX_APP_NAME " started. After you play, this shows the layout requested and the layout negotiated for that session.",900,2,muted);
        return;
    }
    const auto layout=[](unsigned channels){return channels==8?"7.1":channels==6?"5.1":"Stereo";};
    char line[96],why[128];
    localizedSnprintf(line,sizeof(line),"%s \xC2\xB7 %u channels",layout(a.requested),a.requested);
    eyebrow(c,ix,y+66,"Requested",muted,13);
    const float rw=label(c,Face::black,19,ix,y+94,line,face);
    const float nx=ix+std::max(rw+60,300.0f);
    eyebrow(c,nx,y+66,"Negotiated",muted,13);
    if(a.negotiated)localizedSnprintf(line,sizeof(line),"%s \xC2\xB7 Opus %u channels",layout(a.negotiated),a.negotiated);
    else localizedSnprintf(line,sizeof(line),"Not negotiated");
    label(c,Face::black,19,nx,y+94,line,a.negotiated&&a.negotiated>=a.requested?face:yellow);
    if(a.fallback)localizedSnprintf(why,sizeof(why),"The cloud described surround but sent stereo, so " PBOX_APP_NAME " fell back to stereo.");
    else if(!a.negotiated)localizedSnprintf(why,sizeof(why),"Audio wasn\xE2\x80\x99t set up in that session.");
    else if(a.negotiated<a.requested)localizedSnprintf(why,sizeof(why),"This session negotiated %s instead of the requested layout.",layout(a.negotiated));
    else localizedSnprintf(why,sizeof(why),"This session negotiated the requested layout.");
    label(c,Face::semibold,16,ix,y+124,why,muted);
}
void cachePane(Canvas& c, const Model& m) {
    const auto& d=m.disk;
    const double megabytes=double(d.bytes)/(1024.0*1024.0);
    const bool known=d.available;
    char big[32],line[160];
    float y=rowsTop;
    const float usageH=120;
    rowFrame(c,m,rowsX,y,rowsW,usageH,false);
    const char* state=d.error?"Cover art storage reported an error on this PS4":d.busy?"Updating\xE2\x80\xA6":!d.enabled?"Saving is off":"oldest removed first when full";
    if(known)localizedSnprintf(line,sizeof(line),"%zu of %u images \xC2\xB7 %s",d.count,art::DiskCache::slots,state);
    else localizedSnprintf(line,sizeof(line),"%s \xC2\xB7 saved covers aren\xE2\x80\x99t counted until saving is on",state);
    rowText(c,rowsX,y,usageH,"Cover art on this PS4",line,d.error?coral:muted,false,face,640);
    if(known)localizedSnprintf(big,sizeof(big),megabytes<10?"%.1f MB":"%.0f MB",megabytes);
    else localizedSnprintf(big,sizeof(big),"Unknown");
    localizedSnprintf(line,sizeof(line),"of %zu MB",art::DiskCache::budgetBytes>>20);
    const float rx=rowsX+rowsW-22;
    const float lw=labelRight(c,Face::bold,16,rx,y+44,line,muted);
    labelRight(c,Face::black,28,rx-lw-10,y+44,big,known?face:muted);
    const float fill=std::min(1.0f,float(double(d.bytes)/double(art::DiskCache::budgetBytes)));
    c.roundRect(rx-320,y+76,320,10,5,face,41);
    const float shownFill=follow(m,motionKey(barAnim,1),known?fill:0,18,0.0005f);
    if(shownFill>0)c.roundRect(rx-320,y+76,std::max(10.0f,320*shownFill),10,5,accent);
    y+=usageH+4;
    const bool toggleFocus=m.settingsContent&&m.settingsRow==0, clearFocus=m.settingsContent&&m.settingsRow==1;
    rowFrame(c,m,rowsX,y,rowsW,84,toggleFocus);
    rowText(c,rowsX,y,84,"Save cover art on this PS4","Off keeps covers in memory only. They download again each launch.");
    toggle(c,m,0,rx,y+42,m.artworkWanted);
    y+=88;
    rowFrame(c,m,rowsX,y,rowsW,84,clearFocus);
    const bool canClear=m.art&&!d.busy&&(!known||d.count>0);
    rowText(c,rowsX,y,84,"Clear cover art cache",canClear?(known?"Removes saved images only. You stay signed in and keep your settings.":"Removes any saved images, even while saving is off. You stay signed in."):
        d.busy?"Busy right now. Try again in a moment.":"Nothing saved to clear.");
    valuePill(c,rx,y+42,"Clear cache",true,canClear);
    y+=88;
#ifdef OPENNOW_PS4
    rowFrame(c,m,rowsX,y,rowsW,84,m.settingsContent&&m.settingsRow==2);
    rowText(c,rowsX,y,84,"Performance log","Writes frame times to /data/pbox-now/ui-perf.log. Leave off unless testing.");
    toggle(c,m,1,rx,y+42,m.perfLog);
    y+=88;
    rowFrame(c,m,rowsX,y,rowsW,84,m.settingsContent&&m.settingsRow==3);
    rowText(c,rowsX,y,84,"Video statistics","Writes /data/pbox-now/live-video.status while streaming, with the GPU\xE2\x80\x99s frame times.");
    toggle(c,m,2,rx,y+42,m.videoStats);
    y+=88;
#endif
    y+=20;
    if(m.settings.cacheSaveError){localizedSnprintf(line,sizeof(line),"Couldn\xE2\x80\x99t save this choice on this PS4 \xC2\xB7 error %d",m.settings.cacheSaveError);dot(c,rowsX+30,y+12,coral);label(c,Face::bold,16,rowsX+46,y+12,line,coral);}
    else {dot(c,rowsX+30,y+12,mint);label(c,Face::bold,16,rowsX+46,y+12,"Saved on this PS4 \xC2\xB7 changes apply right away",muted);}
}
void accountPane(Canvas& c, const Model& m) {
    float y=rowsTop;
    const float cardH=120;
    rowFrame(c,m,rowsX,y,rowsW,cardH,false);
    const float ax=rowsX+22+38, cy=y+cardH/2;
    c.disc(ax,cy,38,violet);c.ring(ax,cy,37,3,face);
    char initial[2]={*m.login.displayName?m.login.displayName[0]:'N',0};
    if(initial[0]>='a'&&initial[0]<='z')initial[0]=static_cast<char>(initial[0]-32);
    labelCenter(c,Face::black,32,ax,cy,initial,faceText);
    const float tx=rowsX+22+76+20;
    const float nw=label(c,Face::black,28,tx,cy-24,*m.login.displayName?m.login.displayName:"NVIDIA account",face);
    const char* tier=m.login.sessionSaved?"LOGIN SAVED":"NOT SAVED";
    const float bw=measureText(Face::mono,13,tier,0.08f)+20;
    c.roundRect(tx+nw+12,cy-36,bw,24,10,m.login.sessionSaved?violet:yellow,41);
    label(c,Face::mono,13,tx+nw+22,cy-24,tier,m.login.sessionSaved?violet:yellow,0.08f);
    char signedLine[96];
    if(*m.login.tier)localizedSnprintf(signedLine,sizeof(signedLine),"GeForce NOW %s \xC2\xB7 signed in on this PS4",m.login.tier);
    else localizedSnprintf(signedLine,sizeof(signedLine),"Signed in to GeForce NOW on this PS4");
    label(c,Face::bold,17,tx,cy+6,signedLine,muted);
    label(c,Face::semibold,14,tx,cy+30,m.login.sessionSaved?"Login saved on this PS4 and restored when " PBOX_APP_NAME " starts.":"Signed in for now \xC2\xB7 the login couldn\xE2\x80\x99t be saved on this PS4.",m.login.sessionSaved?muted:yellow);
    y+=cardH+4;
    y+=12;
    label(c,Face::bold,17,rowsX+22,y+8,tr(m,"Supported by GeForce NOW"),accent);
    const char* stores[]={"Steam","Epic Games","Xbox","Ubisoft Connect","Battle.net","GOG","Gaijin","EA app"};
    float sx=rowsX+22,sy=y+43;
    for(unsigned i=0;i<std::size(stores);++i) {
        const float width=storeChip(c,sx,sy,stores[i],27,4);
        sx+=width+10;
        if(i==3){sx=rowsX+22;sy+=45;}
    }
    const char* connectUrl="https://nvidia.custhelp.com/app/answers/detail/a_id/5399/~/how-do-i-manage-my-connected-accounts-on-geforce-now";
    const float qrX=rowsX+rowsW-230,qrY=rowsTop+130;
    panel(c,qrX,qrY,210,210,24);
    labelCenter(c,Face::bold,14,qrX+105,qrY+21,tr(m,"NVIDIA Connections"),accent);
    static unsigned char temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    if(qrcodegen_encodeText(connectUrl,temp,qr,qrcodegen_Ecc_MEDIUM,1,20,qrcodegen_Mask_AUTO,true)) {
        const int size=qrcodegen_getSize(qr),module=std::max(1,160/size);
        const int origin=static_cast<int>(qrX+105-module*size/2.0f),top=static_cast<int>(qrY+117-module*size/2.0f);
        c.roundRect(qrX+25,qrY+38,160,160,8,face);
        for(int qy=0;qy<size;++qy)for(int qx=0;qx<size;++qx)
            if(qrcodegen_getModule(qr,qx,qy))c.rectangle(static_cast<unsigned>(origin+qx*module),static_cast<unsigned>(top+qy*module),module,module,black);
    }
    wrappedText(c,Face::semibold,16,rowsX+22,y+104,23,tr(m,"Use the QR code to open NVIDIA Connections and link or unlink accounts. PBOX-NOW cannot authorize store accounts directly."),rowsW-285,4,muted);
    y=rowsTop+360;
    rowFrame(c,m,rowsX,y,rowsW,84,m.settingsContent&&m.settingsRow==0);
    rowText(c,rowsX,y,84,tr(m,"Update notifications"),tr(m,"Show a notice when a newer version is available."));
    valuePill(c,rowsX+rowsW-22,y+42,tr(m,m.updateNotifications?"Enabled":"Disabled"),true);
    y+=90;
    rowFrame(c,m,rowsX,y,rowsW,84,m.settingsContent&&m.settingsRow==1);
    rowText(c,rowsX,y,84,"Sign out","Removes the saved login. Signing in again needs a new code.");
    valuePill(c,rowsX+rowsW-22,y+42,"Sign out of NVIDIA",true);
    y+=98;
    label(c,Face::semibold,15,rowsX+22,y,"An update notice appears after sign-in.",muted);
}
void supportPane(Canvas& c, const Model& m) {
    const float x=rowsX,y=rowsTop+12,w=rowsW,h=520;
    panel(c,x,y,w,h,34);
    const float textX=x+42,qrX=x+w-322,qrY=y+62;
    eyebrow(c,textX,y+62,tr(m,"PBOX-NOW Telegram channel"),accent,15,760);
    label(c,Face::black,32,textX,y+116,tr(m,"Support, updates and news"),face,-0.01f);
    wrappedText(c,Face::semibold,22,textX,y+164,32,tr(m,"For any issue, updates and news are posted there first."),w-430,4,muted);
    eyebrow(c,textX,y+312,tr(m,"Telegram channel"),muted,14);
    fitted(c,Face::mono,24,textX,y+354,"https://t.me/pboxps4",w-430,accent,0.04f);

    panel(c,qrX,qrY,280,332,26);
    labelCenter(c,Face::bold,16,qrX+140,qrY+25,tr(m,"Scan to open Telegram"),accent);
    static unsigned char temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    static bool attempted=false,valid=false;
    if(!attempted) {
        valid=qrcodegen_encodeText("https://t.me/pboxps4",temp,qr,qrcodegen_Ecc_MEDIUM,1,20,qrcodegen_Mask_AUTO,true);
        attempted=true;
    }
    if(valid) {
        const int size=qrcodegen_getSize(qr),module=std::max(3,188/size);
        const float origin=qrX+140-module*size/2.0f,top=qrY+144-module*size/2.0f;
        c.roundRect(qrX+36,qrY+48,208,192,10,face);
        for(int qy=0;qy<size;++qy)for(int qx=0;qx<size;++qx)
            if(qrcodegen_getModule(qr,qx,qy))c.rectangle(static_cast<unsigned>(origin+qx*module),static_cast<unsigned>(top+qy*module),module,module,black);
    } else {
        wrappedText(c,Face::semibold,16,qrX+24,qrY+140,23,tr(m,"Could not generate the Telegram QR code."),232,3,coral);
    }
    labelCenter(c,Face::mono,17,qrX+140,qrY+278,"t.me/pboxps4",face);
}
void languagePane(Canvas& c, const Model& m) {
    const float y=rowsTop; const float rx=rowsX+rowsW-22;
    rowFrame(c,m,rowsX,y,rowsW,96,m.settingsContent&&m.settingsRow==0);
    rowText(c,rowsX,y,96,tr(m,"Language"),m.arabic?"العربية":"English",muted,false,face,620);
    const Option options[]={{"English",!m.arabic,false},{m.arabic?"العربية":"Arabic",m.arabic,false}};
    segments(c,m,18,rx,y+48,options,2);
    rowFrame(c,m,rowsX,y+100,rowsW,84,false);
    rowText(c,rowsX,y+100,84,m.arabic?"تغيير فوري":"Changes apply immediately",m.arabic?"يتم حفظ اللغة تلقائيًا في /data/pbox-now/":"The choice is saved automatically in /data/pbox-now/",muted);
}
void networkPane(Canvas& c, const Model& m) {
    static const NetworkView empty;
    const auto& n=m.network?*m.network:empty;
    float y=rowsTop;
    rowFrame(c,m,rowsX,y,rowsW,90,m.settingsContent&&m.settingsRow==0);
    rowText(c,rowsX,y,90,"Server region","Left / right to choose. Saved for the next session.");
    valuePill(c,rowsX+rowsW-22,y+45,*n.preferred?n.preferred:"Automatic (NVIDIA)",false);
    y+=94;
    rowFrame(c,m,rowsX,y,rowsW,84,m.settingsContent&&m.settingsRow==1);
    rowText(c,rowsX,y,84,"Refresh regions","Reload the regions currently offered by NVIDIA.");
    valuePill(c,rowsX+rowsW-22,y+42,"Refresh",false,!n.saving);
    y+=96;
    eyebrow(c,rowsX+22,y+16,"Regional endpoint",muted,13);
    fitted(c,Face::mono,18,rowsX+22,y+47,*n.endpoint?n.endpoint:"Not connected",rowsW-44,face);
    y+=86;
    eyebrow(c,rowsX+22,y+16,"Last allocated streaming server",muted,13);
    fitted(c,Face::mono,18,rowsX+22,y+47,*n.server?n.server:"Not allocated yet",rowsW-44,face);
    y+=86;
    wrappedText(c,Face::semibold,17,rowsX+22,y,26,"Automatic uses NVIDIA's routing. A resumed session keeps its existing server. The allocated server can differ from the regional endpoint; no latency measurement is available here.",rowsW-44,3,muted);
    y+=98;
    if(n.saving)label(c,Face::semibold,17,rowsX+22,y,"Saving region...",muted);
    else if(n.saveError)label(c,Face::semibold,17,rowsX+22,y,"Could not save the region. The previous preference is still in use.",coral);
    else if(*n.error)wrappedText(c,Face::semibold,17,rowsX+22,y,26,n.error,rowsW-44,3,coral);
    else if(!n.count)label(c,Face::semibold,17,rowsX+22,y,"No manual regions available. Try Refresh.",yellow);
}

void paneIcon(Canvas& c, SettingsPane pane, float x, float cy) {
    constexpr float s=32;
    const float cx=x+s/2;
    const Color tone=pane==SettingsPane::stream?accent:pane==SettingsPane::display?yellow:pane==SettingsPane::controller?accent:
                     pane==SettingsPane::cache?coral:pane==SettingsPane::account?violet:pane==SettingsPane::support?accent:face;
    c.roundRect(x,cy-s/2,s,s,9,tone);
    switch(pane) {
    case SettingsPane::stream: {const float p[]={cx-4,cy-7,cx+7,cy,cx-4,cy+7};c.polygon(p,3,faceText);break;}
    case SettingsPane::display: c.roundRect(cx-9,cy-8,18,12,3,faceText);c.roundRect(cx-5,cy+6,10,2.5f,1,faceText);break;
    case SettingsPane::controller:
        c.roundRect(cx-11,cy-6,22,12,6,faceText);
        c.roundRect(cx-7.5f,cy-1,6,2,1,tone);c.roundRect(cx-5.5f,cy-3,2,6,1,tone);
        c.disc(cx+5,cy-1.5f,1.6f,tone);c.disc(cx+7.5f,cy+1.5f,1.6f,tone);
        break;
    case SettingsPane::cache: {
        c.roundRectStroke(cx-9,cy-8,18,16,3,2,faceText);
        const float p[]={cx-6,cy+5,cx-1,cy-1,cx+3,cy+5};c.polygon(p,3,faceText);
        c.disc(cx+4,cy-3,2,faceText);
        break;
    }
    case SettingsPane::account: c.disc(cx,cy-3.5f,4,faceText);c.roundRect(cx-7,cy+2,14,7,3.5f,faceText);break;
    case SettingsPane::network: c.ring(cx,cy,10,2,faceText);c.line(cx-10,cy,cx+10,cy,2,faceText);c.line(cx,cy-10,cx,cy+10,2,faceText);break;
    case SettingsPane::language: labelCenter(c,Face::black,18,cx,cy,"A",faceText);break;
    case SettingsPane::support:
        c.roundRect(cx-9,cy-8,18,14,5,faceText);
        c.line(cx-4,cy+6,cx-8,cy+10,2.5f,faceText);
        c.disc(cx-4,cy-1,1.5f,tone);c.disc(cx,cy-1,1.5f,tone);c.disc(cx+4,cy-1,1.5f,tone);
        break;
    }
}
const char* paneName(SettingsPane pane) {
    // SettingsPane retains its legacy About slot; it is deliberately not shown.
    switch(pane) {
    case SettingsPane::stream: return "Streaming";
    case SettingsPane::display: return "Display & audio";
    case SettingsPane::controller: return "Input & controllers";
    case SettingsPane::cache: return "Cover art & cache";
    case SettingsPane::account: return "Account";
    case SettingsPane::about: return "";
    case SettingsPane::network: return "Network";
    case SettingsPane::language: return "Language";
    case SettingsPane::support: return "Technical support";
    }
    return "";
}
bool settingsDialog(const Model& m) {return m.edit.open()||m.confirmClear||m.confirmFixed||m.confirmSignOut;}
void settingsSidebar(Canvas& c, const Model& m) {
    panel(c,96,124,360,792,40);
    const float activeY=follow(m,motionKey(paneAnim,1),navTop+static_cast<float>(m.pane)*navStep,36);
    c.roundRect(119,activeY-25,314,50,25,face);
    if(!m.settingsContent&&!settingsDialog(m))focusFrame(c,119,activeY-25,314,50,25);
    for(unsigned i=0;i<settingsPanes;++i) {
        const auto pane=static_cast<SettingsPane>(i);
        const char* name=paneName(pane);
        if(!*name)continue;
        const float cy=navTop+i*navStep;
        paneIcon(c,pane,135,cy);
        fitted(c,Face::black,19,181,cy,tr(m,name),236,mix(face,faceText,std::clamp(1-std::abs(activeY-cy)/54,0.0f,1.0f)));
    }
}

void slider(Canvas& c, const Model& m, unsigned id, float rightX, float cy, int value, const ControllerRange& range, bool focused) {
    char text[16];localizedSnprintf(text,sizeof(text),"%d%%",value);
    const float tw=280, tx=rightX-120-tw;
    const float t=std::clamp(static_cast<float>(value-range.min)/static_cast<float>(range.max-range.min),0.0f,1.0f);
    const float kx=tx+tw*follow(m,motionKey(sliderAnim,id),t,34,0.0005f);
    c.roundRect(tx,cy-4,tw,8,4,face,41);
    if(kx>tx)c.roundRect(tx,cy-4,std::max(8.0f,kx-tx),8,4,accent);
    if(focused)c.disc(kx,cy,20,accent,90);
    c.disc(kx,cy,14,face);
    label(c,Face::black,20,rightX-88,cy,text,face);
}
void controllerPane(Canvas& c, const Model& m) {
    StreamSettings draft=m.draft, saved=m.defaults;
    constexpr const char* titles[]={"Left stick dead zone","Right stick dead zone","Vibration intensity","Mouse sensitivity"};
    constexpr const char* descriptions[]={"Ignore small movements from stick drift. Default: 5%.","Ignore small movements from stick drift. Default: 5%.",
        "How strongly game rumble plays on the controller. 0% turns it off. Default: 100%.","Pointer speed when the controller moves the mouse. Default: 100%."};
    float y=rowsTop;
    const float h=84, rx=rowsX+rowsW-22;
    for(unsigned i=0;i<4;++i,y+=h+4) {
        const auto row=static_cast<ControllerRow>(i);
        const int value=*controllerValue(draft,row);
        rowFrame(c,m,rowsX,y,rowsW,h,m.settingsContent&&m.settingsRow==i);
        rowText(c,rowsX,y,h,titles[i],descriptions[i],muted,value!=*controllerValue(saved,row),face,760);
        slider(c,m,i,rx,y+h/2,value,controllerRanges[i],m.settingsContent&&m.settingsRow==i);
    }
    const unsigned row=static_cast<unsigned>(ControllerRow::persistGameSettings);
    rowFrame(c,m,rowsX,y,rowsW,h,m.settingsContent&&m.settingsRow==row);
    rowText(c,rowsX,y,h,"Persistent in-game settings","Keep in-game graphics settings between sessions. Only affects games that support it; applies to new sessions.",
        muted,draft.persist_game_settings!=saved.persist_game_settings,face,1000);
    toggle(c,m,1,rx,y+h/2,draft.persist_game_settings);
#ifdef OPENNOW_PS4
    y+=h+4;
    const unsigned shortcutRow=static_cast<unsigned>(ControllerRow::count);
    const bool focused=m.settingsContent&&m.settingsRow==shortcutRow;
    rowFrame(c,m,rowsX,y,rowsW,h,focused);
    const char* help=m.shortcutRecording==1?"Release every button\xE2\x80\xA6":m.shortcutRecording==2?"Now hold the new buttons together, then let go of all of them.":
        *m.shortcutNote?m.shortcutNote:circleConfirm?"Hold together in a game to end it. CIRCLE records new buttons, TRIANGLE resets.":
        "Hold together in a game to end it. CROSS records new buttons, TRIANGLE resets.";
    rowText(c,rowsX,y,h,"End session shortcut",help,m.shortcutRecording?coral:muted,false,face,760);
    constexpr std::pair<unsigned,const char*> names[]={{0x0400,"L1"},{0x0100,"L2"},{0x0002,"L3"},{0x0800,"R1"},{0x0200,"R2"},{0x0004,"R3"},
        {0x4000,"Cross"},{0x2000,"Circle"},{0x8000,"Square"},{0x1000,"Triangle"},{0x0010,"Up"},{0x0040,"Down"},{0x0080,"Left"},{0x0020,"Right"},
        {0x0008,"Options"},{0x100000,"Touchpad"}};
    char combo[160]{};std::size_t at=0;
    for(const auto& [bit,name]:names)if(m.endShortcut&bit)at+=localizedSnprintf(combo+at,sizeof(combo)-at,"%s%s",at?" + ":"",name);
    if(m.shortcutRecording)localizedSnprintf(combo,sizeof(combo),"Recording\xE2\x80\xA6");
    valuePill(c,rx,y+h/2,*combo?combo:"Not set",false,true);
#endif
}

enum class Sheet : std::uint32_t { signOut=1, clear, fixed, editor, tile, search };
void sheetBackdrop(Canvas& c, const Model& m, Sheet kind, bool left) {
    const float p=reveal(m,motionKey(sheetAnim,static_cast<std::uint32_t>(kind)),26);
    layer(c,1,0,0);
    c.roundRect(0,0,1920,1080,0,black,static_cast<unsigned>(166*p+0.5f));
    layer(c,p,left?-48*(1-p):0,left?0:24*(1-p));
}
void sheet(Canvas& c, float x, float y, float w, float h, float radius) {
    c.roundRect(x,y,w,h,radius,sheetFill);
    c.roundRectStroke(x,y,w,h,radius,1,face,seamAlpha);
}
float confirmSheet(Canvas& c, const Model& m, Sheet kind, Color tone, const char* tag, const char* title, const char* body) {
    sheetBackdrop(c,m,kind,true);
    sheet(c,48,48,620,984,40);
    c.disc(113,113,32,tone);
    c.roundRect(110,96,6,22,3,faceText);c.disc(113,128,3.5f,faceText);
    eyebrow(c,81,178,tag,tone,15,553);
    const unsigned lines=wrappedText(c,Face::black,40,81,196,48,title,553,3,face);
    const float y=196+lines*48.0f+20;
    return y+wrappedText(c,Face::semibold,20,81,y,30,body,553,5,muted)*30.0f;
}
void sheetActions(Canvas& c, const Model& m, const Button& confirm, const Button& cancel) {
    actionButton(c,confirm,81,784,80,553,22,34);
    focusRing(c,m,1,81,784,553,80,26);
    actionButton(c,cancel,81,876,72,553,20,30);
    const Hint h[]={{Glyph::cross,confirm.text},{Glyph::circle,cancel.text}};
    hintRow(c,h,2,81,984);
}
void signOutConfirm(Canvas& c, const Model& m) {
    confirmSheet(c,m,Sheet::signOut,coral,"Sign out","Sign out of NVIDIA on this PS4?",
        "The saved login is deleted from this PS4. Signing out doesn\xE2\x80\x99t remove games from your GeForce NOW library or change purchases on Steam, Epic or other stores.");
    sheetActions(c,m,{Glyph::cross,"Sign out",true},{Glyph::circle,"Cancel"});
}
void clearConfirm(Canvas& c, const Model& m) {
    char head[64],removed[48];
    const bool known=m.disk.available;
    const double megabytes=double(m.disk.bytes)/(1024.0*1024.0);
    if(known)localizedSnprintf(head,sizeof(head),megabytes<10?"Clear %.1f MB of cover art?":"Clear %.0f MB of cover art?",megabytes);
    else localizedSnprintf(head,sizeof(head),"Clear saved cover art?");
    float y=confirmSheet(c,m,Sheet::clear,coral,"Cover art cache",head,"Covers download again the next time you open Library or Store.")+36;
    rule(c,81,y,553);y+=34;
    eyebrow(c,81,y,"Removed",coral,13);
    eyebrow(c,360,y,"Kept",mint,13);
    y+=34;
    if(known)localizedSnprintf(removed,sizeof(removed),"%zu saved cover image%s",m.disk.count,m.disk.count==1?"":"s");
    else localizedSnprintf(removed,sizeof(removed),"All saved cover images");
    wrappedText(c,Face::bold,18,81,y-13,26,removed,250,2,face);
    for(const char* kept:{"NVIDIA sign-in","Stream settings","Your Library list"}){label(c,Face::bold,18,360,y,kept,face);y+=32;}
    sheetActions(c,m,{Glyph::cross,"Clear cache",true},{Glyph::circle,"Keep"});
}
void fixedConfirm(Canvas& c, const Model& m) {
    float y=confirmSheet(c,m,Sheet::fixed,yellow,"Hardware H.264","Use fixed-resolution streaming with hardware decoding?",
        "Hardware H.264 can\xE2\x80\x99t follow resolution changes during a stream yet, so the cloud must keep one fixed resolution. This only changes the draft; it still needs Save.")+36;
    rule(c,81,y,553);y+=36;
    const auto change=[&](const char* key,const char* from,const char* to) {
        label(c,Face::bold,17,81,y,key,muted);
        y+=30;
        const float fw=label(c,Face::mono,17,81,y,from,muted);
        const float ax=81+fw+14;
        c.line(ax,y,ax+18,y,2.4f,muted);c.line(ax+12,y-6,ax+18,y,2.4f,muted);c.line(ax+12,y+6,ax+18,y,2.4f,muted);
        label(c,Face::mono,17,ax+32,y,to,face);
        y+=42;
    };
    change("Decoding",m.draft.hardware()?(m.draft.tenBit()?"Hardware HEVC":"Hardware H.264"):"Software","Hardware H.264");
    change("Resolution policy","Adaptive","Fixed");
    sheetActions(c,m,{Glyph::cross,"Use fixed resolution",true},{Glyph::circle,"Keep current draft"});
}
void numberEditor(Canvas& c, const Model& m) {
    const auto& e=m.edit;
    const StreamSettings candidate=applyEdit(e,m.draft);
    const auto error=validateSettings(candidate);
    sheetBackdrop(c,m,Sheet::editor,false);
    const float x=440, y=168, w=1040, h=716;
    sheet(c,x,y,w,h,40);
    const bool resolution=e.row==StreamRow::resolution;
    eyebrow(c,x+48,y+52,"Streaming \xC2\xB7 exact value",accent,14);
    label(c,Face::black,36,x+48,y+96,resolution?"Custom resolution":e.row==StreamRow::fps?"Frame rate":"Bitrate limit",face,-0.01f);
    char was[48];
    if(resolution)localizedSnprintf(was,sizeof(was),"was %d \xC3\x97 %d",m.draft.width,m.draft.height);
    else if(e.row==StreamRow::fps)localizedSnprintf(was,sizeof(was),"was %d FPS",m.draft.fps);
    else localizedSnprintf(was,sizeof(was),"was %d Mb/s",m.draft.bitrate_kbps/1000);
    labelRight(c,Face::mono,16,x+w-48,y+96,was,muted);
    const auto bad=[&](unsigned from) {
        if(!resolution)return error!=SettingsError::none;
        const int v=editNumber(e,from,4);
        return from==0?(v<320||v>maxWidth(candidate)||(v&1)):(v<180||v>maxHeight(candidate)||(v&1));
    };
    const float cellsY=y+200;
    const auto group=[&](float gx,const char* name,unsigned from,unsigned count) {
        const bool wrong=bad(from);
        eyebrow(c,gx,y+160,name,wrong?coral:muted,13);
        const float gw=count*92.0f-8;
        if(wrong)c.roundRectStroke(gx-8,cellsY-8,gw+16,132,26,1.5f,coral,153);
        for(unsigned i=0;i<count;++i) {
            const unsigned index=from+i;
            const float cx=gx+i*92.0f;
            const bool active=index==e.cursor;
            if(active) {
                c.roundRect(cx,cellsY,84,116,20,face,26);
                focusRing(c,m,1,cx,cellsY,84,116,20);
                c.line(cx+32,cellsY-14,cx+42,cellsY-24,3,accent);c.line(cx+42,cellsY-24,cx+52,cellsY-14,3,accent);
                c.line(cx+32,cellsY+130,cx+42,cellsY+140,3,accent);c.line(cx+42,cellsY+140,cx+52,cellsY+130,3,accent);
            } else {
                c.roundRect(cx,cellsY,84,116,20,face,18);
                c.roundRectStroke(cx,cellsY,84,116,20,1,face,seamAlpha);
            }
            const char digit[2]{e.digits[index],0};
            labelCenter(c,Face::black,64,cx+42,cellsY+58,digit,face);
        }
        return gw;
    };
    float gx=x+48;
    if(resolution) {
        gx+=group(gx,"Width",0,4)+28;
        label(c,Face::black,48,gx,cellsY+58,"\xC3\x97",muted);
        group(gx+56,"Height",4,4);
    } else group(gx,e.row==StreamRow::fps?"Frames per second":"Megabits per second",0,3);
#ifdef OPENNOW_PS4
    // Done takes only what this PS4 plays (main.cpp editField), so a PS4 limit is a problem to fix.
    const char* problem=settingsProblem(candidate,m.editAvailable);
#else
    const char* problem=settingsProblem(candidate,true);
#endif
    const float sy=y+392;
    if(problem){dot(c,x+56,sy,coral);label(c,Face::black,20,x+72,sy,problem,coral);}
    else if(!m.editAvailable){dot(c,x+56,sy,yellow);label(c,Face::black,20,x+72,sy,"Not qualified for this PS4 and output \xC2\xB7 Save stays off",yellow);}
    else {dot(c,x+56,sy,mint);label(c,Face::black,20,x+72,sy,"Valid",mint);}
#ifdef OPENNOW_PS4
    char range[96];
    if(resolution)localizedSnprintf(range,sizeof(range),"%s",candidate.hardware()?"Width 320 to 1920, height 180 to 1080, both even.":
        "Even sizes. Software: 1920\xC3\x97" "1080 at 30 FPS, 1280\xC3\x97" "720 at 60 FPS.");
    else if(e.row==StreamRow::fps&&candidate.hardware())localizedSnprintf(range,sizeof(range),"Any whole number from 30 to 60.");
    else if(e.row==StreamRow::fps)localizedSnprintf(range,sizeof(range),"Software decoding: 30 to %d at %d\xC3\x97%d.",maxFps(candidate),candidate.width,candidate.height);
    else localizedSnprintf(range,sizeof(range),"Any whole number from 4 to 100.");
#else
    const char* range=resolution?(candidate.hardware()?"Width 320 to 3840, height 180 to 2160, both even.":"Software decoding: width 320 to 1920, height 180 to 1080, both even."):
        e.row==StreamRow::fps?(candidate.hardware()?"Any whole number from 30 to 120.":"Software decoding: 30 to 60."):"Any whole number from 4 to 100.";
#endif
    label(c,Face::semibold,17,x+72,sy+32,range,muted);
    rule(c,x+48,y+472,w-96);
    eyebrow(c,x+48,y+510,resolution?"Common sizes":"Common values",muted,13);
    float cx=x+48;
    char chip[32];
    const auto drawChip=[&](const char* t) {
        const float cw=measureText(Face::mono,16,t)+36;
        if(cx+cw>x+w-48)return;
        c.roundRect(cx,y+536,cw,44,22,face,18);
        c.roundRectStroke(cx,y+536,cw,44,22,1,face,seamAlpha);
        label(c,Face::mono,16,cx+18,y+558,t,face);
        cx+=cw+10;
    };
    if(resolution){for(const auto& size:commonSizes)if(sizeFits(candidate,size.width,size.height)){localizedSnprintf(chip,sizeof(chip),"%d \xC3\x97 %d",size.width,size.height);drawChip(chip);}}
    else if(e.row==StreamRow::fps){for(int v:commonFps)if(v<=maxFps(candidate)){localizedSnprintf(chip,sizeof(chip),"%d",v);drawChip(chip);}}
    else for(int v:commonBitrates){localizedSnprintf(chip,sizeof(chip),"%d Mb/s",v);drawChip(chip);}
    const Hint l[]={{Glyph::dpad,"Pick digit / change"},{Glyph::l1,resolution?"Common sizes":"Common values",Glyph::r1,nullptr,face,"/"}};
    const Hint r[]={{Glyph::circle,"Cancel"},{Glyph::cross,problem?"Done (fix first)":"Done",Glyph::none,nullptr,problem?muted:face}};
    hintRow(c,l,2,x+48,y+h-50);
    hintRow(c,r,2,x+w-48-hintRowWidth(r,2),y+h-50);
}

void homeTileSheet(Canvas& c, const Model& m) {
    const auto& t=m.tile;
    const bool working=t.stage==HomeTile::Stage::working;
    const Color tone=working?accent:t.ok?mint:coral;
    sheetBackdrop(c,m,Sheet::tile,true);
    sheet(c,48,48,620,984,40);
    c.disc(113,113,32,tone);
    if(working){c.roundRectStroke(99,99,28,28,7,3,faceText);c.roundRect(107,107,12,12,3,faceText);}
    else if(t.ok){c.line(100,114,109,123,4.5f,faceText);c.line(109,123,127,103,4.5f,faceText);}
    else {c.roundRect(110,96,6,22,3,faceText);c.disc(113,128,3.5f,faceText);}
    eyebrow(c,81,178,working?"Add to Home Screen":t.ok?"Tile ready":"Tile not created",tone,15,553);
    const unsigned lines=wrappedText(c,Face::black,40,81,196,48,t.game.title,553,3,face);
    float y=196+lines*48.0f+6;
    label(c,Face::bold,18,81,y+12,storeName(t.game.store),muted);
    y+=56;
    if(working) {
        label(c,Face::black,20,81,y,t.cancelling?"Cancelling\xE2\x80\xA6":t.step,face);
        char percent[8];localizedSnprintf(percent,sizeof(percent),"%u%%",std::min(t.percent,100U));
        labelRight(c,Face::mono,16,634,y,percent,muted);
        y+=28;
        c.roundRect(81,y,553,8,4,face,41);
        c.roundRect(81,y,std::max(8.0f,553.0f*follow(m,motionKey(barAnim,2),static_cast<float>(std::min(t.percent,100U))/100.0f,10,0.0005f)),8,4,accent);
        y+=42;
        wrappedText(c,Face::semibold,18,81,y,27,PBOX_APP_NAME " downloads the cover and hero art and writes a launcher tile to this PS4. Keep " PBOX_APP_NAME " open until it finishes.",553,4,muted);
        actionButton(c,{Glyph::circle,t.cancelling?"Cancelling\xE2\x80\xA6":"Cancel"},81,876,72,553,20,30,!t.cancelling);
        if(!t.cancelling)focusRing(c,m,1,81,876,553,72,26);
        if(!t.cancelling){const Hint h[]={{Glyph::circle,"Cancel"}};hintRow(c,h,1,81,984);}
        return;
    }
    y+=wrappedText(c,Face::semibold,20,81,y,30,t.message,553,4,t.ok?face:coral)*30.0f+24;
    if(t.ok&&*t.titleId) {
        rule(c,81,y,553);y+=32;
        eyebrow(c,81,y,"Title ID",muted,13);
        labelRight(c,Face::mono,18,634,y,t.titleId,face,0.06f);
        y+=36;
    } else if(!t.ok&&t.error) {
        char code[32];localizedSnprintf(code,sizeof(code),"Error %d",t.error);
        rule(c,81,y,553);y+=32;
        eyebrow(c,81,y,"Details",muted,13);
        labelRight(c,Face::mono,18,634,y,code,face);
        y+=36;
    }
    if(t.ok) {
        y+=12;
        c.roundRect(81,y,553,96,22,mint,26);
        c.roundRectStroke(81,y,553,96,22,1,mint,110);
        eyebrow(c,105,y+28,"Next step",mint,13);
        wrappedText(c,Face::black,18,105,y+44,26,"Rescan homebrew in ShadowMountPlus to show the tile",505,2,face);
    }
    actionButton(c,{Glyph::cross,"Done",true},81,876,72,553,20,30);
    focusRing(c,m,1,81,876,553,72,26);
    const Hint h[]={{Glyph::cross,"Done"},{Glyph::circle,"Close"}};
    hintRow(c,h,2,81,984);
}

void settings(Canvas& c, const Model& m) {
    screenBase(c,shell);
    const Layer page=pageLayer(c,m);
    settingsSidebar(c,m);
    panel(c,480,124,1344,792,40);
    const float pane=reveal(m,motionKey(paneAnim,2,static_cast<std::uint32_t>(m.pane)),30);
    layer(c,page.opacity*(0.4f+0.6f*pane),page.dx,page.dy+14*(1-pane));
    if(m.pane==SettingsPane::stream||m.pane==SettingsPane::controller)draftCard(c,m);
    label(c,Face::black,34,537,175,tr(m,paneName(m.pane)),face,-0.01f);
    switch(m.pane) {
    case SettingsPane::stream: streamPane(c,m);break;
    case SettingsPane::display: displayPane(c,m);break;
    case SettingsPane::controller: controllerPane(c,m);break;
    case SettingsPane::cache: cachePane(c,m);break;
    case SettingsPane::account: accountPane(c,m);break;
    case SettingsPane::network: networkPane(c,m);break;
    case SettingsPane::language: languagePane(c,m);break;
    case SettingsPane::support: supportPane(c,m);break;
    }
    const bool dialog=settingsDialog(m);
    const unsigned rows=settingsRows(m.pane);
    Hint left[2]{},right[2]{};
    unsigned l=0,r=0;
    if(!m.settingsContent) {
        left[l++]={Glyph::circle,"Close app"};
        if(rows)right[r++]={Glyph::cross,"Select"};
    } else if(m.pane==SettingsPane::stream||m.pane==SettingsPane::controller) {
        const bool canSave=changedRows(m.draft,m.defaults)&&!settingsProblem(m.draft,m.draftAvailable);
        left[l++]={Glyph::circle,"Sections"};
#ifdef OPENNOW_PS4
        (void)canSave;   // changes apply as they are made
#else
        left[l++]={Glyph::square,"Revert"};
        right[r++]={Glyph::options,"Save",Glyph::none,nullptr,canSave?mint:muted};
#endif
        if(m.pane==SettingsPane::controller)
            right[r++]=m.settingsRow<static_cast<unsigned>(ControllerRow::persistGameSettings)?Hint{Glyph::dpad,"Adjust"}:
                m.settingsRow==static_cast<unsigned>(ControllerRow::count)?Hint{Glyph::cross,"Record"}:Hint{Glyph::cross,"Toggle"};
        else {
            const auto row=static_cast<StreamRow>(m.settingsRow);
            if(row==StreamRow::resolution||row==StreamRow::fps||row==StreamRow::bitrate||row==StreamRow::reset)
                right[r++]={Glyph::cross,row==StreamRow::reset?"Reset":"Edit"};
        }
    } else if(m.pane==SettingsPane::network) {
        left[l++]={Glyph::circle,"Sections"};
        right[r++]=m.settingsRow==0?Hint{Glyph::dpad,"Region"}:Hint{Glyph::cross,"Refresh"};
    } else {
        left[l++]={Glyph::circle,"Sections"};
        right[r++]={Glyph::cross,"Select"};
    }
    chrome(c,m,"Settings",true,left,l,right,r,!dialog);
    if(m.edit.open())numberEditor(c,m);
    else if(m.confirmClear)clearConfirm(c,m);
    else if(m.confirmFixed)fixedConfirm(c,m);
    else if(m.confirmSignOut)signOutConfirm(c,m);
}

void signIn(Canvas& c, const Model& m) {
    const auto& v=m.login;
    const bool waiting=v.state==State::waiting, requesting=v.state==State::requesting;
    const bool failed=v.state==State::failed||v.state==State::denied||v.state==State::expired;
    screenBase(c,shell);
    pageLayer(c,m);
    const char* tag=waiting?"Sign in with NVIDIA":!failed?"Sign in":v.state==State::expired?"Code expired":v.state==State::denied?"Sign-in declined":"Sign-in problem";
    eyebrow(c,120,217,tag,failed?coral:accent,16);
    const char* head=waiting?"Scan the code with your phone":requesting?"Contacting NVIDIA\xE2\x80\xA6":failed?"Sign-in didn\xE2\x80\x99t finish":"Bring your games to the big screen.";
    const unsigned lines=wrappedText(c,Face::black,56,120,250,78,head,1060,2,face);
    float y=250+lines*78.0f+20;
    char text[640];
    if(waiting) {
        string_view url(v.url);
        if(url.rfind("https://",0)==0)url.remove_prefix(8);
        localizedSnprintf(text,sizeof(text),"Or visit %.*s on any device and enter this code. Your login stays saved on this PS4.",static_cast<int>(url.size()),url.data());
    } else if(requesting||failed||(v.state==State::cancelled&&*v.message))localizedSnprintf(text,sizeof(text),"%s",v.message);
    else localizedSnprintf(text,sizeof(text),PBOX_APP_NAME " connects to your GeForce NOW account without storing your NVIDIA password. Sign in from your phone, then come straight back to the controller.");
#ifdef OPENNOW_PS4
    swapButtonWords(text,sizeof(text));
#endif
    y+=wrappedText(c,Face::semibold,22,120,y,36,text,1040,4,failed?coral:muted)*36.0f;
    if(waiting) {
        string_view code(v.code);
        unsigned cells=0;for(char ch:code)cells+=ch!='-';
        const float cell=cells>10?56:72;
        float x=120;y+=36;
        for(char ch:code) {
            if(ch=='-'){c.roundRect(x+4,y+45,20,5,2.5f,face,90);x+=28+10;continue;}
            c.roundRect(x,y,cell,96,20,face,18);
            c.roundRectStroke(x,y,cell,96,20,1,face,seamAlpha);
            const char letter[2]{ch,0};
            labelCenter(c,Face::mono,48,x+cell/2,y+48,letter,face);
            x+=cell+10;
        }
    } else {
        const Button start{Glyph::cross,failed?"Try again":"Sign in with NVIDIA",true};
        actionButton(c,start,120,668,72,640,22,34,!requesting);
        if(!requesting)focusRing(c,m,0,120,668,640,72,26);
    }
    char status[96];
    Color tone=muted;
    if(waiting){localizedSnprintf(status,sizeof(status),"Waiting for approval \xC2\xB7 code expires in %u:%02u",v.expiresIn/60,v.expiresIn%60);tone=yellow;}
    else if(requesting){localizedSnprintf(status,sizeof(status),"Talking to NVIDIA\xE2\x80\xA6");tone=accent;}
    else localizedSnprintf(status,sizeof(status),"Unofficial client \xC2\xB7 not affiliated with NVIDIA or Sony");
    dot(c,125,859,tone);
    label(c,Face::semibold,18,142,859,status,muted);
    panel(c,1281,275,478,530,40,true);
    c.roundRect(1340,314,360,360,26,waiting?face:shell);
    static unsigned char temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    if(waiting&&qrcodegen_encodeText(v.qrUrl,temp,qr,qrcodegen_Ecc_MEDIUM,1,20,qrcodegen_Mask_AUTO,true)) {
        const int size=qrcodegen_getSize(qr);
        const int module=std::max(2,296/size);
        const int origin=static_cast<int>(1520-module*size/2.0f), top=static_cast<int>(494-module*size/2.0f);
        for(int qy=0;qy<size;++qy)for(int qx=0;qx<size;++qx)
            if(qrcodegen_getModule(qr,qx,qy))c.rectangle(static_cast<unsigned>(origin+qx*module),static_cast<unsigned>(top+qy*module),module,module,black);
    } else {
        // Full 180×180 supplied artwork: square scaling, no crop or rounded mask.
        c.imageScaled(1340,314,360,360,pboxLogoPixels,180,180,0);
    }
    labelCenter(c,Face::black,22,1520,708,waiting?"Scan with your phone":PBOX_APP_CREDIT,waiting?face:accent);
    labelCenter(c,Face::semibold,16,1520,754,waiting?"Opens NVIDIA sign-in with this code filled in":"A QR code appears after sign-in starts",muted);
    const Hint left[]={v.canSignOut?Hint{Glyph::circle,"Sign out"}:closeAppHint};
    const Hint right[]={{Glyph::cross,failed?"Try again":"Sign in"}};
    chrome(c,m,"Welcome",false,left,1,right,waiting||requesting?0:1);
}

void cinematicBackdrop(Canvas& c,const Model& m);

// Shown once right after a profile is picked: a thank-you banner plus a
// link/QR panel for the PBOX-NOW Telegram channel, dismissed with Cross.
void welcomeScreen(Canvas& c,const Model& m) {
    cinematicBackdrop(c,m);
    eyebrow(c,960,168,tr(m,"Support PBOX-NOW"),accent,16);
    labelCenter(c,Face::black,52,960,226,tr(m,"Thanks for using PBOX-NOW!"),face);

    constexpr float px=310,py=318,pw=1300,ph=468;
    panel(c,px,py,pw,ph,36,true);
    constexpr float qrW=340,qrX=px+pw-qrW-40,qrY=py+40,qrH=ph-80;
    constexpr float textX=px+44,textWidth=qrX-40-textX;
    eyebrow(c,textX,py+58,tr(m,"Support the project"),accent,15,textWidth);
    const unsigned enLines=wrappedText(c,Face::semibold,23,textX,py+96,34,
        tr(m,"We're so excited you're here! Join our Telegram family for instant updates, real support, and an awesome community of players just like you!"),
        textWidth,3,muted);
    const float arabicTagY=py+96+static_cast<float>(enLines)*34+30;
    eyebrow(c,textX,arabicTagY,"Arabic",dim,13,textWidth);
    wrappedText(c,Face::semibold,23,textX,arabicTagY+26,34,
        "نحن سعداء جدًا بوجودك معنا! انضم إلى عائلتنا على تيليجرام لتصلك أحدث التحديثات، وتحصل على دعم فوري، وتتعرف على مجتمع رائع من اللاعبين مثلك!",
        textWidth,3,muted);
    eyebrow(c,textX,py+ph-92,tr(m,"Telegram channel"),muted,14);
    fitted(c,Face::mono,26,textX,py+ph-50,"https://t.me/pboxps4",textWidth,accent,0.03f);

    panel(c,qrX,qrY,qrW,qrH,26);
    labelCenter(c,Face::bold,17,qrX+qrW/2,qrY+28,tr(m,"Scan to open Telegram"),accent);
    static unsigned char temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    static bool attempted=false,valid=false;
    if(!attempted){valid=qrcodegen_encodeText("https://t.me/pboxps4",temp,qr,qrcodegen_Ecc_MEDIUM,1,20,qrcodegen_Mask_AUTO,true);attempted=true;}
    constexpr float qrBox=246,qrBoxX=qrX+(qrW-qrBox)/2,qrBoxY=qrY+64;
    if(valid) {
        const int size=qrcodegen_getSize(qr),module=std::max(3,static_cast<int>(qrBox)/size);
        const float origin=qrX+qrW/2-module*size/2.0f,top=qrBoxY+qrBox/2-module*size/2.0f;
        c.roundRect(qrBoxX,qrBoxY,qrBox,qrBox,12,face);
        for(int qy=0;qy<size;++qy)for(int qx=0;qx<size;++qx)
            if(qrcodegen_getModule(qr,qx,qy))c.rectangle(static_cast<unsigned>(origin+qx*module),static_cast<unsigned>(top+qy*module),module,module,black);
    } else wrappedText(c,Face::semibold,16,qrBoxX+18,qrBoxY+100,23,tr(m,"Could not generate the Telegram QR code."),qrBox-36,3,coral);
    labelCenter(c,Face::mono,17,qrX+qrW/2,qrBoxY+qrBox+26,"t.me/pboxps4",face);

    actionButton(c,{Glyph::cross,tr(m,"Continue"),true},790,py+ph+58,72,340,22,34);
    const Hint hints[]={{Glyph::cross,tr(m,"Continue")}};
    hintRow(c,hints,1,960-hintRowWidth(hints,1,18,20,12)/2,py+ph+154,18,20,12);
    chrome(c,m,tr(m,"Thanks for using PBOX-NOW!"),false,nullptr,0,nullptr,0,false);
}
void updateNotice(Canvas& c,const Model& m) {
    screenBase(c,shell);
    eyebrow(c,120,170,tr(m,"PBOX-NOW update"),accent,15);
    label(c,Face::black,52,120,244,tr(m,"Update available"),face);
    char version[80];localizedSnprintf(version,sizeof(version),"%s %s",tr(m,"Version"),m.updateVersion&&*m.updateVersion?m.updateVersion:"?");
    label(c,Face::mono,24,122,294,version,mint,0.04f);
    panel(c,120,338,1085,500,36,true);
    label(c,Face::bold,16,160,383,tr(m,"Release notes"),accent);
    const char* notes=m.updateNotes&&*m.updateNotes?m.updateNotes:tr(m,"See the release page for changes.");
    if(m.arabic&&std::strcmp(notes,"See the release page for changes.")==0)notes=tr(m,"See the release page for changes.");
    wrappedText(c,Face::semibold,19,160,423,29,notes,1005,13,face);
    panel(c,1250,338,550,500,36,true);
    const float qrX=1350,qrY=400,qrBox=350;
    c.roundRect(qrX,qrY,qrBox,qrBox,22,face);
    static unsigned char temp[qrcodegen_BUFFER_LEN_MAX],qr[qrcodegen_BUFFER_LEN_MAX];
    const char* url=m.updateUrl&&*m.updateUrl?m.updateUrl:"https://github.com/noan511ee-dot/PBOX-NOW/releases";
    if(qrcodegen_encodeText(url,temp,qr,qrcodegen_Ecc_MEDIUM,1,20,qrcodegen_Mask_AUTO,true)) {
        const int size=qrcodegen_getSize(qr),module=std::max(2,320/size);
        const int origin=static_cast<int>(qrX+qrBox/2-module*size/2.0f),top=static_cast<int>(qrY+qrBox/2-module*size/2.0f);
        for(int qy=0;qy<size;++qy)for(int qx=0;qx<size;++qx)
            if(qrcodegen_getModule(qr,qx,qy))c.rectangle(static_cast<unsigned>(origin+qx*module),static_cast<unsigned>(top+qy*module),module,module,black);
    } else labelCenter(c,Face::semibold,18,qrX+qrBox/2,qrY+qrBox/2,tr(m,"Could not render QR code"),coral);
    labelCenter(c,Face::semibold,17,1525,784,tr(m,"Scan to open the download page"),muted);
    actionButton(c,{Glyph::cross,"Continue",true},120,876,72,430,22,34);
    const Hint hints[]={{Glyph::cross,tr(m,"Continue")},{Glyph::square,tr(m,"Disable notifications")}};
    hintRow(c,hints,2,120,984,28);
    chrome(c,m,tr(m,"Update available"),false,nullptr,0,nullptr,0,false);
}

void searchScreen(Canvas& c, const Model& m) {
    storeScreen(c,m,false);
    sheetBackdrop(c,m,Sheet::search,false);
    const auto& s=m.search;
    const float x=96, y=300, w=1728, h=616;
    sheet(c,x,y,w,h,40);
    eyebrow(c,x+40,y+44,"Search the GeForce NOW catalog",accent,15);
    char count[32];localizedSnprintf(count,sizeof(count),"%zu / %zu",std::strlen(s.text),sizeof(s.text)-1);
    labelRight(c,Face::mono,15,x+w-40,y+44,count,muted);
    const float fx=x+28, fy=y+72, fw=w-56, fh=84, cy=fy+fh/2;
    c.roundRect(fx,fy,fw,fh,28,face,18);
    c.roundRectStroke(fx,fy,fw,fh,28,1,face,seamAlpha);
    c.ring(fx+42,cy-4,11,3,face);c.line(fx+50,cy+4,fx+58,cy+12,3.4f,face);
    const float room=fw-110-40;
    string_view text(s.text);
    while(!text.empty()&&measureText(Face::black,36,text)>room)text.remove_prefix(1);
    float caret=fx+84;
    if(text.empty())label(c,Face::black,36,fx+84,cy,"Type a game title",muted);
    else caret+=label(c,Face::black,36,fx+84,cy,text,face)+4;
    c.roundRect(caret,cy-22,4,44,2,accent);
    const float x0=x+(w-1228)/2, y0=y+186;
    for(unsigned i=0;i<CatalogSearch::count;++i) {
        const unsigned col=CatalogSearch::column(i), row=CatalogSearch::row(i);
        const float kx=x0+col*124.0f, ky=y0+row*72.0f;
        const bool focused=i==s.selected;
        if(focused){c.roundRect(kx,ky,112,60,22,face);focusRing(c,m,1,kx,ky,112,60,22);}
        else {c.roundRect(kx,ky,112,60,22,face,18);c.roundRectStroke(kx,ky,112,60,22,1,face,seamAlpha);}
        const Color ink=focused?faceText:face;
        if(CatalogSearch::keys[i]==' ') {
            c.line(kx+38,ky+26,kx+38,ky+38,3,ink);c.line(kx+38,ky+38,kx+74,ky+38,3,ink);c.line(kx+74,ky+38,kx+74,ky+26,3,ink);
        } else {
            const char key[2]{CatalogSearch::keys[i],0};
            labelCenter(c,Face::black,30,kx+56,ky+30,key,ink);
        }
    }
    label(c,Face::semibold,17,x+40,y+h-36,"Searches the full NVIDIA catalog by title. Results open in Store.",muted);
    const Hint left[]={{Glyph::circle,"Cancel"},{Glyph::square,"Backspace"},{Glyph::triangle,"Clear"}};
#ifdef OPENNOW_PS4
    const Hint right[]={{Glyph::r1,"PS4 keyboard"},{Glyph::cross,"Type"},{Glyph::options,"Search",Glyph::none,nullptr,*s.text?mint:face}};
    chrome(c,m,"Search",false,left,3,right,3);
#else
    const Hint right[]={{Glyph::cross,"Type"},{Glyph::options,"Search",Glyph::none,nullptr,*s.text?mint:face}};
    chrome(c,m,"Search",false,left,3,right,2);
#endif
}

void gameHeader(Canvas& c, const Game& game) {
    c.roundRect(120,72,42,42,10,storeInfo(game.store).color);
    c.roundRectStroke(120,72,42,42,10,1,face,seamAlpha);
    storeMark(c,141,93,28,game.store);
    fitted(c,Face::black,19,178,84,game.title,900,face);
    label(c,Face::bold,15,178,105,storeName(game.store),muted);
}
void statusPill(Canvas& c, float rightX, float cy, const char* text, Color tone) {
    const float w=22+9+10+measureText(Face::mono,15,text,0.12f)+22, x=rightX-w;
    c.roundRect(x,cy-22,w,44,22,tone,26);
    c.roundRectStroke(x,cy-22,w,44,22,1.2f,tone,140);
    dot(c,x+22+4.5f,cy,tone);
    label(c,Face::mono,15,x+22+9+10,cy,text,tone,0.12f);
}
// A short notice over or beside the stream (the hardware decoder fell back); left edge x, top y.
void notePill(Canvas& c, float x, float y, const char* text) {
    const float w=22+9+10+measureText(Face::bold,16,text)+22;
    c.roundRect(x,y,w,44,22,shell);
    c.roundRectStroke(x,y,w,44,22,1.2f,yellow,140);
    dot(c,x+22+4.5f,y+22,yellow);
    label(c,Face::bold,16,x+22+9+10,y+22,text,face);
}
void stageLine(Canvas& c, const Model& m, float cy, int number, const char* text, const char* sub, int state, Color tone) {
    const float cx=260;
    if(state==2){c.disc(cx,cy,20,mint);c.line(cx-8,cy,cx-2.5f,cy+6,3,faceText);c.line(cx-2.5f,cy+6,cx+8,cy-6,3,faceText);}
    else if(state==1&&m.streaming){c.ring(cx,cy,19,2.5f,tone);c.disc(cx,cy,6,tone);}
    else if(state==1) {
        c.ring(cx,cy,19,2.5f,tone,60);
        c.arc(cx,cy,19,2.5f,loopPhase(m,1.2f)*6.2831853f,1.9f,tone);
        c.disc(cx,cy,6,tone);
    }
    else {
        c.ring(cx,cy,19.5f,1.2f,face,56);
        char n[4];localizedSnprintf(n,sizeof(n),"%d",number);
        labelCenter(c,Face::mono,15,cx,cy,n,muted);
    }
    const bool two=state==1&&sub;
    label(c,Face::black,21,298,two?cy-10:cy,text,state==0?muted:face);
    if(two)label(c,Face::semibold,15,298,cy+15,sub,muted);
}
void progress(Canvas& c, const Model& m) {
    const auto& cv=m.session;
    const bool connecting=m.screen==Screen::connecting, queued=cv.state==CloudState::queued;
    const bool queue=queued&&cv.queuePosition>=0, setup=queued&&!queue&&cv.setupStep>=0;
    const Game* game=*cv.current.title?&cv.current:nullptr;
    stageBackground(c,m,game);
    pageLayer(c,m);
    if(game)gameHeader(c,*game);
    const Color tone=queue?yellow:accent;
    statusPill(c,1800,93,connecting?"CONNECTING":queue?"IN QUEUE":queued?"PREPARING":"STARTING",tone);
    eyebrow(c,240,223,connecting?"Connecting your stream":"Starting your session",tone,16);
    const char* head=connecting?"Connecting stream":queue?"You\xE2\x80\x99re in line":setup?"Preparing your game":queued?"Almost ready":"Starting your session";
    const char* text=connecting?"Your cloud rig is ready. The picture appears as soon as the first video frame arrives.":
        queue?"NVIDIA is finding a cloud rig for your session. This screen moves on by itself, so you can put the controller down.":
        queued?"NVIDIA is getting the server ready. This screen moves on by itself.":"Asking NVIDIA for a cloud session. This usually takes a few seconds.";
    const bool dial=queue||setup;
    fitted(c,Face::black,80,240,293,head,dial?940:1560,face,-0.02f);
    wrappedText(c,Face::semibold,22,240,356,33,text,740,3,muted);
    if(m.network) {
        char server[512];
        localizedSnprintf(server,sizeof(server),"%s: %s",*m.network->server?"Streaming server":"Regional endpoint",
            *m.network->server?m.network->server:*m.network->endpoint?m.network->endpoint:"Waiting for NVIDIA");
        fitted(c,Face::mono,16,240,485,server,880,muted);
    }
    if(m.streaming&&m.streamNote&&*m.streamNote)notePill(c,240,515,m.streamNote);
    const int active=connecting?3:queue?1:queued?2:0;
    const float rail=follow(m,motionKey(railAnim),static_cast<float>(active),12,0.002f);
    for(int i=0;i<3;++i) {
        const float top=663+i*66.0f+22, length=66-44;
        c.roundRect(259,top,2,length,1,face,46);
        const float filled=std::clamp(rail-static_cast<float>(i),0.0f,1.0f)*length;
        if(filled>0)c.roundRect(259,top,2,filled,1,mint);
    }
    stageLine(c,m,663,1,"Session requested",nullptr,active>0?2:1,tone);
    stageLine(c,m,729,2,"Waiting for a rig","Position comes from GeForce NOW",active>1?2:active==1?1:0,tone);
    stageLine(c,m,795,3,"Setting up the rig",nullptr,active>2?2:active==2?1:0,tone);
    stageLine(c,m,861,4,"Connecting the stream",nullptr,active==3?1:0,tone);
    if(dial) {
        constexpr float cx=1500, cy=510;
        c.ring(cx,cy,258,1.5f,face,56);
        if(!m.streaming)c.arc(cx,cy,258,3,loopPhase(m,4)*6.2831853f,0.8f,tone,200);
        labelCenter(c,Face::mono,16,cx,cy-121,queue?"QUEUE POSITION":"SETUP STEP",face,0.12f);
        char number[16];localizedSnprintf(number,sizeof(number),"%d",queue?cv.queuePosition:cv.setupStep);
        const float size=std::strlen(number)>3?130:200;
        labelCenter(c,Face::black,size,cx,cy-7,number,tone,-0.03f);
        labelCenter(c,Face::bold,19,cx,cy+118,"Updates when GeForce NOW reports it",muted);
    }
    if(queue&&!m.streaming) {
        const Hint leave{Glyph::circle,"Leave queue"};
        hintRow(c,&leave,1,1800-hintRowWidth(&leave,1));
    } else {
        const Hint end{Glyph::options,m.streaming?"End session":"Cancel session",Glyph::touchpad,"Hold"};
        hintRow(c,&end,1,1800-hintRowWidth(&end,1));
    }
    if(m.streaming) {
        const Hint left[]={{Glyph::touchpad,"Mouse"},{Glyph::options,"Keyboard",Glyph::triangle},{Glyph::options,"Back",Glyph::square}};
        hintRow(c,left,3,240);
        fitted(c,Face::mono,15,240,930,cv.message,1080,muted);
    } else {
        const Hint back{Glyph::circle,"Back to games"};
        hintRow(c,&back,1,240);
        fitted(c,Face::mono,15,240,hintY,cv.message,1080,muted);
    }
}

void failure(Canvas& c, const Model& m) {
    const auto& cv=m.session;
    const Screen s=m.screen;
    const bool authRejected=std::strstr(cv.message,"HTTP 401")!=nullptr;
    const bool entitlementDenied=std::strstr(cv.message,"ENTITLEMENT_FAILURE_STATUS")!=nullptr;
    const char* retryLabel=authRejected?"Refresh NVIDIA login":entitlementDenied?"Retry game":"Try again";
    const Game* game=*cv.current.title?&cv.current:nullptr;
    stageBackground(c,m,game);
    pageLayer(c,m);
    if(game)gameHeader(c,*game);
    // The session runs fine; this PS4 can't decode its profile (main.cpp: HEVC, HDR, 4K...). Not ended.
    const bool unplayable=s==Screen::cleanupFailed&&m.sessionUnplayable;
    statusPill(c,1800,93,s==Screen::streamEnded?"STREAM ENDED":s==Screen::cleanupFailed?"SESSION RUNNING":"NOT STARTED",coral);
    eyebrow(c,120,223,s==Screen::streamEnded?"Stream ended":unplayable?"Can\xE2\x80\x99t play on this PS4":s==Screen::cleanupFailed?"Session still running":"Couldn\xE2\x80\x99t start",coral,16);
    const char* head=s==Screen::streamEnded?"The connection to your game dropped":unplayable?"This cloud session can\xE2\x80\x99t play here":
        s==Screen::cleanupFailed?"We couldn\xE2\x80\x99t end the cloud session":"The game didn\xE2\x80\x99t start";
    const char* text=s==Screen::streamEnded?PBOX_APP_NAME " stopped the cloud session, so nothing keeps running on your account. You can try again right away.":
        unplayable?cv.message:s==Screen::cleanupFailed?"It may still be running on your account. End it before starting another game.":
        authRejected?"NVIDIA rejected your login token. Refresh it, then retry the game.":
        entitlementDenied?"NVIDIA denied this game entitlement. Check the account subscription and linked game store. Retry after NVIDIA grants access.":
        "The cloud session could not be started or confirmed. You can try again or go back.";
    const unsigned lines=wrappedText(c,Face::black,72,120,250,80,head,1040,2,face);
    float y=250+lines*80.0f+16;
    y+=wrappedText(c,Face::semibold,22,120,y,33,tr(m,text),900,unplayable?3:3,muted)*33.0f+32;
    char second[256]{};
    if(game) {
        char name[48];
        localizedSnprintf(second,sizeof(second),"%s \xC2\xB7 %s \xC2\xB7 %s",cv.current.title,storeName(cv.current.store),settingsName(m.launch,name,sizeof(name)).data());
    }
    char profile[128]{};
    if(unplayable)localizedSnprintf(profile,sizeof(profile),"Session profile \xC2\xB7 %s \xC2\xB7 %d\xC3\x97%d \xC2\xB7 %d FPS",codecLabel(m.launch),m.launch.width,m.launch.height,m.launch.fps);
    const float ch=*second?104:72;
    panel(c,120,y,980,ch,26,true);
    c.roundRect(120+18,y+18,4,ch-36,2,coral);
    fitted(c,Face::mono,17,148,y+36,unplayable?profile:*cv.message?tr(m,cv.message):"No details reported",930,face);
    if(*second)fitted(c,Face::semibold,16,148,y+70,second,930,muted);
    y+=ch+40;
    if(s==Screen::cleanupFailed&&!unplayable) {
        const Button resume{Glyph::cross,"Resume session",true};
        const float w=buttonWidth(resume);
        actionButton(c,resume,120,y);
        focusRing(c,m,0,120,y,w,72,26);
    } else {
        const float pw=buttonWidth({Glyph::cross,retryLabel,true});
        actionButton(c,{Glyph::cross,retryLabel,true},120,y);
        focusRing(c,m,0,120,y,pw,72,26);
        actionButton(c,s==Screen::streamEnded?Button{Glyph::square,"Back to games"}:Button{Glyph::circle,"Back"},120+pw+14,y);
    }
    // Closing the app stops the session it holds (main.cpp, command 10): say so where keeping it matters.
    if(s!=Screen::cleanupFailed) {
        const Hint left[]={s==Screen::launchFailed?Hint{Glyph::circle,"Back"}:closeAppHint};
        hintRow(c,left,1,120);
    }
    if(s==Screen::cleanupFailed) {
        const Hint end{Glyph::options,"End session",Glyph::touchpad,"Hold"};
        hintRow(c,&end,1,1800-hintRowWidth(&end,1));
    } else {
        const Hint right[]={{Glyph::square,"Back to games"},{Glyph::cross,retryLabel}};
        const unsigned n=s==Screen::streamEnded?2:1;
        hintRow(c,right+2-n,n,1800-hintRowWidth(right+2-n,n));
    }
}

void keyGrid(Canvas& c, const StreamKeyboard& k, bool ready, float x0, float y0, float span, float keyH, float rowPitch) {
    const float pitch=span/StreamKeyboard::units, big=keyH*0.40f, small=keyH*0.28f;
    for(unsigned i=0;i<StreamKeyboard::count;++i) {
        const auto& key=StreamKeyboard::keys[i];
        const float x=x0+StreamKeyboard::column(i)*pitch, y=y0+StreamKeyboard::row(i)*rowPitch, w=key.width*pitch-12;
        const bool focused=i==k.selected, latched=k.latched(i);
        if(focused){c.roundRect(x,y,w,keyH,18,face);focusFrame(c,x,y,w,keyH,18);}
        else if(latched){c.roundRect(x,y,w,keyH,18,mint,46);c.roundRectStroke(x,y,w,keyH,18,1.5f,mint,170);}
        else {c.roundRect(x,y,w,keyH,18,face,18);c.roundRectStroke(x,y,w,keyH,18,1,face,seamAlpha);}
        const Color color=focused?faceText:latched?mint:ready?face:muted;
        const float cy=y+keyH/2;
        if(key.vk>=0x25&&key.vk<=0x28) {
            const float cx=x+w/2, a=keyH*0.15f, dx=key.vk==0x25?-1.0f:key.vk==0x27?1.0f:0.0f, dy=key.vk==0x26?-1.0f:key.vk==0x28?1.0f:0.0f;
            c.line(cx-dx*a,cy-dy*a,cx+dx*a,cy+dy*a,3.4f,color);
            c.line(cx+dx*a,cy+dy*a,cx+dx*a*0.25f-dy*a*0.75f,cy+dy*a*0.25f+dx*a*0.75f,3.4f,color);
            c.line(cx+dx*a,cy+dy*a,cx+dx*a*0.25f+dy*a*0.75f,cy+dy*a*0.25f-dx*a*0.75f,3.4f,color);
            continue;
        }
        const char* name=k.label(i);
        const bool word=name[1]!=0;
        labelCenter(c,word?Face::extrabold:Face::black,word?small:big,x+w/2,cy,name,color);
    }
}
const char* modifierText(const StreamKeyboard& k, char* buffer, std::size_t size) {
    std::size_t at=0;buffer[0]=0;
    for(const auto& [on,name]:{std::pair{k.shift,"SHIFT"},std::pair{k.caps,"CAPS LOCK"},std::pair{k.ctrl,"CTRL"},std::pair{k.alt,"ALT"}})
        if(on)at+=localizedSnprintf(buffer+at,size-at,"%s%s",at?" + ":"",name);
    return buffer;
}
void streamKeyboard(Canvas& c, const Model& m) {
    const auto& k=m.keyboard;
    const Game* game=*m.session.current.title?&m.session.current:nullptr;
    stageBackground(c,m,game);
    if(game)gameHeader(c,*game);
    statusPill(c,1800,93,m.inputReady?"INPUT READY":"WAITING FOR INPUT",m.inputReady?mint:yellow);
    eyebrow(c,120,223,game?"Keyboard \xC2\xB7 typing into your game":"Keyboard",accent,16);
    fitted(c,Face::black,56,120,276,m.inputReady?"Keys go straight to your game":"Waiting for game input",1100,m.inputReady?face:yellow,-0.02f);
    char state[48];
    modifierText(k,state,sizeof(state));
    labelRight(c,Face::mono,15,1800,276,*state?state:"NO MODIFIERS",*state?mint:muted,0.12f);
    const unsigned rows=StreamKeyboard::row(StreamKeyboard::count-1)+1;
    panel(c,96,328,1728,rows*96.0f+44,36,true);
    keyGrid(c,k,m.inputReady,124,350,1684,84,96);
    label(c,Face::semibold,17,120,930,m.inputReady?"The picture returns when you close the keyboard. Your game and audio keep running.":
        "Key presses are ignored until the game\xE2\x80\x99s input channel opens. The picture returns when you close the keyboard.",muted);
    const Hint left[]={{Glyph::circle,"Back to game"}};
#ifdef OPENNOW_PS4
    const Hint right[]={{Glyph::r1,"PS4 keyboard"},{Glyph::l1,"Shift"},{Glyph::square,"Backspace"},{Glyph::triangle,"Space"},{Glyph::cross,"Press key"}};
    hintRow(c,left,1,120);
    hintRow(c,right,5,1800-hintRowWidth(right,5));
#else
    const Hint right[]={{Glyph::l1,"Shift"},{Glyph::square,"Backspace"},{Glyph::triangle,"Space"},{Glyph::cross,"Press key"}};
    hintRow(c,left,1,120);
    hintRow(c,right,4,1800-hintRowWidth(right,4));
#endif
}
}

void renderOverlay(Canvas& c, const Overlay& o) noexcept {
    loadFonts();
    c.resetClip();layer(c,1,0,0);
    const float x=64, y=40, w=1792, h=72, cy=y+h/2;
    c.roundRect(x,y,w,h,36,shell);
    c.roundRectStroke(x,y,w,h,36,1,face,seamAlpha);
    const auto& k=o.keyboard;
    const char* mode=!o.inputReady?"WAITING FOR GAME INPUT":k.open?(o.launcher?"KEYBOARD \xC2\xB7 MOUSE PAUSED":"KEYBOARD"):"LAUNCHER MOUSE";
    const Color tone=o.inputReady?accent:yellow;
    dot(c,x+30,cy,tone);
    label(c,Face::mono,15,x+46,cy,mode,tone,0.12f);
    static const char* speeds[]={"Move \xC2\xB7 Slow","Move \xC2\xB7 Normal","Move \xC2\xB7 Fast"};
    Hint items[8]{};unsigned count=0;
    if(!k.open) {
        items[count++]={Glyph::stick,speeds[std::min(o.speed,2U)]};
        items[count++]={Glyph::r2,"Left click"};
        items[count++]={Glyph::l2,"Right click"};
        items[count++]={Glyph::dpad,"Scroll"};
        items[count++]={Glyph::square,"Speed"};
        items[count++]={Glyph::triangle,"Keyboard"};
    } else items[count++]={Glyph::circle,o.launcher?"Back to mouse":"Close"};
    items[count++]=o.launcher?Hint{Glyph::options,"Exit",Glyph::r3}:Hint{Glyph::options,"Close",Glyph::triangle};
    hintRow(c,items,count,x+w-28-hintRowWidth(items,count),cy);
    if(o.server&&*o.server) {
        c.roundRect(x,y+h+12,680,44,22,shell);
        char text[192];localizedSnprintf(text,sizeof(text),"Server: %s",o.server);
        fitted(c,Face::mono,15,x+22,y+h+34,text,636,muted);
    }
    if(o.note&&*o.note)notePill(c,o.server&&*o.server?x+680+12:x,y+h+12,o.note);
    if(!k.open)return;
    const float ph=500, py=1080-40-ph;
    c.roundRect(x,py,w,ph,36,shell);
    c.roundRectStroke(x,py,w,ph,36,1,face,seamAlpha);
    eyebrow(c,x+32,py+38,o.inputReady?"Keyboard \xC2\xB7 US QWERTY \xC2\xB7 typed keys are not shown":"Key presses are ignored until the game\xE2\x80\x99s input channel opens",tone,14,1200);
    char state[48];
    modifierText(k,state,sizeof(state));
    if(*state)labelRight(c,Face::mono,14,x+w-32,py+38,state,mint,0.12f);
    keyGrid(c,k,o.inputReady,x+28,py+70,w-44,62,72);
#ifdef OPENNOW_PS4
    const Hint l[]={{Glyph::cross,"Press key"},{Glyph::square,"Backspace"},{Glyph::triangle,"Space"},{Glyph::l1,"Shift"},{Glyph::r1,"PS4 keyboard"},{Glyph::circle,o.launcher?"Back to mouse":"Close"}};
    hintRow(c,l,6,x+32,py+ph-36);
#else
    const Hint l[]={{Glyph::cross,"Press key"},{Glyph::square,"Backspace"},{Glyph::triangle,"Space"},{Glyph::l1,"Shift"},{Glyph::circle,o.launcher?"Back to mouse":"Close"}};
    hintRow(c,l,5,x+32,py+ph-36);
#endif
}

void renderStreamNote(Canvas& c, const char* text) noexcept {
    if(!text||!*text)return;
    loadFonts();
    c.resetClip();layer(c,1,0,0);
    notePill(c,64,40,text);
}

namespace {
void introScreen(Canvas& c,const Model& m) {
    if(m.motion)m.motion->keepAlive();
    const float t=m.motion?static_cast<float>(m.motion->seconds()):0.0f;
    c.rectangle(0,0,1920,1080,shell);
    // Animated green/cyan energy trails and a cloud-gamepad mark, based on the
    // supplied 10-second startup clip. The screen stays up through the complete intro.
    for(unsigned i=0;i<72;++i) {
        const float baseX=static_cast<float>((i*307U+113U)%1920U);
        const float baseY=static_cast<float>((i*173U+61U)%1080U);
        const float drift=std::fmod(t*(12.0f+(i%7)*4.2f),2080.0f);
        const float x=std::fmod(baseX+drift,2080.0f)-80.0f;
        const float y=baseY+std::sin(t*0.8f+i*0.71f)*18.0f;
        const float pulse=0.5f+0.5f*std::sin(t*1.8f+i*0.71f);
        c.disc(x,y,1.2f+(i%3)*0.7f,i%3?mint:accent,static_cast<unsigned>(35+pulse*105));
    }
    const float pulse=0.5f+0.5f*std::sin(t*1.6f);
    const float orbit=std::sin(t*1.3f)*22.0f;
    c.disc(960,396,268,accent,8);
    c.ring(960,396,207+orbit,3,mint,44+static_cast<unsigned>(70*pulse));
    c.ring(960,396,235-orbit,2,accent,36+static_cast<unsigned>(65*pulse));
    // Three cloud lobes merge into the wide controller body.
    c.disc(828,361,96,rgb(0x18A82B),220);
    c.disc(930,308,132,rgb(0x39D52C),232);
    c.disc(1044,342,106,rgb(0x30D89A),225);
    c.roundRect(754,335,412,168,78,rgb(0x26C841),238);
    c.disc(778,438,63,rgb(0x26C841),238);c.disc(1140,438,63,rgb(0x25C97B),238);
    c.roundRectStroke(754,335,412,168,78,5,mint,230);
    c.roundRect(818,389,67,18,8,rgb(0x0B3928),245);
    c.roundRect(842,365,19,67,8,rgb(0x0B3928),245);
    c.disc(1058,379,17,rgb(0x0B3928),245);c.disc(1106,414,17,rgb(0x0B3928),245);
    c.disc(1058,414,17,mint,230);c.disc(1106,379,17,accent,230);
    // Fast luminous streaks echo the energy motion in the reference.
    for(unsigned i=0;i<5;++i) {
        const float y=285.0f+i*47.0f+std::sin(t*1.7f+i)*15.0f;
        const float shift=std::fmod(t*90.0f+i*76.0f,240.0f);
        c.line(260+shift,y,545+shift,y+std::sin(t+i)*32.0f,2.0f,mint,65+static_cast<unsigned>(pulse*80));
        c.line(1370-shift,y+25.0f,1660-shift,y,2.0f,accent,48+static_cast<unsigned>(pulse*74));
    }
    labelCenter(c,Face::extrabold,54,960,575,"PBOX-NOW",face,0.08f);
    labelCenter(c,Face::mono,19,960,625,m.arabic?"منصة الألعاب السحابية":"CLOUD GAMING",muted,0.20f);
    const unsigned alpha=static_cast<unsigned>(140+110*(0.5f+0.5f*std::sin(t*2.4f)));
    labelCenter(c,Face::semibold,20,960,820,m.arabic?"جارٍ تحميل PBOX-NOW":"Loading PBOX-NOW",face);
    c.roundRect(810,858,300,5,2.5f,face,35);
    c.roundRect(810,858,300*std::clamp(t/10.0f,0.04f,1.0f),5,2.5f,accent,alpha);
    labelCenter(c,Face::mono,12,960,1010,m.arabic?"ستظهر الحسابات بعد اكتمال التحميل":"YOUR PROFILES ARE NEXT",dim,0.12f);
}

// A soft shaft of light from the top-left corner plus slow-drifting dust motes,
// matching the mood of a console sign-in screen without borrowing its branding.
void cinematicBackdrop(Canvas& c,const Model& m) {
    c.rectangle(0,0,1920,1080,shell);
    const float phase=m.motion?static_cast<float>(m.motion->seconds()):0.0f;
    // Light shaft: four nested wedges from the corner, each narrower and brighter than
    // the last, so the beam's edge fades smoothly instead of showing two hard steps.
    const Color warm=rgb(0x4A3B2A);
    const float spread[]={760.0f,620.0f,540.0f,460.0f};
    const float reach[]={620.0f,580.0f,550.0f,520.0f};
    const unsigned shaftAlpha[]={16,16,17,19};
    for(unsigned i=0;i<4;++i) {
        const float wedge[]={0,0,spread[i],0,spread[i]*0.16f,reach[i]};
        c.polygon(wedge,3,i<2?warm:mix(warm,face,0.25f),shaftAlpha[i]);
    }
    // Fine sparkle dust: small, sharp, numerous, drifting up and slowly to the right.
    for(unsigned i=0;i<70;++i) {
        const float seed=static_cast<float>(i);
        const float drift=phase*5.0f;
        const float x=std::fmod(static_cast<float>((i*331U+97U)%1920U)+drift*1.4f,1920.0f);
        const float baseY=static_cast<float>((i*181U+53U)%1080U);
        const float y=std::fmod(baseY-drift*1.2f+2160.0f,1080.0f);
        const bool nearLight=x<800&&y<700;
        const float size=1.0f+static_cast<float>(i%4)*0.6f+(nearLight?0.6f:0);
        const Color tone=nearLight?mix(yellow,face,0.3f):(i%3?cyan:mint);
        const unsigned alpha=static_cast<unsigned>(35+(i%6)*16+(nearLight?25:0));
        c.disc(x+std::sin(phase*0.3f+seed)*6.0f,y,size,tone,alpha);
    }
    // Hero bokeh: a dozen larger soft-glow orbs, each layered light-to-dark like a
    // real lens blur, concentrated near the shaft and warmer there than elsewhere.
    for(unsigned i=0;i<12;++i) {
        const float seed=static_cast<float>(i)+41.0f;
        const float drift=phase*4.2f;
        const float x=std::fmod(static_cast<float>((i*467U+211U)%1920U)+drift*1.6f,1920.0f);
        const float baseY=static_cast<float>((i*293U+67U)%1080U);
        const float y=std::fmod(baseY-drift+2160.0f,1080.0f)+std::sin(phase*0.25f+seed)*10.0f;
        const bool nearLight=x<900&&y<760;
        const float radius=9.0f+static_cast<float>(i%5)*4.5f+(nearLight?5.0f:0);
        const float pulse=0.5f+0.5f*std::sin(phase*0.8f+seed);
        const Color tone=nearLight?mix(yellow,rgb(0xB88A4A),0.4f):mix(cyan,mint,0.5f);
        const unsigned base=static_cast<unsigned>((nearLight?16:9)+pulse*6.0f);
        c.disc(x,y,radius*2.0f,tone,base);
        c.disc(x,y,radius*1.3f,tone,base*2);
        c.disc(x,y,radius*0.6f,mix(tone,face,0.2f),base*3);
    }
}
void profileScreen(Canvas& c,const Model& m) {
    if(m.motion)m.motion->keepAlive();
    cinematicBackdrop(c,m);
    if(m.profileMode==0) {
        // PS5-style account chooser: welcome line, controller icon over the selected
        // avatar, one "+ Add User" tile, and a bottom action bar.
        eyebrow(c,960,96,m.arabic?"مرحبًا بعودتك إلى PBOX-NOW":"WELCOME BACK TO PBOX-NOW",accent,15);
        labelCenter(c,Face::black,40,960,148,m.arabic?"من يستخدم هذا الذراع؟":"Who\xE2\x80\x99s using this controller?",face);
        const unsigned page=m.profileSelected/6,first=page*6,last=std::min(m.profileCount,first+6);
        const unsigned count=last-first;
        const unsigned tiles=count+(m.profileCount<16?1U:0U);
        const float start=960.0f-(tiles?tiles-1:0)*142.0f;
        for(unsigned i=first;i<last;++i) {
            const float cx=start+(i-first)*284.0f,cy=510;
            const bool selected=i==m.profileSelected;
            c.disc(cx,cy,81,selected?rgb(0x19340D):rgb(0x111A12));
            c.ring(cx,cy,80,selected?5:2,selected?accent:face,selected?255:60);
            c.disc(cx,cy,61,rgb(0x263426));
            char initial[2]{m.profileCards[i].name[0],0};
            if(initial[0]>='a'&&initial[0]<='z')initial[0]=static_cast<char>(initial[0]-32);
            labelCenter(c,Face::extrabold,42,cx,cy,initial,face);
            labelCenter(c,Face::semibold,22,cx,cy+118,m.profileCards[i].name,selected?accent:muted);
            if(m.profileCards[i].hasPin)labelCenter(c,Face::mono,13,cx,cy+148,m.arabic?"محمي برقم سري":"PIN protected",dim);
            if(selected)keycap(c,cx,cy+190,"OPTIONS");
        }
        if(m.profileCount<16) {
            const float cx=start+count*284.0f,cy=510;
            const bool selected=m.profileSelected==m.profileCount;
            c.disc(cx,cy,81,selected?rgb(0x19340D):rgb(0x111A12));c.ring(cx,cy,80,selected?5:2,selected?accent:face,selected?255:60);
            labelCenter(c,Face::semibold,68,cx,cy,"+",selected?accent:face);
            labelCenter(c,Face::semibold,22,cx,cy+118,m.arabic?"إضافة مستخدم":"Add User",selected?accent:muted);
        }
        labelCenter(c,Face::semibold,17,960,826,m.arabic?"الملفات محفوظة على هذا الجهاز":"Profiles are stored on this console",dim);
        const Hint left[]={{Glyph::cross,"Select"},{Glyph::circle,"Back"}};
        const Hint right[]={{Glyph::options,"Profile options"}};
        hintRow(c,left,2,120,1002);hintRow(c,right,1,1560,1002);
    } else if(m.profileMode==1||m.profileMode==3) {
        eyebrow(c,960,104,m.profileMode==1?(m.arabic?"فتح الملف الشخصي":"UNLOCK PROFILE"):(m.arabic?"حماية الملف الشخصي":"PROTECT PROFILE"),accent,15);
        labelCenter(c,Face::black,42,960,160,m.profileMode==1?(m.arabic?"أدخل الرقم السري":"Enter your PIN"):(m.arabic?"عيّن رقمًا سريًا":"Set a PIN"),face);
        labelCenter(c,Face::semibold,20,960,222,m.profileMode==1?(m.arabic?"أدخل الأرقام الأربعة للمتابعة":"Enter the 4-digit PIN to continue"):
            (m.arabic?"اختر رقمًا سريًا من أربعة أرقام":"Choose a new 4-digit PIN"),muted);
        const float pinX=828;
        // Hidden entry: only four dots, never the digits themselves.
        for(unsigned i=0;i<4;++i){c.disc(pinX+i*88,330,24,i<m.profilePinLength?accent:rgb(0x222B22));c.ring(pinX+i*88,330,30,2,i<m.profilePinLength?accent:face,190);}
        // Direct-button legend. No cursor and no visible keypad.
        static constexpr const char* keys[]={"UP  1","RIGHT  2","DOWN  3","LEFT  4","L1  5","L2  6","R1  7","R2  8","SQUARE  9","TRIANGLE  0"};
        for(unsigned i=0;i<10;++i){
            const unsigned row=i/5,col=i%5;const float x=350+col*250,y=430+row*88;
            c.roundRect(x,y,220,66,20,sheetFill,190);c.roundRectStroke(x,y,220,66,20,1,face,70);
            labelCenter(c,Face::extrabold,20,x+110,y+33,keys[i],face);
        }
        labelCenter(c,Face::semibold,17,960,650,m.arabic?"لا تظهر الأرقام على الشاشة إطلاقًا":"Digits never appear on screen",muted);
        labelCenter(c,Face::semibold,18,960,720,m.arabic?"✕ تأكيد بعد أربعة أرقام   ○ حذف رقم / رجوع":"X Confirm after 4 digits    O Delete digit / Back",dim);
    } else if(m.profileMode==2) {
        labelCenter(c,Face::extrabold,42,960,160,m.arabic?"خيارات الملف الشخصي":"Profile options",face);
        static constexpr const char* en[]={"Set / change PIN","Remove PIN","Rename profile","Delete profile"};
        static constexpr const char* ar[]={"تعيين / تغيير الرقم السري","إزالة الرقم السري","تغيير اسم الملف","حذف الملف الشخصي"};
        const unsigned count=m.profileCards&&m.profileCards[m.profileSelected].hasPin?4:3;
        for(unsigned i=0;i<count;++i){const unsigned idx=m.profileCards[m.profileSelected].hasPin?i:i==0?0:i==1?2:3;const float y=390+i*92;const bool sel=i==m.profileOption;
            c.roundRect(500,y,920,68,20,sel?rgb(0x19340D):sheetFill,220);c.roundRectStroke(500,y,920,68,20,1,sel?accent:face,sel?180:55);
            label(c,Face::semibold,24,548,y+34,m.arabic?ar[idx]:en[idx],sel?accent:face);
        }
    } else {
        labelCenter(c,Face::extrabold,29,960,470,m.profileMode==4?(m.arabic?"سيتم حذف بيانات هذا المستخدم":"This profile data will be removed"):(m.arabic?"تعذر تنفيذ العملية":"The operation could not be completed"),muted);
        if(m.profileMode==4)labelCenter(c,Face::semibold,20,960,550,m.arabic?"× تأكيد   ○ إلغاء":"X Confirm    O Cancel",face);
    }
    if(m.profileMessage&&*m.profileMessage)labelCenter(c,Face::semibold,18,960,902,tr(m,m.profileMessage),coral);
    if(m.profileMode==2||m.profileMode>=4)
        labelCenter(c,Face::mono,14,960,1030,m.arabic?"✕ تنفيذ   ○ رجوع":"X Select   O Back",dim);
}
}

#ifdef OPENNOW_PS4
void setCircleConfirm(bool circle) noexcept {circleConfirm=circle;}
#endif

Screen screenFor(const Inputs& in) noexcept {
    if(in.streaming)return Screen::connecting;
    if(in.login.state!=State::authenticated)return Screen::signIn;
    const auto state=in.session.state;
    if(in.sessionOwned||state==CloudState::starting||state==CloudState::queued||state==CloudState::ready) {
        if(in.sessionOwned&&state==CloudState::failed)return Screen::cleanupFailed;
        return state==CloudState::ready?Screen::connecting:Screen::launching;
    }
    if(in.streamFailed)return Screen::streamEnded;
    if(in.session.launchError)return Screen::launchFailed;
    if(in.searchOpen)return Screen::search;
    if(in.section==Section::settings)return Screen::settings;
    if(in.section==Section::accounts)return Screen::profiles;
    const auto& view=catalogFor(in.section,in.session,in.library,in.recent?*in.recent:emptyCatalogView());
    if(view.count) {
        if(in.detailOpen&&view.state==CloudState::catalog)return Screen::detail;
        return Screen::grid;
    }
    if(view.state==CloudState::failed)return Screen::catalogError;
    if(view.state==CloudState::catalog)return Screen::catalogEmpty;
    return Screen::catalogLoading;
}

const CloudView& catalogFor(Section section,const CloudView& session,const CloudView& library,const CloudView& recent) noexcept {
    return section==Section::library?library:section==Section::recent?recent:session;
}

unsigned settingsRows(SettingsPane pane) noexcept {
    switch(pane) {
    case SettingsPane::stream: return static_cast<unsigned>(StreamRow::count);
#ifdef OPENNOW_PS4
    case SettingsPane::controller: return static_cast<unsigned>(ControllerRow::count)+1;
#else
    case SettingsPane::controller: return static_cast<unsigned>(ControllerRow::count);
#endif
#ifdef OPENNOW_PS4
    case SettingsPane::cache: return 4;
#else
    case SettingsPane::cache: return 2;
#endif
    case SettingsPane::network: return 2;
    case SettingsPane::language: return 1;
    case SettingsPane::account: return 2;
    case SettingsPane::support: return 0;
#ifdef OPENNOW_PS4
    case SettingsPane::display: return 1;   // Draw the screen with the GPU
#else
    case SettingsPane::display: return 0;
#endif
    }
    return 0;
}

unsigned qualifiedPresets(StreamProfile* out, unsigned capacity, bool (*available)(const StreamSettings&)) noexcept {
    unsigned count=0;
    StreamProfile p=StreamProfile::native_hdr120;
    for(unsigned i=0;i<static_cast<unsigned>(StreamProfile::count);++i,p=nextProfile(p))
        if(available(settingsFor(p))&&count<capacity)out[count++]=p;
    return count;
}

unsigned storeSiblings(const CloudView& cloud, unsigned index, unsigned* out, unsigned capacity) noexcept {
    if(index>=cloud.count||!capacity)return 0;
    unsigned count=0;
    for(unsigned i=0;i<cloud.count&&count<capacity;++i)
        if(i==index||std::strcmp(cloud.games[i].title,cloud.games[index].title)==0)out[count++]=i;
    return count;
}

void render(Canvas& c, const Model& m) noexcept {
    arabicTextActive=m.arabic;
    loadFonts();
    c.resetClip();layer(c,1,0,0);
    switch(m.screen) {
    case Screen::intro: introScreen(c,m);break;
    case Screen::profiles: profileScreen(c,m);break;
    case Screen::updateNotice: updateNotice(c,m);break;
    case Screen::welcome: welcomeScreen(c,m);break;
    case Screen::signIn: signIn(c,m);break;
    case Screen::catalogLoading: case Screen::catalogEmpty: case Screen::catalogError: case Screen::grid:
        if(m.section==Section::library)libraryScreen(c,m);
        else if(m.section==Section::recent)homeScreen(c,m);
        else storeScreen(c,m);
        break;
    case Screen::search: searchScreen(c,m);break;
    case Screen::detail:
        detail(c,m);
        if(m.tile.stage!=HomeTile::Stage::hidden)homeTileSheet(c,m);
        break;
    case Screen::settings: settings(c,m);break;
    case Screen::launching: case Screen::connecting: progress(c,m);break;
    case Screen::cleanupFailed: case Screen::streamEnded: case Screen::launchFailed: failure(c,m);break;
    case Screen::keyboard: streamKeyboard(c,m);break;
    }
    c.resetClip();layer(c,1,0,0);
}
}
