#include "bridge.hpp"
#include <iostream>

int main() {
    using namespace rmcp;
    auto dir = std::filesystem::temp_directory_path() / ("rmcp-test-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(dir);
    try {
        std::ofstream(dir / "config.json") << json{{"token",std::string(64,'a')},{"policy","read-only"}};
        Bridge bridge;
        bridge.dispatch = [](const std::string& method, const json&) -> json {
            if (method == "ping") return {{"ok",true}};
            if (method == "slow") { Sleep(2300); return {{"ok",true}}; }
            if (method == "ansi") return {{"name","90\xB0 Phase"}};
            if (method == "broken") throw std::runtime_error("host detail");
            throw Error("METHOD_NOT_FOUND", "Unknown method");
        };
        std::ofstream(dir / "bridge.json") << "stale discovery";
        bridge.start(dir);
        { Bridge other;
          try { other.start(dir); throw std::runtime_error("second instance accepted"); }
          catch(const Error& e) { if(e.code!="INSTANCE_CONFLICT")throw; }
        }
        if(!std::filesystem::exists(dir / "bridge.json"))throw std::runtime_error("other instance removed discovery");
        auto request = json{{"jsonrpc","2.0"},{"id","1"},{"method","ping"},
            {"params",json::object()},{"auth",std::string(64,'a')}};
        auto result = json::parse(bridge.respond(request.dump()));
        if (!result.at("result").at("ok")) throw std::runtime_error("ping failed");
        request["auth"] = "wrong";
        result = json::parse(bridge.respond(request.dump()));
        if (result.at("error").at("data").at("code") != "PERMISSION_DENIED")
            throw std::runtime_error("auth bypass");
        if (!json::parse(bridge.respond("[]")).contains("error")) throw std::runtime_error("batch accepted");
        if (!json::parse(bridge.respond("garbage")).contains("error")) throw std::runtime_error("bad JSON accepted");
        std::string deep(1000,'[');deep+=std::string(1000,']');
        if(!json::parse(bridge.respond(deep)).contains("error"))throw std::runtime_error("deep JSON accepted");
        request["auth"] = std::string(64,'a'); request["method"] = "ansi";
        result = json::parse(bridge.respond(request.dump()));
        if (result.at("result").at("name") != "90\xEF\xBF\xBD Phase") throw std::runtime_error("host text broke the answer");
        request["method"] = "broken"; result = json::parse(bridge.respond(request.dump()));
        if (result.at("error").at("data").at("code") != "INTERNAL_ERROR" || result.dump().find("host detail") != std::string::npos)
            throw std::runtime_error("unexpected failure misreported");
        // The first client blocks the host longer than the connection limit.
        {
            std::ifstream file(dir / "bridge.json"); sockaddr_in addr{};
            addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(json::parse(file).at("port").get<unsigned short>());
            std::vector<SOCKET> clients; std::vector<std::string> answers(3);
            for (int i = 0; i < 4; ++i) {
                SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); u_long mode = 1;
                if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))) throw std::runtime_error("connect failed");
                ioctlsocket(s, FIONBIO, &mode); clients.push_back(s); bridge.tick();
            }
            // The last one stays silent: the connection limit must still close it.
            const char* methods[] = {"slow","ping","ping"};
            for (size_t i = 0; i < 3; ++i) {
                request["method"] = methods[i]; const auto frame = request.dump()+"\n";
                send(clients[i], frame.data(), static_cast<int>(frame.size()), 0);
            }
            const auto limit = GetTickCount64()+8000;
            auto pending = [&] { for (auto& a : answers) if (a.empty()) return true; return false; };
            while (pending() && GetTickCount64() < limit) {
                bridge.tick(); char buf[4096];
                for (size_t i = 0; i < 3; ++i) { int n = recv(clients[i], buf, sizeof(buf), 0); if (n > 0) answers[i].append(buf, n); }
                Sleep(5);
            }
            char byte = 0; const auto idle_limit = GetTickCount64()+4000; bool closed = false;
            while (!closed && GetTickCount64() < idle_limit) {
                bridge.tick(); closed = recv(clients[3], &byte, 1, 0) == 0; Sleep(5);
            }
            for (SOCKET s : clients) closesocket(s);
            if (!closed) throw std::runtime_error("idle client kept its connection");
            for (auto& a : answers) if (a.empty() || !json::parse(a).contains("result")) throw std::runtime_error("waiting client was dropped");
        }
        bridge.stop();
        if (std::filesystem::exists(dir / "bridge.json")) throw std::runtime_error("discovery leaked");
        std::filesystem::remove_all(dir);
        std::cout << "Native bridge checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        std::filesystem::remove_all(dir);
        return 1;
    }
}
