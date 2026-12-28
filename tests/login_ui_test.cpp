// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW sign-in flow and catalog publishing checks (host only).
#define main pboxAppMain // the application entry point is not used here
#include "../src/main.cpp"
#undef main
#include <cassert>
#include <filesystem>

namespace {
void frame(ps5::demo::Canvas& c,unsigned buttons,unsigned ms=16) {
    previewButtons=buttons;previewTimeUs+=ms*1000ULL;(void)draw(c);
}
void press(ps5::demo::Canvas& c,unsigned button) {frame(c,button);frame(c,0);}
int taken() {Request request;return takeCommand(request);}

bool scenarios(ps5::demo::Canvas& c) noexcept {
    const auto root=std::filesystem::absolute("build/host-tests/login-profiles");
    std::filesystem::remove_all(root);
    profiles::Store store(root.string());
    std::string id;
    assert(store.create("Tester","1234",id));
    profileStore=&store;refreshProfileCards();
    assert(profileCount==1&&profileCards[0].hasPin);
    previewPad=true;startupIntro.store(true);profileChooser.store(true);profileSelected=0;

    // The start screen waits for a press, and a button held since launch does not count.
    frame(c,PS5_PAD_BUTTON_CROSS);
    for(unsigned i=0;i<20;++i)frame(c,0,1000);
    assert(startupIntro.load());
    press(c,PS5_PAD_BUTTON_CROSS);
    assert(startupIntro.load());
    frame(c,0,700);frame(c,0);
    assert(!startupIntro.load()&&profileChooser.load()&&profileMode==0&&taken()==0);

    press(c,PS5_PAD_BUTTON_CROSS);
    assert(profileMode==1);
    for(unsigned b:{PS5_PAD_BUTTON_LEFT,PS5_PAD_BUTTON_UP,PS5_PAD_BUTTON_RIGHT,PS5_PAD_BUTTON_UP})press(c,b);
    frame(c,0,300);
    assert(profileMode==1&&!profilePin[0]&&!std::strcmp(profileMessage,"Incorrect PIN")&&taken()==0);
    // Circle deletes one digit, then leaves.
    press(c,PS5_PAD_BUTTON_LEFT);press(c,PS5_PAD_BUTTON_CIRCLE);
    assert(profileMode==1&&!profilePin[0]);
    press(c,PS5_PAD_BUTTON_CIRCLE);
    assert(profileMode==0);
    press(c,PS5_PAD_BUTTON_CROSS);
    for(unsigned b:{PS5_PAD_BUTTON_LEFT,PS5_PAD_BUTTON_UP,PS5_PAD_BUTTON_RIGHT,PS5_PAD_BUTTON_DOWN})press(c,b);
    assert(std::strlen(profilePin)==4); // the fourth star is shown first
    frame(c,0,300);
    assert(!profileChooser.load()&&taken()==23);

    // The close button under the picker.
    profileChooser.store(true);welcomePending=false;frame(c,0);
    press(c,PS5_PAD_BUTTON_DOWN);
    assert(profilePowerFocus);
    press(c,PS5_PAD_BUTTON_UP);
    assert(!profilePowerFocus&&taken()==0);
    press(c,PS5_PAD_BUTTON_DOWN);press(c,PS5_PAD_BUTTON_CROSS);
    assert(taken()==10);

    // Publishing copies the games only when a page changed, and keeps the favorite marks.
    static opennow::CloudView source,published_;
    static CatalogMirror mirror;
    source.state=CloudState::catalog;source.count=2;source.revision=1;
    std::snprintf(source.games[0].id,sizeof(source.games[0].id),"10");
    std::snprintf(source.games[1].id,sizeof(source.games[1].id),"11");
    favoriteIds={"11"};
    assert(mirrorCatalog(published_,source,mirror,false)&&published_.games[1].favorite);
    source.queuePosition=7;
    assert(!mirrorCatalog(published_,source,mirror,false)&&published_.queuePosition==7&&published_.games[1].favorite);
    source.count=3;++source.revision;
    std::snprintf(source.games[2].id,sizeof(source.games[2].id),"12");
    assert(mirrorCatalog(published_,source,mirror,false)&&published_.count==3);
    published_.clear();++published_.revision; // overwritten elsewhere: copy again
    assert(mirrorCatalog(published_,source,mirror,false)&&published_.count==3);
    assert(mirrorCatalog(published_,source,mirror,true));

    profileStore=nullptr;
    std::filesystem::remove_all(root);
    std::puts("Sign-in flow and catalog publishing checks passed");
    return false;
}
}
int main() {(void)&pboxAppMain;ps5::demo::run(scenarios,"Sign-in checks");}
