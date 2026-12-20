#pragma once
#include "gt2formats/generated_world.h"
#include "gt2vfs/inflate.h"
#include <future>
#include <atomic>
#include <fstream>
#include <chrono>
#include <vector>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"bcrypt.lib")
#elif defined(__ANDROID__)
#include "android_host.h"
#include <jni.h>
#endif

namespace gt2game::packs {
namespace fs = std::filesystem;
struct Pack { const char* mode; const char* sha; uint64_t bytes; unsigned files; };
inline constexpr Pack arcade{"arcade","265b8eb87e8c89c7c90073714803c7addafb4174bdcf8c6a3b4cf4ce1d24a985",1319644059,23107};
inline constexpr Pack simulation{"simulation","743d84df7b461b2fb91fceba2d69dbcbfe4c3f5d1e8e5fbcfb30926a87b585cd",1324295140,23119};
inline std::atomic<int> progress{0}, current{0};
inline void Check(bool ok,const char* error) { if(!ok) throw std::runtime_error(error); }

#ifdef _WIN32
struct Http {
    HINTERNET h;
    explicit Http(HINTERNET value):h(value) { Check(h!=nullptr,"Cannot connect to GitHub."); }
    ~Http(){ WinHttpCloseHandle(h); }
};
struct Digest {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    ~Digest(){ if(hash)BCryptDestroyHash(hash); if(alg)BCryptCloseAlgorithmProvider(alg,0); }
};
inline void Fetch(const Pack& pack,const std::string& url,const fs::path& zip) {
    Http session(WinHttpOpen(L"GT2 HD packs",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0));
    WinHttpSetTimeouts(session.h,15000,20000,30000,30000);
    Http server(WinHttpConnect(session.h,L"github.com",443,0));
    const std::wstring path(url.begin()+url.find('/',8),url.end());
    Http request(WinHttpOpenRequest(server.h,L"GET",path.c_str(),nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE));
    Check(WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0) && WinHttpReceiveResponse(request.h,nullptr),
          "Download failed. Check your connection.");
    DWORD code=0,len=sizeof(code);
    Check(WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&len,nullptr)
          && code==200,"GitHub download unavailable.");
    Digest d;
    Check(BCryptOpenAlgorithmProvider(&d.alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0 &&
          BCryptCreateHash(d.alg,&d.hash,nullptr,0,nullptr,0,0)==0,"Cannot start SHA-256.");
    std::ofstream out(zip,std::ios::binary);
    std::vector<unsigned char> buf(256*1024);
    uint64_t total=0;
    for(;;) {
        DWORD n=0;
        Check(WinHttpReadData(request.h,buf.data(),DWORD(buf.size()),&n)!=0,"Download interrupted.");
        if(!n)break;
        total+=n;
        Check(total<=pack.bytes && BCryptHashData(d.hash,buf.data(),n,0)==0,"Invalid download.");
        out.write(reinterpret_cast<char*>(buf.data()),n);
        Check(out.good(),"Cannot write download.");
        progress=int(total*100/pack.bytes);
    }
    out.close();
    unsigned char bytes[32];
    Check(out.good() && total==pack.bytes && BCryptFinishHash(d.hash,bytes,32,0)==0,"Incomplete download.");
    std::string hex;
    for(auto b:bytes) { hex+="0123456789abcdef"[b>>4]; hex+="0123456789abcdef"[b&15]; }
    Check(hex==pack.sha,"SHA-256 mismatch. Retry download.");
}
#elif defined(__ANDROID__)
inline void Fetch(const Pack& pack,const std::string& url,const fs::path& zip) {
    auto vm=static_cast<JavaVM*>(android::JavaVm());
    auto activity=static_cast<jobject>(android::Activity());
    JNIEnv* env=nullptr;
    Check(vm && activity && vm->AttachCurrentThread(&env,nullptr)==JNI_OK,"Android download unavailable.");
    auto cls=env->GetObjectClass(activity);
    auto method=cls?env->GetStaticMethodID(cls,"downloadPack","(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;J)Z"):nullptr;
    bool ok=method && env->CallStaticBooleanMethod(cls,method,env->NewStringUTF(url.c_str()),
        env->NewStringUTF(zip.string().c_str()),env->NewStringUTF(pack.sha),jlong(pack.bytes));
    if(env->ExceptionCheck()){env->ExceptionClear();ok=false;}
    vm->DetachCurrentThread();
    Check(ok,"Download or SHA-256 check failed. Retry.");
}
#else
inline void Fetch(const Pack&,const std::string&,const fs::path&) { throw std::runtime_error("Unsupported platform."); }
#endif

