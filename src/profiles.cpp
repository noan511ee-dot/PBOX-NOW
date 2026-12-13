// SPDX-License-Identifier: GPL-3.0-or-later
#include "profiles.hpp"
#include "random.hpp"

#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace profiles {
namespace {
constexpr const char* kFiles[] = {"account.bin", "settings.bin", "session.bin", "recent.bin", "favorites.bin"};
constexpr unsigned kIterations = kPbkdf2Iterations;
using Salt = std::array<unsigned char,kSaltBytes>;
using Hash = std::array<unsigned char,kHashBytes>;

bool ensureDir(const std::string& path, mode_t mode) {
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) return S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode);
    if(errno != ENOENT || ::mkdir(path.c_str(),mode)!=0) return false;
    return true;
}
bool safeRoot(const std::string& root) {
    if(root.size()<2 || root.front()!='/' || root.back()=='/') return false;
    std::string part;
    for(size_t i=1;i<=root.size();++i) {
        if(i<root.size() && root[i]!='/') { part+=root[i]; continue; }
        if(part.empty() || part==".") { part.clear(); continue; }
        if(part=="..") return false;
        const std::string current=root.substr(0,i);
        struct stat st{};
        if(::lstat(current.c_str(),&st)!=0) { if(errno!=ENOENT || !ensureDir(current,i==root.size()?0700:0755)) return false; }
        else if(!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) return false;
        if(i==root.size() && ::chmod(current.c_str(),0700)!=0) return false;
        part.clear();
    }
    return true;
}
bool writeAll(int fd,const void* data,size_t size) {
    auto p=static_cast<const char*>(data);
    while(size) { const ssize_t n=::write(fd,p,size); if(n<0&&errno==EINTR)continue; if(n<=0)return false; p+=n;size-=static_cast<size_t>(n); }
    return true;
}
bool atomicWrite(const std::string& path,const std::string& contents) {
    const std::string tmp=path+".tmp";
    int fd=::open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0 && errno==EEXIST) { struct stat st{}; if(::lstat(tmp.c_str(),&st)!=0||!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode)||::unlink(tmp.c_str())!=0)return false; fd=::open(tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600); }
    if(fd<0)return false;
    bool ok=::fchmod(fd,0600)==0&&writeAll(fd,contents.data(),contents.size())&&::fsync(fd)==0;
    if(::close(fd)!=0)ok=false;
    if(!ok||::rename(tmp.c_str(),path.c_str())!=0){::unlink(tmp.c_str());return false;}
    const auto slash=path.find_last_of('/'); const std::string dir=slash==0?"/":path.substr(0,slash);
    fd=::open(dir.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return false;
    ok=::fsync(fd)==0;
    if(::close(fd)!=0)ok=false;
    return ok;
}
bool randomBytes(unsigned char* out,size_t n) {
    return opennow::randomBytes(out,n);
}
bool derive(const std::string& pin,const Salt& salt,Hash& hash) {
    const auto* md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256); if(!md)return false;
    mbedtls_md_context_t context; mbedtls_md_init(&context);
    int rc=mbedtls_md_setup(&context,md,1);
    if(rc==0) rc=mbedtls_pkcs5_pbkdf2_hmac(&context,reinterpret_cast<const unsigned char*>(pin.data()),pin.size(),salt.data(),salt.size(),kIterations,hash.size(),hash.data());
    mbedtls_md_free(&context);
    return rc==0;
}
std::string hex(const unsigned char* p,size_t n){static const char h[]="0123456789abcdef";std::string s;for(size_t i=0;i<n;++i){s+=h[p[i]>>4];s+=h[p[i]&15];}return s;}
bool unhex(const std::string& s,unsigned char* out,size_t n){if(s.size()!=2*n)return false;for(size_t i=0;i<n;++i){auto cv=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};int a=cv(s[2*i]),b=cv(s[2*i+1]);if(a<0||b<0)return false;out[i]=static_cast<unsigned char>((a<<4)|b);}return true;}
struct Record { std::string id,name; bool pin=false; Salt salt{}; Hash hash{}; };
std::string manifestPath(const std::string& root){return root+"/index";}
bool readManifest(const std::string& root,std::vector<Record>& out) {
    const std::string path=manifestPath(root); struct stat st{};
    if(::lstat(path.c_str(),&st)!=0)return errno==ENOENT;
    if(!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode)||(st.st_mode&0777)!=0600)return false;
    int fd=::open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC); if(fd<0)return false;
    std::string data; char buf[1024]; ssize_t n; while((n=::read(fd,buf,sizeof(buf)))>0){if(data.size()+static_cast<size_t>(n)>1024*1024){::close(fd);return false;}data.append(buf,n);} bool ok=n==0&&::close(fd)==0;if(!ok)return false;
    size_t pos=0; while(pos<data.size()){size_t end=data.find('\n',pos);if(end==std::string::npos)return false; std::string line=data.substr(pos,end-pos);pos=end+1;if(line.empty())continue;
        size_t a=line.find('\t'),b=a==std::string::npos?a:line.find('\t',a+1),c=b==std::string::npos?b:line.find('\t',b+1),d=c==std::string::npos?c:line.find('\t',c+1);
        if(a==std::string::npos||b==std::string::npos||c==std::string::npos||d==std::string::npos||line.find('\t',d+1)!=std::string::npos)return false;
        Record r; r.id=line.substr(0,a);r.name=line.substr(a+1,b-a-1);const std::string flag=line.substr(b+1,c-b-1);
        if(!Store::validId(r.id)||!Store::validName(r.name)||(flag!="0"&&flag!="1"))return false;
        r.pin=flag=="1"; if(r.pin&&(!unhex(line.substr(c+1,d-c-1),r.salt.data(),r.salt.size())||!unhex(line.substr(d+1),r.hash.data(),r.hash.size())))return false;
        if(!r.pin&&(d+1!=line.size()))return false;
        if(std::find_if(out.begin(),out.end(),[&](const Record& x){return x.id==r.id;})!=out.end())return false;
        out.push_back(r);
    }return true;
}
bool saveManifest(const std::string& root,const std::vector<Record>& records){std::string s;for(const auto&r:records){s+=r.id+'\t'+r.name+'\t'+(r.pin?"1":"0")+'\t';if(r.pin)s+=hex(r.salt.data(),r.salt.size())+'\t'+hex(r.hash.data(),r.hash.size());else s+='\t';s+='\n';}return atomicWrite(manifestPath(root),s);}
std::string profilePath(const std::string& root,const std::string&id){return root+"/"+id;}
bool safeProfileDir(const std::string& root,const std::string& id) {
    struct stat st{};
    const std::string path=profilePath(root,id);
    return ::lstat(path.c_str(),&st)==0 && S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode) &&
           (st.st_mode&0777)==0700;
}
}
Store::Store(std::string root):root_(std::move(root)){}
bool Store::validId(const std::string& s){if(s.size()!=32)return false;for(unsigned char c:s)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;return true;}
bool Store::validName(const std::string& s){if(s.empty()||s.size()>64)return false;for(unsigned char c:s)if(c<0x20||c==0x7f||c=='\t'||c=='\n'||c=='\\'||c=='/')return false;return true;}
bool Store::list(std::vector<Entry>& result)const{if(!safeRoot(root_))return false;std::vector<Record> records;if(!readManifest(root_,records))return false;result.clear();for(auto&r:records)result.push_back({r.id,r.name,r.pin});return true;}
bool Store::create(const std::string& name,const std::string& pin,std::string& id){if(!validName(name)||(!pin.empty()&&(pin.size()!=4||!std::all_of(pin.begin(),pin.end(),[](char c){return c>='0'&&c<='9';})))||!safeRoot(root_))return false;std::vector<Record> rs;if(!readManifest(root_,rs))return false;Record r;r.name=name;r.pin=!pin.empty();if(r.pin&&(!randomBytes(r.salt.data(),r.salt.size())||!derive(pin,r.salt,r.hash)))return false;
    unsigned char bytes[16];bool made=false;for(int tries=0;tries<8&&!made;++tries){if(!randomBytes(bytes,sizeof(bytes)))return false;r.id=hex(bytes,sizeof(bytes));std::string path=profilePath(root_,r.id);if(::mkdir(path.c_str(),0700)==0)made=true;else if(errno!=EEXIST)return false;}if(!made)return false;
    bool ok=::chmod(profilePath(root_,r.id).c_str(),0700)==0;for(const char* f:kFiles){std::string p=profilePath(root_,r.id)+"/"+f;int fd=::open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0){ok=false;break;}if(::fchmod(fd,0600)!=0||::fsync(fd)!=0)ok=false;if(::close(fd)!=0)ok=false;if(!ok)break;}if(!ok){for(const char*f:kFiles)::unlink((profilePath(root_,r.id)+"/"+f).c_str());::rmdir(profilePath(root_,r.id).c_str());return false;}
    rs.push_back(r);if(!saveManifest(root_,rs)){for(const char*f:kFiles)::unlink((profilePath(root_,r.id)+"/"+f).c_str());::rmdir(profilePath(root_,r.id).c_str());return false;}id=r.id;return true;}
