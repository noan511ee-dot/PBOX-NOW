// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW sign-in flow: start screen, user picker and 4-digit passcode.
// Included by tv_ui.cpp inside its anonymous namespace.

constexpr float loginTau=6.2831853f;
constexpr int loginBackWidth=960, loginBackHeight=540;

// Night sky with a soft light beam from the top left and a low haze. It never changes, so it
// is computed once at half size and only copied afterwards.
const std::uint32_t* loginBackground() {
    static std::uint32_t pixels[loginBackWidth*loginBackHeight];
    static bool built=false;
    if(built)return pixels;
    built=true;
    const auto mixf=[](float a,float b,float t){return a+(b-a)*t;};
    for(int y=0;y<loginBackHeight;++y)for(int x=0;x<loginBackWidth;++x) {
        const float u=static_cast<float>(x)/loginBackWidth, v=static_cast<float>(y)/loginBackHeight;
        const float side=std::clamp(v*0.85f+(1.0f-u)*0.45f-0.15f,0.0f,1.0f);
        float r=mixf(9,30,side), g=mixf(14,40,side), b=mixf(24,46,side);
        // Light beam: a few soft rays fanning out from just above the screen.
        const float dx=u*1.7778f-0.20f, dy=v+0.14f;
        const float angle=std::atan2(dy,dx), distance=std::sqrt(dx*dx+dy*dy);
        const auto ray=[&](float centre,float width){const float d=(angle-centre)/width;return std::exp(-d*d);};
        const float beam=(ray(1.02f,0.42f)*0.55f+ray(0.72f,0.07f)*0.30f+ray(1.22f,0.09f)*0.34f+ray(1.55f,0.12f)*0.20f)
                         *std::exp(-distance*1.55f);
        r+=beam*120; g+=beam*205; b+=beam*190;
        const float hx=(u-0.16f)/0.36f, hy=(v-0.87f)/0.085f;
        const float haze=std::exp(-(hx*hx+hy*hy));
        r+=haze*24; g+=haze*48; b+=haze*46;
        // One step of noise hides banding in the dark gradient.
        const float noise=static_cast<float>(((x*73856093U)^(y*19349663U))&255U)/255.0f-0.5f;
        const auto channel=[&](float value){return static_cast<std::uint32_t>(std::clamp(value+noise,0.0f,255.0f));};
        pixels[y*loginBackWidth+x]=0xff000000U|(channel(b)<<16)|(channel(g)<<8)|channel(r);
    }
    return pixels;
}

float loginRandom(unsigned i,unsigned salt) {
    unsigned h=i*2654435761U+salt*2246822519U;
    h^=h>>13;h*=1274126177U;h^=h>>16;
    return static_cast<float>(h&0xffffffU)/16777216.0f;
}

// Drifting bokeh: a wave of small lights across the lower half and a few loose ones above.
void loginParticles(Canvas& c,float t,float strength) {
    constexpr unsigned count=340;
    static const Color tones[4]={rgb(0x7CFFD2),rgb(0xB6FF6A),rgb(0xFFE2A8),rgb(0xE8FFFA)};
    for(unsigned i=0;i<count;++i) {
        const bool loose=i%8==0;
        const float speed=8+loginRandom(i,1)*26;
        const float x=std::fmod(loginRandom(i,2)*2040+t*speed,2040.0f)-60;
        const float spread=(loginRandom(i,3)+loginRandom(i,4)-1.0f);
        const float wave=760-x*0.11f+std::sin(x/310.0f+t*0.22f)*95;
        const float y=loose?loginRandom(i,5)*1080:wave+spread*230+std::sin(t*0.7f+i)*9;
        const float depth=loginRandom(i,6);
        const float radius=depth>0.93f?8+loginRandom(i,7)*8:1.5f+depth*3.4f;
        const float twinkle=0.62f+0.38f*std::sin(t*(0.8f+depth*1.6f)+i*1.7f);
        const float alpha=(depth>0.93f?70.0f:185.0f)*twinkle*strength*(loose?0.55f:1.0f);
        const Color tone=tones[i%4];
        if(radius<6&&depth>0.6f)c.disc(x,y,radius*2.6f,tone,static_cast<unsigned>(alpha*0.12f));
        c.disc(x,y,radius,tone,static_cast<unsigned>(alpha));
    }
}

