// Athenas CLI - Package Manager
// Built from scratch in C++ (MinGW compatible)

#include <iostream>
#include <string>
#include <sstream>
#include <fstream>
#include <map>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <ctime>

#if __has_include(<filesystem>)
    #include <filesystem>
    namespace fs = std::filesystem;
    #define HAS_FS 1
#else
    #define HAS_FS 0
#endif

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
    typedef int socklen_t;
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <unistd.h>
    #include <arpa/inet.h>
    #define SOCKET int
    #define INVALID_SOCKET -1
    #define SOCKET_ERROR -1
    #define closesocket close
#endif

// ===================== JSON Writer =====================

struct JsonValue {
    std::string type;
    std::string strValue;
    double numValue = 0;
    bool boolValue = false;
    std::map<std::string, JsonValue> objectValue;
    std::vector<JsonValue> arrayValue;

    static JsonValue str(const std::string& s) { JsonValue v; v.type = "string"; v.strValue = s; return v; }
    static JsonValue num(double n) { JsonValue v; v.type = "number"; v.numValue = n; return v; }
    static JsonValue boolean(bool b) { JsonValue v; v.type = "bool"; v.boolValue = b; return v; }
    static JsonValue obj() { JsonValue v; v.type = "object"; return v; }
    static JsonValue arr() { JsonValue v; v.type = "array"; return v; }
    static JsonValue null() { JsonValue v; v.type = "null"; return v; }

    std::string stringify(int indent = 0) const {
        std::string pad(indent * 2, ' ');
        std::string pad2((indent + 1) * 2, ' ');
        if (type == "string") return "\"" + strValue + "\"";
        if (type == "number") {
            if (numValue == (int)numValue) return std::to_string((int)numValue);
            std::ostringstream o; o << numValue; return o.str();
        }
        if (type == "bool") return boolValue ? "true" : "false";
        if (type == "null") return "null";
        if (type == "object") {
            if (objectValue.empty()) return "{}";
            std::string r = "{\n";
            bool first = true;
            for (const auto& kv : objectValue) {
                if (!first) r += ",\n";
                r += pad2 + "\"" + kv.first + "\": " + kv.second.stringify(indent + 1);
                first = false;
            }
            return r + "\n" + pad + "}";
        }
        if (type == "array") {
            if (arrayValue.empty()) return "[]";
            std::string r = "[\n";
            bool first = true;
            for (const auto& item : arrayValue) {
                if (!first) r += ",\n";
                r += pad2 + item.stringify(indent + 1);
                first = false;
            }
            return r + "\n" + pad + "]";
        }
        return "null";
    }
};

// ===================== JSON Parser =====================

class JsonParser {
public:
    static JsonValue parse(const std::string& json) {
        size_t pos = 0;
        return parseValue(json, pos);
    }
private:
    static void skip(const std::string& j, size_t& p) {
        while (p < j.size() && (j[p] == ' ' || j[p] == '\n' || j[p] == '\r' || j[p] == '\t')) p++;
    }
    static JsonValue parseValue(const std::string& j, size_t& p) {
        skip(j, p);
        if (p >= j.size()) return JsonValue::null();
        char c = j[p];
        if (c == '"') return parseString(j, p);
        if (c == '{') return parseObject(j, p);
        if (c == '[') return parseArray(j, p);
        if (c == 't' || c == 'f') return parseBool(j, p);
        if (c == 'n') { p += 4; return JsonValue::null(); }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(j, p);
        return JsonValue::null();
    }
    static JsonValue parseString(const std::string& j, size_t& p) {
        p++;
        std::string r;
        while (p < j.size() && j[p] != '"') {
            if (j[p] == '\\') p++;
            r += j[p++];
        }
        p++;
        return JsonValue::str(r);
    }
    static JsonValue parseNumber(const std::string& j, size_t& p) {
        size_t s = p;
        if (j[p] == '-') p++;
        while (p < j.size() && ((j[p] >= '0' && j[p] <= '9') || j[p] == '.')) p++;
        return JsonValue::num(std::atof(j.substr(s, p - s).c_str()));
    }
    static JsonValue parseBool(const std::string& j, size_t& p) {
        if (j.substr(p, 4) == "true") { p += 4; return JsonValue::boolean(true); }
        p += 5; return JsonValue::boolean(false);
    }
    static JsonValue parseObject(const std::string& j, size_t& p) {
        p++;
        JsonValue obj = JsonValue::obj();
        skip(j, p);
        if (p < j.size() && j[p] == '}') { p++; return obj; }
        while (p < j.size()) {
            skip(j, p);
            std::string key = parseString(j, p).strValue;
            skip(j, p); p++; skip(j, p);
            obj.objectValue[key] = parseValue(j, p);
            skip(j, p);
            if (p < j.size() && j[p] == ',') p++; else break;
        }
        skip(j, p);
        if (p < j.size() && j[p] == '}') p++;
        return obj;
    }
    static JsonValue parseArray(const std::string& j, size_t& p) {
        p++;
        JsonValue arr = JsonValue::arr();
        skip(j, p);
        if (p < j.size() && j[p] == ']') { p++; return arr; }
        while (p < j.size()) {
            skip(j, p);
            arr.arrayValue.push_back(parseValue(j, p));
            skip(j, p);
            if (p < j.size() && j[p] == ',') p++; else break;
        }
        skip(j, p);
        if (p < j.size() && j[p] == ']') p++;
        return arr;
    }
};