bool Store::rename(const std::string&id,const std::string&name){if(!validId(id)||!validName(name)||!safeRoot(root_))return false;std::vector<Record> rs;if(!readManifest(root_,rs))return false;auto i=std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==id;});if(i==rs.end())return false;i->name=name;return saveManifest(root_,rs);}
bool Store::setPin(const std::string&id,const std::string&pin){if(!validId(id)||(!pin.empty()&&(pin.size()!=4||!std::all_of(pin.begin(),pin.end(),[](char c){return c>='0'&&c<='9';})))||!safeRoot(root_)||!safeProfileDir(root_,id))return false;std::vector<Record> rs;if(!readManifest(root_,rs))return false;auto i=std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==id;});if(i==rs.end())return false;if(pin.empty()){i->pin=false;i->salt.fill(0);i->hash.fill(0);}else{i->pin=true;if(!randomBytes(i->salt.data(),i->salt.size())||!derive(pin,i->salt,i->hash))return false;}return saveManifest(root_,rs);}
bool Store::rememberSelection(const std::string&id){if(!validId(id)||!safeRoot(root_))return false;std::vector<Record> rs;if(!readManifest(root_,rs)||std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==id;})==rs.end()||!safeProfileDir(root_,id))return false;return atomicWrite(root_+"/last-selected",id+"\n");}
bool Store::lastSelection(std::string&id)const{if(!safeRoot(root_))return false;const std::string path=root_+"/last-selected";struct stat st{};if(::lstat(path.c_str(),&st)!=0||!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode)||(st.st_mode&0777)!=0600)return false;int fd=::open(path.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0)return false;char data[34]{};std::size_t used=0;while(used<sizeof(data)){const ssize_t n=::read(fd,data+used,sizeof(data)-used);if(n<0&&errno==EINTR)continue;if(n<0){::close(fd);return false;}if(n==0)break;used+=static_cast<std::size_t>(n);}const bool closed=::close(fd)==0;if(!closed||used!=33||data[32]!='\n')return false;std::string candidate(data,32);if(!validId(candidate))return false;std::vector<Record> rs;if(!readManifest(root_,rs)||std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==candidate;})==rs.end()||!safeProfileDir(root_,candidate))return false;id=std::move(candidate);return true;}
bool Store::remove(const std::string&id){if(!validId(id)||!safeRoot(root_))return false;std::vector<Record> rs;if(!readManifest(root_,rs)||rs.size()<=1)return false;auto i=std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==id;});if(i==rs.end())return false;std::string dir=profilePath(root_,id);struct stat st{};if(::lstat(dir.c_str(),&st)!=0||!S_ISDIR(st.st_mode)||S_ISLNK(st.st_mode))return false;for(const char*f:kFiles){std::string p=dir+"/"+f;if(::lstat(p.c_str(),&st)!=0||!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode)||::unlink(p.c_str())!=0)return false;}::unlink((dir+"/welcome-seen").c_str());if(::rmdir(dir.c_str())!=0)return false;rs.erase(i);return saveManifest(root_,rs);}
bool Store::hasSeenWelcome(const std::string&id)const{if(!validId(id)||!safeRoot(root_)||!safeProfileDir(root_,id))return false;struct stat st{};const std::string path=profilePath(root_,id)+"/welcome-seen";return ::lstat(path.c_str(),&st)==0&&S_ISREG(st.st_mode)&&!S_ISLNK(st.st_mode);}
bool Store::markWelcomeSeen(const std::string&id){if(!validId(id)||!safeRoot(root_)||!safeProfileDir(root_,id))return false;return atomicWrite(profilePath(root_,id)+"/welcome-seen","1\n");}
bool Store::verifyPin(const std::string&id,const std::string&pin)const{if(!validId(id)||pin.size()!=4||!std::all_of(pin.begin(),pin.end(),[](char c){return c>='0'&&c<='9';})||!safeRoot(root_)||!safeProfileDir(root_,id))return false;std::vector<Record>rs;if(!readManifest(root_,rs))return false;auto i=std::find_if(rs.begin(),rs.end(),[&](const Record&r){return r.id==id;});if(i==rs.end())return false;if(!i->pin)return true;Hash actual{};if(!derive(pin,i->salt,actual))return false;unsigned char diff=0;for(size_t n=0;n<actual.size();++n)diff|=actual[n]^i->hash[n];return diff==0;}
} // namespace profiles