float loginScene(Canvas& c,const Model& m) {
    if(m.motion)m.motion->keepAlive();
    const float t=m.motion?static_cast<float>(m.motion->seconds()):0.0f;
    c.setOpacity(255);c.setOffset(0,0);
    c.imageDoubled(loginBackground(),loginBackWidth,loginBackHeight);
    loginParticles(c,t,1.0f);
    return t;
}

void loginBadge(Canvas& c,float cx,float cy,float radius,unsigned alpha=255) {
    c.disc(cx,cy,radius+5,rgb(0xE8FFFA),alpha);
    c.imageScaled(cx-radius,cy-radius,radius*2,radius*2,pboxLogoPixels,180,180,radius,alpha);
}

void startScreen(Canvas& c,const Model& m) {
    const float t=loginScene(c,m);
    const float leave=std::clamp(m.introLeave,0.0f,1.0f);
    const float appear=std::clamp((t-0.15f)*1.6f,0.0f,1.0f);
    const float fade=appear*(1.0f-std::clamp((leave-0.35f)/0.65f,0.0f,1.0f));
    constexpr float cx=960, cy=560, radius=74;
    // A ring closes in on the badge every few seconds; after the press it bursts outwards.
    const float beat=std::fmod(t,2.6f)/2.6f;
    if(leave<=0&&beat<0.55f) {
        const float p=beat/0.55f;
        const unsigned a=static_cast<unsigned>(225*std::sin(p*3.14159f)*appear);
        c.ring(cx,cy,radius+70-52*p,4,rgb(0xE8FFFA),a);
        c.ring(cx,cy,radius+88-62*p,2,rgb(0x7CFFD2),a/2);
        c.disc(cx,cy,radius+44,rgb(0x7CFFD2),a/10);
    }
    if(leave>0) {
        const unsigned a=static_cast<unsigned>(235*(1.0f-leave));
        c.ring(cx,cy,radius+18+260*leave,5,rgb(0xE8FFFA),a);
        c.ring(cx,cy,radius+10+170*leave,3,rgb(0x7CFFD2),a);
        c.disc(cx,cy,radius+34+90*leave,rgb(0x7CFFD2),a/8);
    }
    loginBadge(c,cx,cy,radius,static_cast<unsigned>(255*fade));
    const float breathe=0.72f+0.28f*std::sin(t*2.2f);
    c.setOpacity(static_cast<unsigned>(255*fade*breathe));
    char prompt[160];
    std::snprintf(prompt,sizeof(prompt),m.arabic?"اضغط زر %s في يد التحكم":"Press the %s button on your controller.",
#ifdef OPENNOW_PS4
        confirmName()
#else
        "Cross"
#endif
        );
    labelCenter(c,Face::semibold,28,960,260,prompt,face);
    c.setOpacity(static_cast<unsigned>(255*fade));
    labelCenter(c,Face::black,30,960,690,"PBOX-NOW",face,0.12f);
    c.setOpacity(255);
}

void controllerIcon(Canvas& c,float cx,float cy,Color color) {
    c.roundRect(cx-22,cy-11,44,22,10,color);
    c.disc(cx-17,cy+7,9,color);c.disc(cx+17,cy+7,9,color);
    const Color ink=rgb(0x1A2428);
    c.rectangle(static_cast<unsigned>(cx-15),static_cast<unsigned>(cy-1),10,3,ink);
    c.rectangle(static_cast<unsigned>(cx-11),static_cast<unsigned>(cy-5),3,10,ink);
    c.disc(cx+9,cy+1,2.6f,ink);c.disc(cx+15,cy-4,2.6f,ink);
}

Color avatarTone(const char* id) {
    static const Color tones[6]={rgb(0x1F8F6B),rgb(0x2E6FB8),rgb(0x6D5BC4),rgb(0xA65487),rgb(0xB0703A),rgb(0x4E8F2F)};
    unsigned h=2166136261U;
    for(const char* p=id;p&&*p;++p)h=(h^static_cast<unsigned char>(*p))*16777619U;
    return tones[h%6];
}

