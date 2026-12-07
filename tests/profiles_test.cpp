// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/profiles.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

int main(){
    using profiles::Store;
    assert(Store::validId("0123456789abcdef0123456789abcdef"));
    assert(!Store::validId("../0123456789abcdef0123456789abcd"));
    assert(!Store::validId("0123456789ABCDEF0123456789ABCDEF"));
    assert(Store::validName("Player One"));assert(!Store::validName("../escape"));assert(!Store::validName("bad\tname"));
    char tmp[]="/tmp/pbox-profiles-test-XXXXXX";assert(::mkdtemp(tmp));
    const std::string root=std::string(tmp)+"/data/pbox-now/profiles";Store store(root);
    std::string first,second;assert(store.create("Alice","1234",first));assert(Store::validId(first));
    assert(store.create("Guest","",second));assert(first!=second);
    assert(store.rememberSelection(second));
    Store reopened(root);std::string selected;
    assert(reopened.lastSelection(selected)&&selected==second);
    assert(!reopened.rememberSelection("0123456789abcdef0123456789abcdef"));
    struct stat st{};assert(::stat(root.c_str(),&st)==0&&(st.st_mode&0777)==0700);
    assert(::stat((root+"/index").c_str(),&st)==0&&(st.st_mode&0777)==0600);
    for(const char* f:{"account.bin","settings.bin","session.bin","recent.bin","favorites.bin"})assert(::stat((root+"/"+first+"/"+f).c_str(),&st)==0&&(st.st_mode&0777)==0600);
    assert(store.verifyPin(first,"1234"));assert(!store.verifyPin(first,"4321"));assert(!store.verifyPin(first,"1x34"));
    assert(store.verifyPin(second,"0000"));assert(!store.verifyPin("../"+first,"1234"));
    assert(store.setPin(second,"9876"));assert(store.verifyPin(second,"9876"));assert(!store.verifyPin(second,"0000"));
    assert(store.setPin(second,""));assert(store.verifyPin(second,"0000"));
    std::vector<profiles::Entry> entries;assert(store.list(entries)&&entries.size()==2&&entries[0].name=="Alice"&&entries[0].hasPin&&!entries[1].hasPin);
    assert(store.rename(first,"Alicia"));assert(store.list(entries)&&entries[0].name=="Alicia");assert(store.verifyPin(first,"1234"));
    // Separate random salts mean identical PINs have distinct stored verifiers.
    std::string third;assert(store.create("Other","1234",third));
    FILE* mf=std::fopen((root+"/index").c_str(),"rb");assert(mf);std::string manifest;for(int c;(c=std::fgetc(mf))!=EOF;)manifest.push_back(static_cast<char>(c));assert(std::fclose(mf)==0);
    auto saltFor=[&](const std::string&id){auto p=manifest.find(id+"\t");assert(p!=std::string::npos);p=manifest.find('\t',p)+1;p=manifest.find('\t',p)+1;p=manifest.find('\t',p)+1;return manifest.substr(p,32);};
    assert(saltFor(first)!=saltFor(third));
    assert(!store.create("../bad","",third));assert(store.remove(second));assert(!store.remove("../../etc"));assert(store.list(entries)&&entries.size()==2);
    assert(!reopened.lastSelection(selected)); // Removed IDs are not restored on the next launch.
    const std::string badroot=std::string(tmp)+"/link";assert(::symlink("/tmp",badroot.c_str())==0);Store unsafe(badroot+"/profiles");assert(!unsafe.list(entries));
    // Existing profile directory symlink must never be followed or removed.
    const std::string profileDir=root+"/"+first, backup=profileDir+".saved";
    assert(::rename(profileDir.c_str(),backup.c_str())==0);
    assert(::symlink("/tmp",profileDir.c_str())==0);
    assert(!store.verifyPin(first,"1234"));assert(!store.remove(first));
    assert(::unlink(profileDir.c_str())==0);assert(::rename(backup.c_str(),profileDir.c_str())==0);
    return 0;
}
