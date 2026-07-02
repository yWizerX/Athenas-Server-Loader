// Athenas HTTP Server v3.1
// select()-based, zero-thread, Windows-compatible

#include <iostream>
#include <string>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <chrono>
#include <functional>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
    typedef int socklen_t;
    #define sock_close closesocket
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <unistd.h>
    #include <arpa/inet.h>
    #include <sys/select.h>
    #include <sys/stat.h>
    #include <dirent.h>
    #define SOCKET int
    #define INVALID_SOCKET (-1)
    #define SOCKET_ERROR (-1)
    #define sock_close close
#endif

static const char* SERVER_NAME = "Athenas/3.1";
static const int MAX_CLIENTS = 1024;
static const int BUF_SIZE = 8192;

// --- c-string helpers ---

static int slen(const char* s) { int n=0; while(s[n]) n++; return n; }
static bool seq(const char* a, const char* b) { while(*a&&*b){if(*a!=*b)return false;a++;b++;} return *a==*b; }
static const char* sstr(const char* h, const char* n, int hl) {
    int nl=slen(n); if(nl>hl)return 0;
    for(int i=0;i<=hl-nl;i++) if(memcmp(h+i,n,nl)==0) return h+i;
    return 0;
}

static const char* http_status(int c) {
    switch(c){case 200:return"OK";case 201:return"Created";case 204:return"No Content";
    case 301:return"Moved";case 302:return"Found";case 304:return"Not Modified";
    case 400:return"Bad Request";case 401:return"Unauthorized";case 403:return"Forbidden";
    case 404:return"Not Found";case 405:return"Method Not Allowed";case 413:return"Payload Too Large";
    case 429:return"Too Many Requests";case 500:return"Server Error";default:return"Unknown";}
}

static const char* file_mime(const char* p) {
    const char* d=strrchr(p,'.'); if(!d)return"application/octet-stream"; d++;
    if(seq(d,"html")||seq(d,"htm"))return"text/html";
    if(seq(d,"css"))return"text/css";if(seq(d,"js"))return"application/javascript";
    if(seq(d,"json"))return"application/json";if(seq(d,"png"))return"image/png";
    if(seq(d,"jpg")||seq(d,"jpeg"))return"image/jpeg";if(seq(d,"gif"))return"image/gif";
    if(seq(d,"svg"))return"image/svg+xml";if(seq(d,"ico"))return"image/x-icon";
    if(seq(d,"txt"))return"text/plain";if(seq(d,"woff2"))return"font/woff2";
    if(seq(d,"woff"))return"font/woff";if(seq(d,"ttf"))return"font/ttf";
    if(seq(d,"wasm"))return"application/wasm";if(seq(d,"pdf"))return"application/pdf";
    return"application/octet-stream";
}

static std::string timestamp() {
    auto t=std::time(nullptr); char b[32]; struct tm ti;
#ifdef _WIN32
    localtime_s(&ti,&t);
#else
    localtime_r(&t,&ti);
#endif
    strftime(b,sizeof(b),"%H:%M:%S",&ti); return b;
}

// --- Client ---

struct Client {
    SOCKET fd;
    char buf[BUF_SIZE];
    int len;
    bool hdr_done;
    int body_need;
    char method[8], path[2048], version[16], host[256], ctype[128], conn[32];
    int qstart;
    std::string resp;

    void reset() {
        fd=INVALID_SOCKET; len=0; hdr_done=false; body_need=0;
        method[0]=path[0]=version[0]=host[0]=ctype[0]=conn[0]=0;
        qstart=-1; resp.clear();
    }