// The first letter of the name, whole UTF-8 sequence (Arabic names included).
void firstLetter(const char* name,char (&out)[8]) {
    out[0]=0;
    if(!name||!*name)return;
    std::size_t at=0;
    (void)nextCodepoint(name,at);
    if(at>=sizeof(out))at=1;
    std::memcpy(out,name,at);out[at]=0;
    if(at==1&&out[0]>='a'&&out[0]<='z')out[0]=static_cast<char>(out[0]-32);
}

void avatar(Canvas& c,const ProfileCard& card,float cx,float cy,float radius) {
    const Color tone=avatarTone(card.id);
    c.disc(cx,cy,radius,tone);
    c.disc(cx-radius*0.18f,cy-radius*0.24f,radius*0.66f,face,22);
    c.disc(cx-radius*0.28f,cy-radius*0.36f,radius*0.36f,face,20);
    char initial[8];firstLetter(card.name,initial);
    labelCenter(c,Face::black,std::round(radius*0.86f),cx,cy,initial,face);
}

void powerButton(Canvas& c,float cx,float cy,bool focused) {
    if(focused){c.ring(cx,cy,45,3,face);c.disc(cx,cy,40,face,70);}
    else c.disc(cx,cy,34,face,28);
    constexpr float r=16;
    // A ring with a gap at the top, and the stem through it.
    for(int step=0;step<40;++step) {
        const float a0=-loginTau/4+0.62f+(loginTau-1.24f)*step/40.0f, a1=-loginTau/4+0.62f+(loginTau-1.24f)*(step+1)/40.0f;
        c.line(cx+std::cos(a0)*r,cy+std::sin(a0)*r,cx+std::cos(a1)*r,cy+std::sin(a1)*r,3.4f,face);
    }
    c.line(cx,cy-20,cx,cy-3,3.4f,face);
}

void userPicker(Canvas& c,const Model& m,float in) {
    const bool ar=m.arabic;
    c.setOpacity(alphaOf(in));c.setOffset(0,18*(1-in));
    labelCenter(c,Face::semibold,48,960,178,ar?"مرحبا بعودتك إلى PBOX-NOW":"Welcome Back to PBOX-NOW",face);
    labelCenter(c,Face::semibold,23,960,244,ar?"من يستخدم يد التحكم؟":"Who’s using this controller?",muted);
    if(m.clock&&*m.clock)labelRight(c,Face::semibold,26,1848,66,m.clock,face);

    // Visual order: Add User, then the profiles; the selected entry stays in the middle.
    const unsigned count=std::min(m.profileCount,16U);
    const bool canAdd=count<16;
    const unsigned selected=std::min(m.profileSelected,canAdd?count:(count?count-1:0));
    const int at=selected==count&&canAdd?0:static_cast<int>(selected)+(canAdd?1:0);
    const float scroll=follow(m,motionKey(loginAnim,1),static_cast<float>(at),18,0.001f);
    const int entries=static_cast<int>(count)+(canAdd?1:0);
    constexpr float cy=534, pitch=340;
    for(int i=0;i<entries;++i) {
        const float cx=960+(static_cast<float>(i)-scroll)*pitch;
        if(cx<-200||cx>2120)continue;
        const bool add=canAdd&&i==0;
        const unsigned index=add?count:static_cast<unsigned>(i-(canAdd?1:0));
        const bool focused=index==selected&&!m.powerFocus;
        const float grow=std::clamp(1.0f-std::abs(static_cast<float>(i)-scroll),0.0f,1.0f);
        const float radius=102+36*grow;
        if(focused){c.ring(cx,cy,radius+10,3,face);c.ring(cx,cy,radius+17,2,accent,90);}
        if(add) {
            c.disc(cx,cy,radius,face,32);
            c.roundRect(cx-25,cy-3,50,6,3,face);c.roundRect(cx-3,cy-25,6,50,3,face);
            labelCenter(c,Face::semibold,22,cx,cy+185,ar?"إضافة مستخدم":"Add User",focused?face:muted);
        } else {
            avatar(c,m.profileCards[index],cx,cy,radius);
            fitted(c,Face::semibold,23,cx-std::min(300.0f,measureText(Face::semibold,23,m.profileCards[index].name))/2,
                   cy+185,m.profileCards[index].name,300,focused?face:muted);
            if(focused) {
                controllerIcon(c,cx,cy-radius-42,face);
                const char* options=ar?"خيارات":"Options";
                const float w=glyphWidth(Glyph::options,26)+10+measureText(Face::semibold,19,options);
                const float x=cx-w/2+glyph(c,Glyph::options,cx-w/2,cy+232,26)+10;
                label(c,Face::semibold,19,x,cy+232,options,face);
                if(m.profileCards[index].hasPin)labelCenter(c,Face::semibold,15,cx,cy+270,ar?"محمي برمز دخول":"Passcode protected",dim);
            }
        }
    }
    powerButton(c,960,972,m.powerFocus);
    if(m.powerFocus)labelCenter(c,Face::semibold,18,960,1040,ar?"إغلاق التطبيق":"Close PBOX-NOW",face);
    const char* select=ar?"اختيار":"Select";
    const float textWidthValue=measureText(Face::semibold,20,select);
    const float x=1848-textWidthValue-40;
    glyph(c,Glyph::cross,x,1020,28);
    label(c,Face::semibold,20,x+40,1020,select,face);
}

