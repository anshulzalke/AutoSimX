#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace autosimx::backend {

struct HttpRequest {
    std::string method{};
    std::string path{};
    std::string body{};
    std::unordered_map<std::string, std::string> headers{};
};

struct HttpResponse {
    int status{200};
    std::string contentType{"application/json"};
    std::string body{"{}"};
};

namespace detail {

inline std::uint32_t rotl32(std::uint32_t x, std::uint32_t n) noexcept {
    return (x << n) | (x >> (32U - n));
}

// Compact RFC 3174 SHA-1 solely for RFC 6455 Sec-WebSocket-Accept handshake
inline std::array<std::uint8_t, 20> sha1(const std::string& input) {
    std::vector<std::uint8_t> msg(input.begin(), input.end());
    const std::uint64_t bitLen = static_cast<std::uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) {
        msg.push_back(0x00);
    }
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<std::uint8_t>((bitLen >> (i * 8)) & 0xFF));
    }

    std::uint32_t h0 = 0x67452301;
    std::uint32_t h1 = 0xEFCDAB89;
    std::uint32_t h2 = 0x98BADCFE;
    std::uint32_t h3 = 0x10325476;
    std::uint32_t h4 = 0xC3D2E1F0;

    for (std::size_t off = 0; off < msg.size(); off += 64) {
        std::array<std::uint32_t, 80> w{};
        for (std::size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<std::uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<std::uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   static_cast<std::uint32_t>(msg[off + i * 4 + 3]);
        }
        for (std::size_t i = 16; i < 80; ++i) {
            w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        std::uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (std::size_t i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5A827999;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDC;
            } else {
                f = b ^ c ^ d;
                k = 0xCA62C1D6;
            }
            const std::uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl32(b, 30);
            b = a;
            a = temp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }

    std::array<std::uint8_t, 20> digest{};
    const std::array<std::uint32_t, 5> hs{h0, h1, h2, h3, h4};
    for (std::size_t i = 0; i < 5; ++i) {
        digest[i * 4]     = static_cast<std::uint8_t>((hs[i] >> 24) & 0xFF);
        digest[i * 4 + 1] = static_cast<std::uint8_t>((hs[i] >> 16) & 0xFF);
        digest[i * 4 + 2] = static_cast<std::uint8_t>((hs[i] >> 8) & 0xFF);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(hs[i] & 0xFF);
    }
    return digest;
}

inline std::string base64Encode(const std::uint8_t* data, std::size_t len) {
    static constexpr char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (std::size_t i = 0; i < len; i += 3) {
        const std::uint32_t n =
            (static_cast<std::uint32_t>(data[i]) << 16) |
            ((i + 1 < len) ? (static_cast<std::uint32_t>(data[i + 1]) << 8) : 0U) |
            ((i + 2 < len) ? static_cast<std::uint32_t>(data[i + 2]) : 0U);
        out.push_back(kTable[(n >> 18) & 63]);
        out.push_back(kTable[(n >> 12) & 63]);
        out.push_back((i + 1 < len) ? kTable[(n >> 6) & 63] : '=');
        out.push_back((i + 2 < len) ? kTable[n & 63] : '=');
    }
    return out;
}

inline std::string computeWsAccept(const std::string& clientKey) {
    const std::string combined = clientKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    const auto hash = sha1(combined);
    return base64Encode(hash.data(), hash.size());
}

inline std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline std::string trim(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

inline std::vector<std::uint8_t> buildWsTextFrame(const std::string& payload) {
    std::vector<std::uint8_t> frame;
    frame.push_back(0x81); // FIN + text frame
    const std::size_t len = payload.size();
    if (len < 126) {
        frame.push_back(static_cast<std::uint8_t>(len));
    } else if (len < 65536) {
        frame.push_back(126);
        frame.push_back(static_cast<std::uint8_t>((len >> 8) & 0xFF));
        frame.push_back(static_cast<std::uint8_t>(len & 0xFF));
    } else {
        frame.push_back(127);
        for (int i = 7; i >= 0; --i) {
            frame.push_back(static_cast<std::uint8_t>((len >> (i * 8)) & 0xFF));
        }
    }
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

} // namespace detail

/**
 * @brief Lightweight C++20 POSIX HTTP/1.1 + RFC 6455 WebSocket server.
 */
class HttpWsServer {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;

    HttpWsServer() = default;
    ~HttpWsServer() { stop(); }

    void route(const std::string& method, const std::string& path, Handler handler) {
        routes_[method + " " + path] = std::move(handler);
    }

    bool start(int port) {
        if (running_.load()) return true;
        listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd_ < 0) return false;

        int opt = 1;
        ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(static_cast<std::uint16_t>(port));

        if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            ::close(listenFd_);
            listenFd_ = -1;
            return false;
        }
        if (::listen(listenFd_, 32) < 0) {
            ::close(listenFd_);
            listenFd_ = -1;
            return false;
        }

        running_.store(true);
        acceptThread_ = std::thread(&HttpWsServer::acceptLoop, this);
        return true;
    }

    void stop() {
        if (!running_.exchange(false)) return;
        if (listenFd_ >= 0) {
            ::shutdown(listenFd_, SHUT_RDWR);
            ::close(listenFd_);
            listenFd_ = -1;
        }
        {
            std::lock_guard<std::mutex> lock(wsMutex_);
            for (int fd : wsClients_) {
                ::shutdown(fd, SHUT_RDWR);
                ::close(fd);
            }
            wsClients_.clear();
        }
        if (acceptThread_.joinable()) acceptThread_.join();
    }

    void broadcastWs(const std::string& text) {
        const auto frame = detail::buildWsTextFrame(text);
        std::lock_guard<std::mutex> lock(wsMutex_);
        for (auto it = wsClients_.begin(); it != wsClients_.end();) {
            std::size_t totalSent = 0;
            bool ok = true;
            while (totalSent < frame.size()) {
                int flags = 0;
#ifdef MSG_NOSIGNAL
                flags = MSG_NOSIGNAL;
#endif
                const ssize_t sent = ::send(*it,
                                            frame.data() + totalSent,
                                            frame.size() - totalSent,
                                            flags);
                if (sent <= 0) {
                    ok = false;
                    break;
                }
                totalSent += static_cast<std::size_t>(sent);
            }
            if (!ok) {
                ::close(*it);
                it = wsClients_.erase(it);
            } else {
                ++it;
            }
        }
    }

    [[nodiscard]] std::size_t wsClientCount() const {
        std::lock_guard<std::mutex> lock(wsMutex_);
        return wsClients_.size();
    }