// Only the two pinned v1.0.0 archives. Their local records contain sizes (no descriptors or ZIP64).
inline void Extract(const Pack& pack,const fs::path& zip,const fs::path& stage) {
    std::ifstream in(zip,std::ios::binary);
    in.exceptions(std::ios::failbit|std::ios::badbit);
    auto read=[&](void* dst,size_t n){in.read(static_cast<char*>(dst),std::streamsize(n));};
    auto number=[&](int n){unsigned char b[4]{};read(b,n);return unsigned(b[0])|(unsigned(b[1])<<8)|(unsigned(b[2])<<16)|(unsigned(b[3])<<24);};
    std::string prefix=std::string("textures/")+pack.mode+"/";
    unsigned count=0;
    for(;;) {
        const auto sig=number(4);
        if(sig==0x02014b50)break;
        Check(sig==0x04034b50 && number(2)<=20 && number(2)==0,"Unsupported pack format.");
        unsigned method=number(2);
        in.ignore(8);
        unsigned packed=number(4),size=number(4),names=number(2),extra=number(2);
        Check((method==0 || method==8) && packed<=32u<<20 && size<=32u<<20,"Invalid pack entry.");
        std::string name(names,'\0');read(name.data(),names);in.ignore(extra);
        if(name=="README.txt"){in.ignore(packed);continue;}
        Check(name.starts_with(prefix) && name.find_first_of("\\:")==std::string::npos &&
              name.find("..")==std::string::npos && name.find('\0')==std::string::npos &&
              (name.ends_with(".png") || name.ends_with(".astc")),"Unexpected pack path.");
        auto relative=fs::path(name.substr(prefix.size()));
        Check(!relative.has_root_path() && relative.parent_path().parent_path().empty(),"Invalid pack path.");
        auto dest=stage/relative;
        fs::create_directories(dest.parent_path());
        std::vector<uint8_t> data(packed);
        read(data.data(),packed);
        if(method==8)data=gt2::Inflate(data);
        Check(data.size()==size,"Corrupt texture.");
        std::ofstream out(dest,std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()),size);
        out.close();
        Check(out.good(),"Cannot write texture.");
        progress=100+int(++count*100/pack.files);
    }
    Check(count==pack.files,"Incomplete texture pack.");
}

struct Job { Pack pack; fs::path dest; };
inline Job Target(const Pack& pack) {
    using namespace gt2::generated;
    Check(!discDir.empty() && fs::is_directory(discDir),"Open a GT2 disc first.");
    const auto here=discDir.filename().string();
    bool active=discMode==pack.mode;
    auto path=active?discDir:discDir.parent_path()/pack.mode;
    const auto parent=TextureDirectory(path);
    const auto mode=active?here:std::string(pack.mode);
    if(fs::is_directory(parent/mode))return {pack,parent/mode};
    if(fs::is_directory(parent/"_shared") || fs::is_directory(parent/"_gpu") || fs::is_directory(parent/"_hud"))
        throw std::runtime_error("Custom pack detected. Files kept.");
    return {pack,parent/pack.mode};
}
inline bool Installed(const fs::path& dest) {
    return fs::is_directory(dest) && !fs::is_empty(dest);
}
inline void Install(const Job& job) {
    const auto& dest=job.dest;
    auto pack=job.pack;
    fs::create_directories(dest.parent_path());
    Check(fs::space(dest.parent_path()).available>=4600000000ULL,"Need 4.6 GB free for this pack.");
    auto temp=dest.parent_path()/(".gt2-pack-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Check(fs::create_directory(temp),"Cannot create temporary folder.");
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{temp};
    const auto zip=temp/"pack.zip", stage=temp/"unpacked";
    const auto url=std::string("https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc/releases/download/v1.0.0/GT2-HD-textures-")+pack.mode+"-1.0.0.zip";
    progress=0;
    current=pack.mode==std::string_view("arcade")?1:2;
    Fetch(pack,url,zip);
    progress=100;
    Extract(pack,zip,stage);
    Check(!fs::exists(dest) || (fs::is_directory(dest) && fs::is_empty(dest) && fs::remove(dest)),
          "Existing pack kept.");
    fs::rename(stage,dest);
}
inline std::future<void> task;
inline std::string message;
inline void Start(int choice) {
    if(task.valid())return;
    try {
        std::vector<Job> jobs;
        for(auto pack:{arcade,simulation}) {
            if(choice!=2 && (choice==0)!=(pack.mode==std::string_view("arcade")))continue;
            auto job=Target(pack);
            if(!Installed(job.dest))jobs.push_back(job);
        }
        if(jobs.empty()){message="Already installed. Existing files kept.";return;}
        current=0;
        task=std::async(std::launch::async,[jobs](){for(const auto& job:jobs)Install(job);});
    } catch(const std::exception& e) {message=e.what();}
}
inline std::string Status() {
    if(!task.valid())return message;
    if(task.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        try { task.get();message="Installed. Enable HD and restart the game."; }
        catch(const fs::filesystem_error& e){std::fprintf(stderr,"HD pack: %s\n",e.what());message="Check free space and folder permissions.";}
        catch(const std::exception& e){message=e.what();}
        return message;
    }
    int mode=current.load(), n=progress.load();
    if(!mode)return "Preparing download...";
    std::string label=mode==1?"Arcade":"Simulation";
#ifdef __ANDROID__
    if(n==0) {
        auto vm=static_cast<JavaVM*>(android::JavaVm());
        JNIEnv* env=nullptr;
        if(vm && vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)==JNI_OK) {
            auto cls=env->GetObjectClass(static_cast<jobject>(android::Activity()));
            auto field=cls?env->GetStaticFieldID(cls,"packPercent","I"):nullptr;
            if(field)n=env->GetStaticIntField(cls,field);
            if(env->ExceptionCheck())env->ExceptionClear();
            if(cls)env->DeleteLocalRef(cls);
        }
    }
#endif
    return (n<100?"Downloading ":"Installing ")+label+"  "+std::to_string(n<100?n:n-100)+"%";
}
} // namespace gt2game::packs