// ===================== HTTP Client =====================

class HttpClient {
public:
    static std::string get(const std::string& host, int port, const std::string& path) {
#ifdef _WIN32
        WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
#endif
        SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
        if (s == INVALID_SOCKET) return "";

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((u_short)port);
        inet_pton(AF_INET, host.c_str(), &addr.sin_addr);

        if (connect(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
            closesocket(s); return "";
        }

        std::string req = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
        send(s, req.c_str(), (int)req.length(), 0);

        std::string resp;
        char buf[4096];
        int n;
        while ((n = recv(s, buf, sizeof(buf)-1, 0)) > 0) { buf[n] = '\0'; resp += buf; }
        closesocket(s);

        size_t body = resp.find("\r\n\r\n");
        return (body != std::string::npos) ? resp.substr(body + 4) : resp;
    }

    static std::string post(const std::string& host, int port, const std::string& path, const std::string& body) {
#ifdef _WIN32
        WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
#endif
        SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
        if (s == INVALID_SOCKET) return "";

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((u_short)port);
        inet_pton(AF_INET, host.c_str(), &addr.sin_addr);

        if (connect(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
            closesocket(s); return "";
        }

        std::ostringstream req;
        req << "POST " << path << " HTTP/1.1\r\n"
            << "Host: " << host << "\r\n"
            << "Content-Type: application/json\r\n"
            << "Content-Length: " << body.length() << "\r\n"
            << "Connection: close\r\n\r\n"
            << body;

        std::string r = req.str();
        send(s, r.c_str(), (int)r.length(), 0);

        std::string resp;
        char buf[4096];
        int n;
        while ((n = recv(s, buf, sizeof(buf)-1, 0)) > 0) { buf[n] = '\0'; resp += buf; }
        closesocket(s);

        size_t bodyPos = resp.find("\r\n\r\n");
        return (bodyPos != std::string::npos) ? resp.substr(bodyPos + 4) : resp;
    }
};

// ===================== CLI =====================

void printLogo() {
    std::cout << R"(
  ATHENAS - Package Manager v1.0
  Built from scratch in C++
)" << std::endl;
}

void printHelp() {
    printLogo();
    std::cout << "Commands:\n"
              << "  init              Initialize project\n"
              << "  install <pkg>     Install package\n"
              << "  publish           Publish to registry\n"
              << "  list              List installed packages\n"
              << "  info <pkg>        Package info\n"
              << "  version           Show version\n"
              << "  help              Show this help\n"
              << "  server start      Start registry\n";
}

std::string getCurrentDir() {
#if HAS_FS
    return fs::current_path().string();
#else
    char buf[512];
    getcwd(buf, sizeof(buf));
    return std::string(buf);
#endif
}

bool fileExists(const std::string& path) {
#if HAS_FS
    return fs::exists(path);
#else
    std::ifstream f(path); return f.good();
#endif
}

int cmdInit() {
    std::cout << "[ATHENAS] Initializing project...\n\n";

    std::string dir = getCurrentDir();
    std::string pkgPath = dir + "/package.json";

    if (fileExists(pkgPath)) {
        std::cout << "package.json exists. Overwrite? (y/N): ";
        std::string a; std::getline(std::cin, a);
        if (a != "y" && a != "Y") { std::cout << "Aborted.\n"; return 0; }
    }

    std::string name = "my-package";
    std::string version = "1.0.0";

    std::cout << "Package name (" << name << "): ";
    std::string input; std::getline(std::cin, input);
    if (!input.empty()) name = input;

    std::cout << "Version (" << version << "): ";
    std::getline(std::cin, input);
    if (!input.empty()) version = input;

    std::cout << "Description: ";
    std::string desc; std::getline(std::cin, desc);

    JsonValue pkg = JsonValue::obj();
    pkg.objectValue["name"] = JsonValue::str(name);
    pkg.objectValue["version"] = JsonValue::str(version);
    pkg.objectValue["description"] = JsonValue::str(desc);
    pkg.objectValue["license"] = JsonValue::str("MIT");

    JsonValue deps = JsonValue::obj();
    pkg.objectValue["dependencies"] = deps;

    JsonValue scripts = JsonValue::obj();
    scripts.objectValue["start"] = JsonValue::str("athenas server start");
    pkg.objectValue["scripts"] = scripts;

    std::ofstream out(pkgPath);
    out << pkg.stringify();
    out.close();

#if HAS_FS
    fs::create_directories(dir + "/node_modules");
#endif

    std::cout << "\n[ATHENAS] Created package.json\n";
    std::cout << "[ATHENAS] Done!\n";
    return 0;
}

int cmdInstall(const std::string& pkgName, const std::string& host, int port) {
    if (pkgName.empty()) {
        std::string pkgPath = getCurrentDir() + "/package.json";
        if (!fileExists(pkgPath)) {
            std::cerr << "[ATHENAS] No package.json found.\n";
            return 1;
        }
        std::ifstream f(pkgPath);
        std::stringstream ss; ss << f.rdbuf();
        JsonValue pkg = JsonParser::parse(ss.str());
        if (pkg.objectValue.count("dependencies")) {
            for (const auto& d : pkg.objectValue["dependencies"].objectValue) {
                cmdInstall(d.first, host, port);
            }
        }
        return 0;
    }

    std::cout << "[ATHENAS] Installing " << pkgName << "...\n";

    std::string resp = HttpClient::get(host, port, "/-/package/" + pkgName);
    if (resp.empty()) {
        std::cerr << "[ATHENAS] Cannot connect to registry.\n";
        return 1;
    }

#if HAS_FS
    std::string pkgDir = getCurrentDir() + "/node_modules/" + pkgName;
    fs::create_directories(pkgDir);
#else
    std::string pkgDir = getCurrentDir() + "/node_modules/" + pkgName;
    _mkdir(pkgDir.c_str());
#endif

    std::ofstream out(pkgDir + "/package.json");
    out << resp;
    out.close();

    std::cout << "[ATHENAS] " << pkgName << " installed!\n";
    return 0;
}

int cmdPublish(const std::string& host, int port) {
    std::string pkgPath = getCurrentDir() + "/package.json";
    if (!fileExists(pkgPath)) {
        std::cerr << "[ATHENAS] No package.json found.\n";
        return 1;
    }

    std::ifstream f(pkgPath);
    std::stringstream ss; ss << f.rdbuf();
    std::string content = ss.str();
    JsonValue pkg = JsonParser::parse(content);
    std::string name = pkg.objectValue.count("name") ? pkg.objectValue["name"].strValue : "unknown";
    std::string ver = pkg.objectValue.count("version") ? pkg.objectValue["version"].strValue : "1.0.0";

    std::cout << "[ATHENAS] Publishing " << name << "@" << ver << "...\n";
    std::string resp = HttpClient::post(host, port, "/", content);
    if (resp.empty()) { std::cerr << "[ATHENAS] Failed.\n"; return 1; }
    std::cout << "[ATHENAS] Published!\n";
    return 0;
}

int cmdList() {
#if HAS_FS
    std::string nm = getCurrentDir() + "/node_modules";
    if (!fs::exists(nm)) { std::cout << "[ATHENAS] No packages.\n"; return 0; }
    std::cout << "[ATHENAS] Installed:\n\n";
    for (const auto& e : fs::directory_iterator(nm)) {
        if (e.is_directory()) {
            std::string pj = e.path().string() + "/package.json";
            if (fileExists(pj)) {
                std::ifstream f(pj);
                std::stringstream ss; ss << f.rdbuf();
                JsonValue pkg = JsonParser::parse(ss.str());
                std::string v = pkg.objectValue.count("version") ? pkg.objectValue["version"].strValue : "?";
                std::cout << "  " << e.path().filename().string() << "@" << v << "\n";
            }
        }
    }
#else
    std::cout << "[ATHENAS] List not available without <filesystem>\n";
#endif
    return 0;
}

int main(int argc, char* argv[]) {
    std::string host = "127.0.0.1";
    int port = 4873;

    if (argc < 2) { printHelp(); return 0; }

    std::string cmd = argv[1];

    if (cmd == "help" || cmd == "--help") printHelp();
    else if (cmd == "init") return cmdInit();
    else if (cmd == "install" || cmd == "i") return cmdInstall(argc > 2 ? argv[2] : "", host, port);
    else if (cmd == "publish") return cmdPublish(host, port);
    else if (cmd == "list" || cmd == "ls") return cmdList();
    else if (cmd == "version" || cmd == "-v") { std::cout << "athenas v1.0.0\n"; return 0; }
    else if (cmd == "server" && argc > 2 && std::string(argv[2]) == "start") {
        int p = port;
        std::string run = ".\\bin\\athenas-server.exe " + std::to_string(p) + " ./registry ./public";
        return system(run.c_str());
    }
    else if (cmd == "start") {
        return system(".\\bin\\athenas-server.exe 4873 ./registry ./public");
    }
    else {
        std::cerr << "Unknown command: " << cmd << "\nRun 'athenas help'.\n";
        return 1;
    }
    return 0;
}