private:
    void acceptLoop() {
        while (running_.load()) {
            sockaddr_in cliAddr{};
            socklen_t cliLen = sizeof(cliAddr);
            const int clientFd = ::accept(listenFd_, reinterpret_cast<sockaddr*>(&cliAddr), &cliLen);
            if (clientFd < 0) {
                if (!running_.load()) break;
                continue;
            }
#ifdef SO_NOSIGPIPE
            int noSigPipe = 1;
            ::setsockopt(clientFd, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe));
#endif
            // Prevent slow/half-open clients from ever blocking telemetry broadcasts
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 200000; // 200 ms send/recv timeout
            ::setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
            std::thread(&HttpWsServer::handleClient, this, clientFd).detach();
        }
    }

    void handleClient(int fd) {
        std::string raw;
        raw.reserve(4096);
        char buf[2048];
        std::size_t headerEnd = std::string::npos;

        while (headerEnd == std::string::npos && raw.size() < 65536) {
            const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) {
                ::close(fd);
                return;
            }
            raw.append(buf, static_cast<std::size_t>(n));
            headerEnd = raw.find("\r\n\r\n");
        }
        if (headerEnd == std::string::npos) {
            ::close(fd);
            return;
        }

        HttpRequest req{};
        std::istringstream headerStream(raw.substr(0, headerEnd));
        std::string requestLine;
        std::getline(headerStream, requestLine);
        {
            std::istringstream rls(requestLine);
            std::string version;
            rls >> req.method >> req.path >> version;
            const auto qpos = req.path.find('?');
            if (qpos != std::string::npos) req.path = req.path.substr(0, qpos);
        }

        std::string line;
        while (std::getline(headerStream, line)) {
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
                req.headers[detail::toLower(detail::trim(line.substr(0, colon)))] =
                    detail::trim(line.substr(colon + 1));
            }
        }

        // Check WebSocket upgrade for /ws/telemetry
        if (req.path == "/ws/telemetry" &&
            req.headers.contains("sec-websocket-key")) {
            const std::string accept = detail::computeWsAccept(req.headers.at("sec-websocket-key"));
            const std::string handshake =
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
            if (::send(fd, handshake.data(), handshake.size(), 0) <= 0) {
                ::close(fd);
                return;
            }
            {
                std::lock_guard<std::mutex> lock(wsMutex_);
                wsClients_.push_back(fd);
            }
            // Keep fd alive in wsClients_ until disconnect/stop
            return;
        }

        // Read HTTP body if Content-Length present
        std::size_t contentLength = 0;
        if (req.headers.contains("content-length")) {
            try {
                contentLength = std::stoull(req.headers.at("content-length"));
            } catch (...) {
                contentLength = 0;
            }
        }
        req.body = raw.substr(headerEnd + 4);
        while (req.body.size() < contentLength && req.body.size() < 1'048'576) {
            const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
            if (n <= 0) break;
            req.body.append(buf, static_cast<std::size_t>(n));
        }
        if (req.body.size() > contentLength) {
            req.body.resize(contentLength);
        }

        HttpResponse resp{};
        if (req.method == "OPTIONS") {
            resp.status = 204;
            resp.body = "";
        } else {
            const auto it = routes_.find(req.method + " " + req.path);
            if (it != routes_.end()) {
                resp = it->second(req);
            } else {
                resp.status = 404;
                resp.body = R"({"error":"Not found"})";
            }
        }

        const char* statusText = (resp.status == 200) ? "OK" :
                                 (resp.status == 201) ? "Created" :
                                 (resp.status == 204) ? "No Content" :
                                 (resp.status == 400) ? "Bad Request" :
                                 (resp.status == 404) ? "Not Found" : "Internal Server Error";
        std::ostringstream oss;
        oss << "HTTP/1.1 " << resp.status << " " << statusText << "\r\n"
            << "Content-Type: " << resp.contentType << "\r\n"
            << "Content-Length: " << resp.body.size() << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
            << "Access-Control-Allow-Headers: Content-Type\r\n"
            << "Connection: close\r\n\r\n"
            << resp.body;
        const std::string out = oss.str();
        ::send(fd, out.data(), out.size(), 0);
        ::close(fd);
    }

    int listenFd_{-1};
    std::atomic<bool> running_{false};
    std::thread acceptThread_;
    std::unordered_map<std::string, Handler> routes_;
    mutable std::mutex wsMutex_;
    std::vector<int> wsClients_;
};

} // namespace autosimx::backend