    bool parse() {
        const char* p=buf; int end=-1;
        for(int i=0;i<len-3;i++) if(buf[i]=='\r'&&buf[i+1]=='\n'&&buf[i+2]=='\r'&&buf[i+3]=='\n'){end=i;break;}
        if(end<0)return false;
        hdr_done=true; buf[end]=0;

        // method
        int i=0; while(p[i]&&p[i]!=' '){method[i]=p[i];i++;} method[i]=0; i++;
        // path
        int pi=0; while(p[i]&&p[i]!=' '&&p[i]!='?'){path[pi++]=p[i];i++;} path[pi]=0;
        qstart=-1; if(p[i]=='?') qstart=i+1;
        while(p[i]&&p[i]!=' ')i++; i++;
        // version
        int vi=0; while(p[i]&&p[i]!='\r'&&p[i]!='\n'){version[vi++]=p[i++];} version[vi]=0;

        // headers
        i=end+4;
        while(i<end){
            const char* k=buf+i;
            while(i<end&&buf[i]!=':')i++;
            int kl=i-(int)(k-buf); i++;
            while(i<end&&buf[i]==' ')i++;
            const char* v=buf+i;
            while(i<end&&buf[i]!='\r')i++;
            int vl=i-(int)(v-buf); i+=2;
            if(kl==4&&!strncasecmp(k,"Host",4)){int m=vl<255?vl:255;memcpy(host,v,m);host[m]=0;}
            else if(kl==12&&!strncasecmp(k,"Content-Type",12)){int m=vl<127?vl:127;memcpy(ctype,v,m);ctype[m]=0;}
            else if(kl==10&&!strncasecmp(k,"Connection",10)){int m=vl<31?vl:31;memcpy(conn,v,m);conn[m]=0;}
        }

        body_need=0;
        const char* cl=sstr(buf,"Content-Length:",end);
        if(!cl)cl=sstr(buf,"content-length:",end);
        if(cl){cl+=15;while(*cl==' ')cl++;body_need=atoi(cl);if(body_need>1<<20)body_need=1<<20;}
        return true;
    }
};

// --- Response helpers ---

static void resp_send(Client& c, int code, const char* ct, const char* body, int blen) {
    char h[1024];
    int hl=sprintf(h,"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: %s\r\nAccess-Control-Allow-Origin: *\r\nServer: %s\r\n\r\n",
        code,http_status(code),ct,blen,seq(c.conn,"close")?"close":"keep-alive",SERVER_NAME);
    c.resp.resize(hl+blen);
    memcpy(&c.resp[0],h,hl);
    if(blen>0) memcpy(&c.resp[hl],body,blen);
}

static void resp_json(Client& c, int code, const std::string& j) {
    resp_send(c,code,"application/json",j.c_str(),(int)j.size());
}

// --- Multipart ---

static void parse_multipart(const char* body, int blen, const char* boundary,
    std::vector<std::pair<std::string,std::string>>& files, std::map<std::string,std::string>& fields) {
    files.clear(); fields.clear();
    char delim[256]; sprintf(delim,"--%s",boundary);
    int dl=slen(delim);
    const char* p=body; const char* end=body+blen;
    while(p<end){
        const char* d=sstr(p,delim,(int)(end-p));
        if(!d)break; p=d+dl;
        if(*p=='-'&&*(p+1)=='-')break;
        if(*p=='\r')p++; if(*p=='\n')p++;
        const char* he=sstr(p,"\r\n\r\n",(int)(end-p));
        if(!he)break;
        int hdr=(int)(he-p); p=he+4;
        const char* nx=sstr(p,delim,(int)(end-p));
        if(!nx)break;
        int dl2=(int)(nx-p); if(dl2>2&&p[dl2-2]=='\r'&&p[dl2-1]=='\n')dl2-=2;
        char name[256]={0},fn[256]={0};
        const char* np=sstr(p-4,"name=\"",hdr+4); // search in headers
        if(!np) np=sstr(he,"name=\"",hdr);
        if(np){np+=6;int i=0;while(np[i]&&np[i]!='"'&&i<255){name[i]=np[i];i++;}name[i]=0;}
        const char* fp=sstr(he,"filename=\"",hdr);
        if(fp){fp+=10;int i=0;while(fp[i]&&fp[i]!='"'&&i<255){fn[i]=fp[i];i++;}fn[i]=0;}
        if(fn[0]) files.push_back({name,std::string(p,dl2)});
        else fields[name]=std::string(p,dl2);
        p=nx;
    }
}

// --- File helpers ---

static std::string read_file(const char* path) {
    FILE* f=fopen(path,"rb"); if(!f)return"";
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    std::string s(sz,0); fread(&s[0],1,sz,f); fclose(f); return s;
}

