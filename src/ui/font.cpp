// SPDX-License-Identifier: GPL-3.0-or-later
#include "font.hpp"
#include "../app_storage.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_assert(x) ((void)0)
#define STBTT_ifloor(x) static_cast<int>(std::floor(x))
#define STBTT_iceil(x) static_cast<int>(std::ceil(x))
#define STBTT_sqrt(x) std::sqrt(x)
#define STBTT_pow(x, y) std::pow(x, y)
#define STBTT_fmod(x, y) std::fmod(x, y)
#define STBTT_cos(x) std::cos(x)
#define STBTT_acos(x) std::acos(x)
#define STBTT_fabs(x) std::fabs(x)
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "../vendor/stb_truetype.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace opennow::ui {
namespace {
using ps5::demo::Canvas;
using ps5::demo::Color;
constexpr const char* files[] = {"Nunito-SemiBold.ttf","Nunito-Bold.ttf","Nunito-ExtraBold.ttf","Nunito-Black.ttf","OpenNOWMono-Medium.ttf"};
constexpr unsigned faceCount=static_cast<unsigned>(Face::count);
struct Loaded { unsigned char* data=nullptr; stbtt_fontinfo info{}; int ascent=0, descent=0; };
Loaded faces[faceCount], arabicFaces[faceCount];
bool attempted=false, ready=false;
struct Glyph { unsigned key=0; int glyph=0; int x=0,y=0; unsigned width=0,height=0,offset=0; bool used=false; };
constexpr unsigned slots=4096; constexpr std::size_t arenaBytes=std::size_t(6)<<20;
Glyph cache[slots]; unsigned char* arena=nullptr; std::size_t arenaUsed=0; unsigned cached=0;
unsigned char* readFile(const char* path) noexcept { FILE* f=std::fopen(path,"rb"); if(!f)return nullptr; unsigned char* d=nullptr; if(!std::fseek(f,0,SEEK_END)){long n=std::ftell(f);if(n>0&&n<(4<<20)&&!std::fseek(f,0,SEEK_SET)){d=static_cast<unsigned char*>(std::malloc(n));if(d&&std::fread(d,1,n,f)!=static_cast<std::size_t>(n)){std::free(d);d=nullptr;}}} std::fclose(f);return d; }
Loaded& at(Face f,bool ar) noexcept {return ar?arabicFaces[static_cast<unsigned>(f)]:faces[static_cast<unsigned>(f)];}
bool isArabic(char32_t c) noexcept {return (c>=0x0600&&c<=0x06ff)||(c>=0x0750&&c<=0x077f)||(c>=0x08a0&&c<=0x08ff)||(c>=0xfb50&&c<=0xfdff)||(c>=0xfe70&&c<=0xfeff);}
bool isLeftToRight(char32_t c) noexcept {
    return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||
           (c>=0x00c0&&c<=0x02af)||(c>=0x0370&&c<=0x052f)||(c>=0x1e00&&c<=0x1eff);
}
// Whether a letter extends a connecting stroke forward into whatever follows it.
// Arabic's classic six non-connectors (alef, dal, thal, reh, zain, waw) never do, and
// neither do their hamza/madda relatives or the two other right-joining-only letters
// this fork adds below (teh marbuta, alef maksura); bare hamza never connects at all.
// Every other Arabic letter does.
bool joinsForward(char32_t c) noexcept {
    switch(c) {
        case 0x0621:case 0x0622:case 0x0623:case 0x0624:case 0x0625:case 0x0627:
        case 0x0629:case 0x062F:case 0x0630:case 0x0631:case 0x0632:case 0x0648:case 0x0649:
            return false;
        default:
            return isArabic(c);
    }
}
// Return an Arabic Presentation Forms-B glyph. stb_truetype has no OpenType shaping;
// these contextual forms provide connected letters while keeping the renderer tiny.
char32_t arabicForm(char32_t c,bool joinPrev,bool joinNext) noexcept {
    // Dual-joining letters: isolated / final / initial / medial, in that codepoint order.
    static constexpr char32_t letters[]={0x0628,0x062A,0x062B,0x062C,0x062D,0x062E,0x0633,0x0634,0x0635,0x0636,0x0637,0x0638,0x0639,0x063A,0x0641,0x0642,0x0643,0x0644,0x0645,0x0646,0x0647,0x064A,0x0626};
    static constexpr char32_t forms[]={0xFE8F,0xFE95,0xFE99,0xFE9D,0xFEA1,0xFEA5,0xFEB1,0xFEB5,0xFEB9,0xFEBD,0xFEC1,0xFEC5,0xFEC9,0xFECD,0xFED1,0xFED5,0xFED9,0xFEDD,0xFEE1,0xFEE5,0xFEE9,0xFEF1,0xFE89};
    for(unsigned i=0;i<std::size(letters);++i)if(c==letters[i])return forms[i]+(joinPrev?(joinNext?3:1):(joinNext?2:0));
    // Right-joining-only letters: isolated / final, never initial or medial.
    switch(c){
        case 0x0622:return joinPrev?0xFE82:0xFE81; // alef with madda above (آ)
        case 0x0623:return joinPrev?0xFE84:0xFE83; // alef with hamza above (أ)
        case 0x0624:return joinPrev?0xFE86:0xFE85; // waw with hamza above (ؤ)
        case 0x0625:return joinPrev?0xFE88:0xFE87; // alef with hamza below (إ)
        case 0x0627:return joinPrev?0xFE8E:0xFE8D; // alef (ا)
        case 0x0629:return joinPrev?0xFE94:0xFE93; // teh marbuta (ة)
        case 0x062F:return joinPrev?0xFEAA:0xFEA9; // dal (د)
        case 0x0630:return joinPrev?0xFEAC:0xFEAB; // thal (ذ)
        case 0x0631:return joinPrev?0xFEAE:0xFEAD; // reh (ر)
        case 0x0632:return joinPrev?0xFEB0:0xFEAF; // zain (ز)
        case 0x0648:return joinPrev?0xFEEE:0xFEED; // waw (و)
        case 0x0649:return joinPrev?0xFEF0:0xFEEF; // alef maksura (ى)
        default:return c; // bare hamza (ء) and anything else: always isolated
    }
}
std::string_view shaped(std::string_view text) noexcept {
    static thread_local char out[4096]; static thread_local std::array<char32_t,1024> cps; unsigned n=0; bool any=false;
    for(std::size_t i=0;i<text.size()&&n<cps.size();){cps[n++]=nextCodepoint(text,i);any|=isArabic(cps[n-1]);}
    if(!any)return text;
    static thread_local std::array<int,1024> directions;
    for(unsigned i=0;i<n;++i)directions[i]=isArabic(cps[i])?1:isLeftToRight(cps[i])?2:0;
    for(unsigned i=0;i<n;++i)if(!directions[i]) {
        int previous=0,next=0;
        for(unsigned j=i;j>0&&!previous;){--j;previous=directions[j];}
        for(unsigned j=i+1;j<n&&!next;++j)next=directions[j];
        if(previous==next)directions[i]=previous;
        else if(!previous)directions[i]=next;
        else if(!next)directions[i]=previous;
    }
    struct Run {unsigned begin,end;int direction;};
    static thread_local std::array<Run,1024> runs;unsigned runCount=0;
    for(unsigned i=0;i<n;) {
        const int direction=directions[i];
        unsigned end=i+1;
        while(end<n&&directions[end]==direction)++end;
        runs[runCount++]={i,end,direction};i=end;
    }
    unsigned bytes=0;
    const auto append=[&](char32_t cp) {
        if(cp<0x80){if(bytes+1<sizeof(out))out[bytes++]=static_cast<char>(cp);}
        else if(cp<0x800&&bytes+2<sizeof(out)){out[bytes++]=char(0xC0|(cp>>6));out[bytes++]=char(0x80|(cp&63));}
        else if(cp<0x10000&&bytes+3<sizeof(out)){out[bytes++]=char(0xE0|(cp>>12));out[bytes++]=char(0x80|((cp>>6)&63));out[bytes++]=char(0x80|(cp&63));}
        else if(cp<=0x10ffff&&bytes+4<sizeof(out)){out[bytes++]=char(0xF0|(cp>>18));out[bytes++]=char(0x80|((cp>>12)&63));out[bytes++]=char(0x80|((cp>>6)&63));out[bytes++]=char(0x80|(cp&63));}
    };
    // RTL base order reverses directional runs, not their contents indiscriminately:
    // Arabic glyphs reverse and shape; Latin words, numbers and neutral runs stay intact.
    for(unsigned ri=runCount;ri>0;--ri) {
        const auto run=runs[ri-1];
        if(run.direction==1)for(unsigned i=run.end;i>run.begin;--i) {
            const unsigned index=i-1;
            const bool joinPrev=index>0&&isArabic(cps[index-1])&&joinsForward(cps[index-1]);
            const bool joinNext=index+1<n&&isArabic(cps[index+1])&&joinsForward(cps[index]);
            append(arabicForm(cps[index],joinPrev,joinNext));
        }
        else for(unsigned i=run.begin;i<run.end;++i)append(cps[i]);
    }
    return {out,bytes};
}
float scaleFor(Face f,float size,bool ar=false) noexcept {return stbtt_ScaleForMappingEmToPixels(&at(f,ar).info,size);}
int glyphFor(Face f,char32_t cp,bool ar) noexcept {const auto& info=at(f,ar).info;int g=stbtt_FindGlyphIndex(&info,static_cast<int>(cp));if(!g&&cp>=0x2000&&cp<0x2070&&cp!=0x2026)g=stbtt_FindGlyphIndex(&info,' ');if(!g&&cp>' ')g=stbtt_FindGlyphIndex(&info,'?');return g;}
const Glyph* rasterize(Face f,float size,int glyph,bool ar) noexcept {unsigned key=(static_cast<unsigned>(f)<<28)^(static_cast<unsigned>(size*4+0.5f)<<16)^static_cast<unsigned>(glyph)^(ar?0x80000000U:0);unsigned slot=(key*2654435761U)%slots;for(unsigned p=0;p<slots;++p,slot=(slot+1)%slots){Glyph&e=cache[slot];if(e.used&&e.key==key&&e.glyph==glyph)return&e;if(!e.used)break;}if(!arena)arena=static_cast<unsigned char*>(std::malloc(arenaBytes));if(!arena)return nullptr;auto& info=at(f,ar).info;float sc=scaleFor(f,size,ar);int x0=0,y0=0,x1=0,y1=0;stbtt_GetGlyphBitmapBox(&info,glyph,sc,sc,&x0,&y0,&x1,&y1);unsigned w=x1>x0?unsigned(x1-x0):0,h=y1>y0?unsigned(y1-y0):0;std::size_t bytes=std::size_t(w)*h;if(bytes>arenaBytes/4)return nullptr;if(cached>slots*3/4||arenaUsed+bytes>arenaBytes){for(auto&e:cache)e=Glyph{};arenaUsed=0;cached=0;slot=(key*2654435761U)%slots;}while(cache[slot].used)slot=(slot+1)%slots;Glyph&e=cache[slot];e=Glyph{key,glyph,x0,y0,w,h,unsigned(arenaUsed),true};if(bytes)stbtt_MakeGlyphBitmap(&info,arena+arenaUsed,int(w),int(h),int(w),sc,sc,glyph);arenaUsed+=bytes;++cached;return&e;}
unsigned bitmapScale(float size) noexcept {return size<26?3U:size<44?4U:size<80?6U:size<140?10U:16U;}
std::string_view upperFallback(std::string_view text,char* buffer,std::size_t capacity) noexcept {std::size_t l=0;for(std::size_t i=0;i<text.size()&&l+1<capacity;){char32_t cp=nextCodepoint(text,i);char c=cp<0x80?char(cp):'?';if(c>='a'&&c<='z')c=char(c-32);buffer[l++]=c;}return {buffer,l};}
// The face is chosen per character: the Arabic font has no Latin letters, so a line that mixes
// Arabic with names such as PBOX-NOW or NVIDIA takes those from the Latin face.
template<typename Visit> float layout(Face f,float size,std::string_view original,float tracking,Visit visit) {auto text=shaped(original);float pen=0;int prev=0;bool previousArabic=false;for(std::size_t i=0;i<text.size();){const char32_t cp=nextCodepoint(text,i);const bool ar=isArabic(cp)||(cp>' '&&!stbtt_FindGlyphIndex(&at(f,false).info,static_cast<int>(cp))&&stbtt_FindGlyphIndex(&at(f,true).info,static_cast<int>(cp)));const float sc=scaleFor(f,size,ar);int g=glyphFor(f,cp,ar);if(prev&&ar==previousArabic)pen+=sc*float(stbtt_GetGlyphKernAdvance(&at(f,ar).info,prev,g));visit(g,pen,ar);int adv=0,bear=0;stbtt_GetGlyphHMetrics(&at(f,ar).info,g,&adv,&bear);pen+=sc*float(adv)+tracking*size;prev=g;previousArabic=ar;}return text.empty()?0:pen-tracking*size;}
}
bool loadFonts() noexcept {if(attempted)return ready;attempted=true;for(unsigned i=0;i<faceCount;++i){char p[160];std::snprintf(p,sizeof(p),"%s/assets/fonts/%s",opennow_app_root(),files[i]);faces[i].data=readFile(p);
#ifdef OPENNOW_HOST_PREVIEW
if(!faces[i].data){std::snprintf(p,sizeof(p),"assets/fonts/%s",files[i]);faces[i].data=readFile(p);}
#endif
if(!faces[i].data||!stbtt_InitFont(&faces[i].info,faces[i].data,stbtt_GetFontOffsetForIndex(faces[i].data,0)))return false;int gap=0;stbtt_GetFontVMetrics(&faces[i].info,&faces[i].ascent,&faces[i].descent,&gap);std::snprintf(p,sizeof(p),"%s/assets/fonts/NotoSansArabic-Regular.ttf",opennow_app_root());arabicFaces[i].data=readFile(p);
#ifdef OPENNOW_HOST_PREVIEW
if(!arabicFaces[i].data){std::snprintf(p,sizeof(p),"assets/fonts/NotoSansArabic-Regular.ttf");arabicFaces[i].data=readFile(p);}
#endif
if(!arabicFaces[i].data||!stbtt_InitFont(&arabicFaces[i].info,arabicFaces[i].data,stbtt_GetFontOffsetForIndex(arabicFaces[i].data,0)))return false;stbtt_GetFontVMetrics(&arabicFaces[i].info,&arabicFaces[i].ascent,&arabicFaces[i].descent,&gap);}ready=true;return true;}
bool fontsLoaded() noexcept{return ready;}
char32_t nextCodepoint(std::string_view text,std::size_t& at) noexcept {
    if(at>=text.size())return 0xFFFD;
    const auto byte=[&](std::size_t i){return static_cast<unsigned char>(text[i]);};
    const unsigned char lead=byte(at);
    const unsigned len=lead<0x80?1:(lead&0xE0)==0xC0?2:(lead&0xF0)==0xE0?3:(lead&0xF8)==0xF0?4:0;
    if(!len||at+len>text.size()){++at;return 0xFFFD;}
    char32_t cp=len==1?lead:len==2?lead&0x1F:len==3?lead&0x0F:lead&0x07;
    for(unsigned i=1;i<len;++i) {
        const unsigned char continuation=byte(at+i);
        if((continuation&0xC0)!=0x80){++at;return 0xFFFD;}
        cp=(cp<<6)|(continuation&0x3F);
    }
    const char32_t minimum=len==1?0:len==2?0x80:len==3?0x800:0x10000;
    if(cp<minimum||(cp>=0xD800&&cp<=0xDFFF)||cp>0x10FFFF){at+=len;return 0xFFFD;}
    at+=len;
    return cp;
}
float ascent(Face f,float size) noexcept{return ready?scaleFor(f,size,false)*float(faces[static_cast<unsigned>(f)].ascent):size*.8f;}
float descent(Face f,float size) noexcept{return ready?-scaleFor(f,size,false)*float(faces[static_cast<unsigned>(f)].descent):size*.2f;}
float textWidth(Face f,float size,std::string_view t,float tracking) noexcept {if(!ready){std::size_t n=0;for(std::size_t i=0;i<t.size();++n)nextCodepoint(t,i);return float(n*6*bitmapScale(size));}return layout(f,size,t,tracking,[](int,float,bool){});}
float drawText(Canvas& c,Face f,float size,float x,float baseline,std::string_view t,Color color,float tracking,unsigned alpha) noexcept {if(!ready){char b[256];auto u=upperFallback(t,b,sizeof(b));unsigned s=bitmapScale(size);c.text(unsigned(std::max(x,0.f)),unsigned(std::max(baseline-7.f*s,0.f)),u,s,color);return float(u.size()*6*s);}return layout(f,size,t,tracking,[&](int g,float pen,bool ar){const Glyph* gl=rasterize(f,size,g,ar);if(gl&&gl->width)c.coverage(int(std::lround(x+pen))+gl->x,int(std::lround(baseline))+gl->y,gl->width,gl->height,arena+gl->offset,gl->width,color,alpha);});}
std::size_t fittingPrefix(Face f,float size,std::string_view t,float maxWidth,float tracking) noexcept {std::size_t best=0;for(std::size_t i=0;i<t.size();){nextCodepoint(t,i);if(textWidth(f,size,t.substr(0,i),tracking)>maxWidth)break;best=i;}return best;}
float drawFitted(Canvas& c,Face f,float size,float x,float baseline,std::string_view t,float maxWidth,Color color,float tracking,unsigned alpha) noexcept {if(textWidth(f,size,t,tracking)<=maxWidth+.5f)return drawText(c,f,size,x,baseline,t,color,tracking,alpha);constexpr std::string_view e="\xE2\x80\xA6";float room=maxWidth-textWidth(f,size,e,tracking);std::size_t cut=fittingPrefix(f,size,t,room,tracking);while(cut&&t[cut-1]==' ')--cut;float w=drawText(c,f,size,x,baseline,t.substr(0,cut),color,tracking,alpha);return w+drawText(c,f,size,x+w+tracking*size,baseline,e,color,tracking,alpha);}
unsigned drawWrapped(Canvas& c,Face f,float size,float x,float top,float lineHeight,std::string_view t,float maxWidth,unsigned maxLines,Color color,unsigned alpha,bool draw) noexcept {float baseline=top+(lineHeight-(ascent(f,size)+descent(f,size)))/2+ascent(f,size);unsigned line=0;while(!t.empty()&&line<maxLines){while(!t.empty()&&t.front()==' ')t.remove_prefix(1);if(t.empty())break;std::size_t take=fittingPrefix(f,size,t,maxWidth);if(take<t.size()){std::size_t sp=t.substr(0,take+1).rfind(' ');if(sp!=std::string_view::npos&&sp>0)take=sp;if(!take){std::size_t n=0;nextCodepoint(t,n);take=n;}}bool last=line+1==maxLines;if(draw){if(last&&take<t.size())drawFitted(c,f,size,x,baseline+line*lineHeight,t,maxWidth,color,0,alpha);else drawText(c,f,size,x,baseline+line*lineHeight,t.substr(0,take),color,0,alpha);}t.remove_prefix(last?t.size():take);++line;}return line;}
}