enum class PadKey { left, up, right, down, r1, r2, l1, l2, triangle, square };

void keypadGlyph(Canvas& c,PadKey key,float cx,float cy) {
    const Color fill=rgb(0xC9D3D0), ink=rgb(0x10181B);
    if(key==PadKey::triangle){glyph(c,Glyph::triangle,cx-15,cy,30,fill,ink);return;}
    if(key==PadKey::square){glyph(c,Glyph::square,cx-15,cy,30,fill,ink);return;}
    c.roundRect(cx-18,cy-13,36,26,6,fill);
    if(key==PadKey::r1||key==PadKey::r2||key==PadKey::l1||key==PadKey::l2) {
        labelCenter(c,Face::black,14,cx,cy,key==PadKey::r1?"R1":key==PadKey::r2?"R2":key==PadKey::l1?"L1":"L2",ink);
        return;
    }
    const float dx=key==PadKey::left?-1.0f:key==PadKey::right?1.0f:0.0f;
    const float dy=key==PadKey::up?-1.0f:key==PadKey::down?1.0f:0.0f;
    const float p[]={cx+dx*8,cy+dy*7,cx-dx*5-dy*8,cy-dy*4-dx*7,cx-dx*5+dy*8,cy-dy*4+dx*7};
    c.polygon(p,3,ink);
}

void passcodeScreen(Canvas& c,const Model& m,float in) {
    const bool ar=m.arabic, unlock=m.profileMode==1;
    c.setOpacity(alphaOf(in));c.setOffset(24*(1-in),0);
    const char* title=unlock?(ar?"أدخل رمز دخول PBOX-NOW":"Enter Your PBOX-NOW Passcode"):
                             (ar?"عيّن رمز دخول من 4 أرقام":"Set a 4-Digit Passcode");
    if(ar)labelRight(c,Face::semibold,44,1824,112,title,face);
    else label(c,Face::semibold,44,96,112,title,face);
    if(m.profileCards&&m.profileSelected<m.profileCount) {
        avatar(c,m.profileCards[m.profileSelected],660,500,126);
        const char* name=m.profileCards[m.profileSelected].name;
        fitted(c,Face::semibold,22,660-std::min(300.0f,measureText(Face::semibold,22,name))/2,666,name,300,face);
    }
    constexpr float left=954, pitch=108, slotY=452;
    for(unsigned i=0;i<4;++i) {
        const float x=left+i*pitch;
        const bool current=i==m.profilePinLength;
        if(current){c.roundRect(x,slotY-40,96,76,4,face,34);c.roundRectStroke(x,slotY-40,96,76,4,2,face,220);}
        c.rectangle(static_cast<unsigned>(x),static_cast<unsigned>(slotY+36),96,2,current?face:dim);
        if(i<m.profilePinLength) {
            const float px=x+48,py=slotY;
            for(int arm=0;arm<3;++arm) {
                const float a=loginTau/4+arm*loginTau/6;
                c.line(px-std::cos(a)*11,py-std::sin(a)*11,px+std::cos(a)*11,py+std::sin(a)*11,4,face);
            }
        }
    }
    c.roundRect(left,510,420,336,6,rgb(0x0A0F14),170);
    static constexpr PadKey keys[10]={PadKey::left,PadKey::up,PadKey::right,PadKey::down,PadKey::r1,
                                      PadKey::r2,PadKey::l1,PadKey::l2,PadKey::triangle,PadKey::square};
    for(unsigned i=0;i<10;++i) {
        const float x=left+78+(i<9?static_cast<float>(i%3):1.0f)*124;
        const float y=558+static_cast<float>(i<9?i/3:3)*80;
        const char digit[2]{static_cast<char>(i<9?'1'+i:'0'),0};
        labelRight(c,Face::extrabold,27,x,y,digit,face);
        keypadGlyph(c,keys[i],x+38,y);
    }
    // Circle (or Cross on Circle-confirm consoles) deletes, and leaves when empty.
    const char* back=m.profilePinLength?(ar?"حذف":"Delete"):(ar?"رجوع":"Back");
    const float x=1848-measureText(Face::semibold,20,back)-40;
    glyph(c,Glyph::circle,x,1020,28);
    label(c,Face::semibold,20,x+40,1020,back,face);
}