static bool write_file(const char* path, const std::string& d) {
    FILE* f=fopen(path,"wb"); if(!f)return false;
    fwrite(d.c_str(),1,d.size(),f); fclose(f); return true;
}

static bool ensure_dir(const char* path) {
#ifdef _WIN32
    return CreateDirectoryA(path,0)||GetLastError()==ERROR_ALREADY_EXISTS;
#else
    return mkdir(path,0755)==0||errno==EEXIST;
#endif
}

static std::string list_dir(const char* path) {
    std::string r="[";
#ifdef _WIN32
    WIN32_FIND_DATA fd; std::string pat=std::string(path)+"\\*";
    HANDLE h=FindFirstFile(pat.c_str(),&fd);
    if(h!=INVALID_HANDLE_VALUE){bool f=true;do{if(fd.cFileName[0]=='.')continue;
    if(!f)r+=",";r+="\""+std::string(fd.cFileName)+"\"";f=false;}while(FindNextFile(h,&fd));FindClose(h);}
#else
    DIR* d=opendir(path); if(d){struct dirent* de; bool f=true;
    while((de=readdir(d))){if(de->d_name[0]=='.')continue;
    if(!f)r+=",";r+="\""+std::string(de->d_name)+"\"";f=false;}closedir(d);}
#endif
    return r+"]";
}

// ============================================================
//  Main
// ============================================================

