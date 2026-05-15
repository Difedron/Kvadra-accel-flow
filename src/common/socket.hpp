#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <sys/types.h>

namespace accel {

class Socket {
public:
    Socket() noexcept = default;
    explicit Socket(int fd) noexcept;
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    bool valid() const noexcept;
    int fd() const noexcept;

    void close() noexcept;
    void shutdown_both() noexcept;

    bool send_all(const std::string& data, std::string& error) const;
    bool read_some(char* data, std::size_t size, ssize_t& bytes_read, std::string& error) const;

    static Socket connect_to(const std::string& host, uint16_t port, std::string& error);
    static Socket listen_on(uint16_t port, int backlog, std::string& error);
    Socket accept(std::string& peer, std::string& error) const;

private:
    std::atomic<int> fd_{-1};
};

class LineReader {
public:
    bool read_line(const Socket& socket, std::string& line, std::string& error);

private:
    std::string buffer_;
};

} // namespace accel