void userOptions(Canvas& c,const Model& m,float in) {
    const bool ar=m.arabic;
    c.setOpacity(alphaOf(in));c.setOffset(0,18*(1-in));
    if(!m.profileCards||m.profileSelected>=m.profileCount)return;
    const ProfileCard& card=m.profileCards[m.profileSelected];
    avatar(c,card,960,208,82);
    fitted(c,Face::semibold,36,960-std::min(600.0f,measureText(Face::semibold,36,card.name))/2,336,card.name,600,face);
    if(m.profileMode==4) {
        labelCenter(c,Face::extrabold,30,960,500,ar?"حذف هذا المستخدم وكل بياناته؟":"Delete this user and all of its data?",face);
        const Hint hints[]={{Glyph::cross,ar?"تأكيد":"Delete"},{Glyph::circle,ar?"إلغاء":"Cancel"}};
        hintRow(c,hints,2,960-hintRowWidth(hints,2,48)/2,620,48);
        return;
    }
    static constexpr const char* en[]={"Set / change passcode","Remove passcode","Rename user","Delete user"};
    static constexpr const char* arabic[]={"تعيين أو تغيير رمز الدخول","إزالة رمز الدخول","إعادة تسمية المستخدم","حذف المستخدم"};
    const unsigned count=card.hasPin?4:3;
    for(unsigned i=0;i<count;++i) {
        const unsigned index=card.hasPin?i:(i==0?0:i+1);
        const float y=410+i*94;
        const bool selected=i==m.profileOption;
        c.roundRect(660,y,600,74,12,selected?face:rgb(0x0A0F14),selected?255:170);
        labelCenter(c,Face::bold,23,960,y+37,ar?arabic[index]:en[index],selected?faceText:face);
    }
    const Hint hints[]={{Glyph::cross,ar?"اختيار":"Select"},{Glyph::circle,ar?"رجوع":"Back"}};
    hintRow(c,hints,2,960-hintRowWidth(hints,2,48)/2,1020,48);
}

void profileScreen(Canvas& c,const Model& m) {
    loginScene(c,m);
    // Each step of the flow fades in on top of the moving background.
    const unsigned step=m.profileMode==1||m.profileMode==3?1U:m.profileMode==0?0U:2U;
    const float in=reveal(m,motionKey(loginAnim,2,step),9);
    if(step==0)userPicker(c,m,in);
    else if(step==1)passcodeScreen(c,m,in);
    else userOptions(c,m,in);
    c.setOpacity(alphaOf(in));c.setOffset(0,0);
    if(m.profileMessage&&*m.profileMessage)labelCenter(c,Face::semibold,20,960,step==0?892:906,tr(m,m.profileMessage),coral);
    c.setOpacity(255);
}