int main(int argc, char* argv[]) {
    int port=4873;
    const char* reg_dir="./registry";
    const char* pub_dir="./public";
    if(argc>1)port=atoi(argv[1]);
    if(argc>2)reg_dir=argv[2];
    if(argc>3)pub_dir=argv[3];

    ensure_dir(reg_dir);
    ensure_dir(pub_dir);

#ifdef _WIN32
    WSADATA wsa; WSAStartup(MAKEWORD(2,2),&wsa);
#endif

    SOCKET lfd=socket(AF_INET,SOCK_STREAM,0);
    if(lfd==INVALID_SOCKET){std::cerr<<"socket failed\n";return 1;}

    int opt=1;
    setsockopt(lfd,SOL_SOCKET,SO_REUSEADDR,(char*)&opt,sizeof(opt));

    sockaddr_in addr={}; addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=INADDR_ANY; addr.sin_port=htons((u_short)port);

    if(bind(lfd,(sockaddr*)&addr,sizeof(addr))==SOCKET_ERROR){std::cerr<<"bind failed\n";return 1;}
    if(listen(lfd,128)==SOCKET_ERROR){std::cerr<<"listen failed\n";return 1;}

    Client* clients=new Client[MAX_CLIENTS];
    for(int i=0;i<MAX_CLIENTS;i++) clients[i].reset();

    // routes stored as lambda table
    struct Route { char m[8]; char p[512];
        std::function<void(Client&,const char*,const char*,const char*,std::string&)> h; };
    std::vector<Route> routes;

    auto add_route = [&](const char* m, const char* p, decltype(routes[0].h) h) {
        Route r; strcpy(r.m,m); strcpy(r.p,p); r.h=h; routes.push_back(r);
    };

    // match /:name pattern
    auto match_pattern = [](const char* pattern, const char* path) -> bool {
        const char* pp=pattern; const char* pa=path;
        while(*pp&&*pa){
            if(*pp==':'){pp++;while(*pa&&*pa!='/')pa++;}
            else if(*pp==*pa){pp++;pa++;}
            else return false;
        }
        return *pp==0&&*pa==0;
    };

    auto extract_param = [](const char* pattern, const char* path, int n) -> std::string {
        const char* pp=pattern; const char* pa=path; int seg=0;
        while(*pp&&*pa){
            if(*pp==':'){pp++;const char* s=pa;while(*pa&&*pa!='/')pa++;
                if(seg==n) return std::string(s,pa-s); seg++;}
            else if(*pp==*pa){pp++;pa++;}
            else return "";
        }
        return "";
    };

    // ---- register routes ----

    add_route("GET","/",[&](Client& c,const char*,const char*,const char*,std::string&){
        resp_json(c,200,"{\"name\":\"athenas\",\"version\":\"3.1\",\"status\":\"ok\"}");
    });
    add_route("GET","/-/ping",[&](Client& c,const char*,const char*,const char*,std::string&){
        resp_json(c,200,"{\"pong\":true}");
    });
    add_route("GET","/-/info",[&](Client& c,const char*,const char*,const char*,std::string&){
        resp_json(c,200,"{\"engine\":\"athenas-cpp\",\"version\":\"3.1\",\"features\":[\"select\",\"no-threads\",\"static\",\"cors\"]}");
    });
    add_route("GET","/-/packages",[&](Client& c,const char*,const char*,const char*,std::string&){
        resp_json(c,200,"{\"packages\":"+list_dir(reg_dir)+"}");
    });
    add_route("GET","/-/package/:name",[&](Client& c,const char*,const char* path,const char*,std::string&){
        std::string name=extract_param("/-/package/:name",path,0);
        std::string pkg=read_file((std::string(reg_dir)+"/"+name+"/package.json").c_str());
        if(pkg.empty()){resp_json(c,404,"{\"error\":\"not found\"}");return;}
        resp_json(c,200,pkg);
    });
    add_route("GET","/-/package/:name/:ver",[&](Client& c,const char*,const char* path,const char*,std::string&){
        std::string name=extract_param("/-/package/:name/:ver",path,0);
        std::string ver=extract_param("/-/package/:name/:ver",path,1);
        std::string pkg=read_file((std::string(reg_dir)+"/"+name+"/"+ver+"/package.json").c_str());
        if(pkg.empty()) pkg=read_file((std::string(reg_dir)+"/"+name+"/package.json").c_str());
        if(pkg.empty()){resp_json(c,404,"{\"error\":\"not found\"}");return;}
        resp_json(c,200,pkg);
    });
    add_route("POST","/",[&](Client& c,const char*,const char*,const char*,std::string& body){
        if(body.empty()){resp_json(c,400,"{\"error\":\"empty body\"}");return;}
        std::string name="unknown",ver="1.0.0";
        const char* np=body.c_str();
        while((np=strstr(np,"\"name\""))){np+=6;while(*np&&*np!='"')np++;if(*np)np++;break;}
        if(np&&*np){int i=0;while(np[i]&&np[i]!='"'&&i<128){name[i]=np[i];i++;}name[i]=0;}
        np=body.c_str();
        while((np=strstr(np,"\"version\""))){np+=9;while(*np&&*np!='"')np++;if(*np)np++;break;}
        if(np&&*np){int i=0;while(np[i]&&np[i]!='"'&&i<32){ver[i]=np[i];i++;}ver[i]=0;}
        std::string dir=std::string(reg_dir)+"/"+name;
        ensure_dir(dir.c_str());
        write_file((dir+"/package.json").c_str(),body);
        resp_json(c,201,"{\"ok\":true,\"name\":\""+name+"\",\"version\":\""+ver+"\"}");
    });
    add_route("POST","/-/upload",[&](Client& c,const char*,const char*,const char*,std::string& body){
        const char* bp=strstr(c.ctype,"boundary=");
        if(!bp){resp_json(c,400,"{\"error\":\"no boundary\"}");return;}
        bp+=9; char bnd[128]; int i=0;
        while(bp[i]&&bp[i]!=';'&&bp[i]!='\r'&&i<127){bnd[i]=bp[i];i++;}bnd[i]=0;
        std::vector<std::pair<std::string,std::string>> files;
        std::map<std::string,std::string> fields;
        parse_multipart(body.c_str(),(int)body.size(),bnd,files,fields);
        std::string j="{\"files\":[";
        for(size_t f=0;f<files.size();f++){if(f)j+=",";j+="{\"name\":\""+files[f].first+"\",\"size\":"+std::to_string(files[f].second.size())+"}";}
        j+="],\"fields\":{"; bool first=true;
        for(auto& kv:fields){if(!first)j+=",";j+="\""+kv.first+"\":\""+kv.second+"\"";first=false;}
        j+="}}"; resp_json(c,200,j);
    });

    printf("\n  ATHENAS %s  http://localhost:%d\n  %d routes | select-based\n\n",SERVER_NAME,port,(int)routes.size());

    // ---- main loop: select() ----

    fd_set rset, wset, eset;
    struct timeval tv;

    while(true) {
        FD_ZERO(&rset); FD_ZERO(&wset); FD_ZERO(&eset);
        FD_SET(lfd,&rset); FD_SET(lfd,&eset);
        int maxfd=(int)lfd;

        for(int i=0;i<MAX_CLIENTS;i++){
            if(clients[i].fd==INVALID_SOCKET)continue;
            FD_SET(clients[i].fd,&rset);
            if(!clients[i].resp.empty()) FD_SET(clients[i].fd,&wset);
            FD_SET(clients[i].fd,&eset);
            if((int)clients[i].fd>maxfd) maxfd=(int)clients[i].fd;
        }

        tv.tv_sec=1; tv.tv_usec=0;
        int n=select(maxfd+1,&rset,&wset,&eset,&tv);
        if(n<=0)continue;

        // accept
        if(FD_ISSET(lfd,&rset)){
            sockaddr_in ca; socklen_t cl=sizeof(ca);
            SOCKET cfd=accept(lfd,(sockaddr*)&ca,&cl);
            if(cfd!=INVALID_SOCKET){
                for(int i=0;i<MAX_CLIENTS;i++){
                    if(clients[i].fd==INVALID_SOCKET){
                        clients[i].reset(); clients[i].fd=cfd;
#ifdef _WIN32
                        unsigned long mode=1; ioctlsocket(cfd,FIONBIO,&mode);
#endif
                        break;
                    }
                }
            }
        }

        // handle clients
        for(int i=0;i<MAX_CLIENTS;i++){
            Client& c=clients[i];
            if(c.fd==INVALID_SOCKET)continue;

            if(FD_ISSET(c.fd,&rset)){
                int space=BUF_SIZE-c.len-1;
                if(space<=0){sock_close(c.fd);c.reset();continue;}
                int got=recv(c.fd,c.buf+c.len,space,0);
                if(got<=0){sock_close(c.fd);c.reset();continue;}
                c.len+=got; c.buf[c.len]=0;
                if(!c.hdr_done&&!c.parse())continue;
                if(c.body_need>0){int bs=c.len-c.body_need;if(bs<0)continue;}

                // dispatch
                std::string body;
                if(c.body_need>0){int bs=c.len-c.body_need;if(bs>=0) body.assign(c.buf+bs,c.body_need);}

                const char* q=c.qstart>=0?c.buf+c.qstart:"";
                printf("[%s] %s %s\n",timestamp().c_str(),c.method,c.path);

                if(seq(c.method,"OPTIONS")){resp_send(c,204,"text/plain","",0);goto done;}

                for(auto& rt:routes){
                    if(!seq(rt.m,c.method))continue;
                    if(!match_pattern(rt.p,c.path))continue;
                    rt.h(c,c.method,c.path,q,body);
                    goto done;
                }
                // static
                if(pub_dir[0]&&!strstr(c.path,"..")){
                    std::string full=std::string(pub_dir)+c.path;
                    FILE* f=fopen(full.c_str(),"rb");
                    if(f){fseek(f,0,SEEK_END);long sz=ftell(f);fseek(f,0,SEEK_SET);
                    std::string ct(sz,0);fread(&ct[0],1,sz,f);fclose(f);
                    resp_send(c,200,file_mime(c.path),ct.c_str(),(int)sz);goto done;}
                }
                resp_json(c,404,"{\"error\":\"not found\"}");

                done:;
            }

            if(FD_ISSET(c.fd,&wset)&&!c.resp.empty()){
                int sent=send(c.fd,c.resp.c_str(),(int)c.resp.size(),0);
                if(sent>0) c.resp.erase(0,sent);
                if(c.resp.empty()&&seq(c.conn,"close")){sock_close(c.fd);c.reset();}
            }

            if(FD_ISSET(c.fd,&eset)){sock_close(c.fd);c.reset();}
        }
    }

    sock_close(lfd);
    return 0;
}
