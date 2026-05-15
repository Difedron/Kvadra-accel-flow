#include "common/socket.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace accel {
namespace {

std::string errno_message(const std::string& prefix) {
    return prefix + ": " + std::strerror(errno);
}

void configure_socket(int fd) {
#ifdef SO_NOSIGPIPE
    int enabled = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled));
#else
    (void) fd;
#endif
}

} // namespace

Socket::Socket(int fd) noexcept
    : fd_(fd) {}

Socket::~Socket() {
    close();
}

Socket::Socket(Socket&& other) noexcept
    : fd_(other.fd_.exchange(-1)) {}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();
        fd_.store(other.fd_.exchange(-1));
    }
    return *this;
}

bool Socket::valid() const noexcept {
    return fd_.load() >= 0;
}

int Socket::fd() const noexcept {
    return fd_.load();
}

void Socket::close() noexcept {
    const int current = fd_.exchange(-1);
    if (current >= 0) {
        ::close(current);
    }
}

void Socket::shutdown_both() noexcept {
    const int current = fd_.load();
    if (current >= 0) {
        ::shutdown(current, SHUT_RDWR);
    }
}

bool Socket::send_all(const std::string& data, std::string& error) const {
    const char* cursor = data.data();
    std::size_t remaining = data.size();

    // send() не обязан отправить весь буфер за один вызов, поэтому досылаем
    // сообщение до конца или возвращаем понятную ошибку.
    while (remaining > 0) {
        const int current = fd_.load();
        if (current < 0) {
            error = "socket is closed";
            return false;
        }

        const ssize_t sent = ::send(current, cursor, remaining, MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = errno_message("send failed");
            return false;
        }
        if (sent == 0) {
            error = "send returned zero bytes";
            return false;
        }

        cursor += sent;
        remaining -= static_cast<std::size_t>(sent);
    }

    return true;
}

bool Socket::read_some(char* data,
                       std::size_t size,
                       ssize_t& bytes_read,
                       std::string& error) const {
    const int current = fd_.load();
    if (current < 0) {
        error = "socket is closed";
        return false;
    }

    while (true) {
        bytes_read = ::recv(current, data, size, 0);
        if (bytes_read < 0 && errno == EINTR) {
            continue;
        }
        break;
    }

    if (bytes_read < 0) {
        error = errno_message("recv failed");
        return false;
    }

    return true;
}

Socket Socket::connect_to(const std::string& host, uint16_t port, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* result = nullptr;
    const std::string port_text = std::to_string(port);
    const int rc = ::getaddrinfo(host.c_str(), port_text.c_str(), &hints, &result);
    if (rc != 0) {
        error = "getaddrinfo failed: " + std::string(::gai_strerror(rc));
        return {};
    }

    Socket socket;
    for (addrinfo* item = result; item != nullptr; item = item->ai_next) {
        const int fd = ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
        if (fd < 0) {
            continue;
        }
        configure_socket(fd);

        if (::connect(fd, item->ai_addr, item->ai_addrlen) == 0) {
            socket = Socket(fd);
            break;
        }

        ::close(fd);
    }

    ::freeaddrinfo(result);

    if (!socket.valid()) {
        error = errno_message("connect failed");
    }
    return socket;
}

Socket Socket::listen_on(uint16_t port, int backlog, std::string& error) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        error = errno_message("socket failed");
        return {};
    }
    configure_socket(fd);

    int enabled = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) < 0) {
        error = errno_message("setsockopt SO_REUSEADDR failed");
        ::close(fd);
        return {};
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);

    if (::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        error = errno_message("bind failed");
        ::close(fd);
        return {};
    }

    if (::listen(fd, backlog) < 0) {
        error = errno_message("listen failed");
        ::close(fd);
        return {};
    }

    return Socket(fd);
}

Socket Socket::accept(std::string& peer, std::string& error) const {
    sockaddr_in address{};
    socklen_t length = sizeof(address);

    int client_fd = -1;
    while (true) {
        client_fd = ::accept(fd_.load(), reinterpret_cast<sockaddr*>(&address), &length);
        if (client_fd < 0 && errno == EINTR) {
            continue;
        }
        break;
    }

    if (client_fd < 0) {
        error = errno_message("accept failed");
        return {};
    }
    configure_socket(client_fd);

    char text[INET_ADDRSTRLEN] = {};
    ::inet_ntop(AF_INET, &address.sin_addr, text, sizeof(text));
    peer = std::string(text) + ":" + std::to_string(ntohs(address.sin_port));
    return Socket(client_fd);
}

bool LineReader::read_line(const Socket& socket, std::string& line, std::string& error) {
    line.clear();

    while (true) {
        const auto newline = buffer_.find('\n');
        if (newline != std::string::npos) {
            // TCP — поток байт: один recv может вернуть половину сообщения или
            // несколько сообщений сразу. Буфер сохраняет все, что пришло после '\n'.
            line = buffer_.substr(0, newline);
            buffer_.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return true;
        }

        char chunk[4096];
        ssize_t bytes_read = 0;
        if (!socket.read_some(chunk, sizeof(chunk), bytes_read, error)) {
            return false;
        }
        if (bytes_read == 0) {
            error = "peer closed connection";
            return false;
        }

        buffer_.append(chunk, static_cast<std::size_t>(bytes_read));
        if (buffer_.size() > 1024 * 1024) {
            error = "line is too large";
            return false;
        }
    }
}

} // namespace accel
