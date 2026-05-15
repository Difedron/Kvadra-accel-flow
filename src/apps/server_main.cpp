#include "common/blocking_queue.hpp"
#include "common/config.hpp"
#include "common/duplicate_filter.hpp"
#include "common/logger.hpp"
#include "common/protocol.hpp"
#include "common/socket.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace {

using namespace accel;

constexpr const char* kComponent = "server";

struct ServerConfig {
    uint16_t port = 5050;
    std::string api_key = "local-demo-secret-change-me";
    int duplicate_precision = 3;
};

class ClientSession : public std::enable_shared_from_this<ClientSession> {
public:
    ClientSession(ClientRole role, Socket socket, LineReader reader, std::string peer)
        : role_(role),
          socket_(std::move(socket)),
          reader_(std::move(reader)),
          peer_(std::move(peer)) {}

    ~ClientSession() {
        stop();
        if (writer_.joinable()) {
            if (writer_.get_id() == std::this_thread::get_id()) {
                writer_.detach();
            } else {
                writer_.join();
            }
        }
    }

    ClientRole role() const { return role_; }
    const std::string& peer() const { return peer_; }

    void start_writer() {
        // Отдельный writer-поток не дает чтению из сокета блокироваться на
        // отправке данных другому узлу.
        writer_ = std::thread([self = shared_from_this()] {
            self->writer_loop();
        });
    }

    bool read_line(std::string& line, std::string& error) {
        return reader_.read_line(socket_, line, error);
    }

    void enqueue_json(std::string line) {
        outbound_.push(with_newline(std::move(line)));
    }

    void stop() {
        if (stopped_.exchange(true)) {
            return;
        }
        outbound_.close();
        socket_.shutdown_both();
        socket_.close();
    }

private:
    void writer_loop() {
        while (auto line = outbound_.pop()) {
            std::string error;
            if (!socket_.send_all(*line, error)) {
                log(LogLevel::Warning, kComponent,
                    role_to_string(role_) + " writer stopped for " + peer_ + ": " + error);
                stop();
                break;
            }
        }
    }

    ClientRole role_;
    Socket socket_;
    LineReader reader_;
    std::string peer_;
    BlockingQueue<std::string> outbound_;
    std::thread writer_;
    std::atomic<bool> stopped_{false};
};

class RelayServer {
public:
    explicit RelayServer(ServerConfig config)
        : config_(std::move(config)),
          duplicate_filter_(config_.duplicate_precision) {}

    int run() {
        std::string error;
        Socket listener = Socket::listen_on(config_.port, 16, error);
        if (!listener.valid()) {
            log(LogLevel::Error, kComponent, error);
            return EXIT_FAILURE;
        }

        log(LogLevel::Info, kComponent,
            "listening on 0.0.0.0:" + std::to_string(config_.port));

        while (true) {
            std::string peer;
            Socket socket = listener.accept(peer, error);
            if (!socket.valid()) {
                log(LogLevel::Warning, kComponent, error);
                continue;
            }

            std::thread(&RelayServer::handle_connection, this, std::move(socket), peer).detach();
        }
    }

private:
    void handle_connection(Socket socket, const std::string& peer) {
        LineReader reader;
        std::string line;
        std::string error;
        if (!reader.read_line(socket, line, error)) {
            log(LogLevel::Warning, kComponent, "handshake read failed from " + peer + ": " + error);
            return;
        }

        HelloMessage hello;
        if (!parse_hello(line, hello, error)) {
            log(LogLevel::Warning, kComponent, "bad handshake from " + peer + ": " + error);
            return;
        }

        // Ключ проверяется до регистрации клиента: неподтвержденное соединение
        // не попадает в рабочие слоты node_a/node_b.
        if (hello.api_key != config_.api_key) {
            log(LogLevel::Warning, kComponent,
                "security: invalid API key from " + peer + " as " + role_to_string(hello.role));
            return;
        }

        auto session = std::make_shared<ClientSession>(
                hello.role, std::move(socket), std::move(reader), peer);

        register_session(session);
        session->start_writer();

        log(LogLevel::Info, kComponent,
            role_to_string(hello.role) + " connected from " + peer);

        if (hello.role == ClientRole::NodeA) {
            read_from_node_a(session);
        } else {
            read_from_node_b(session);
        }

        unregister_session(session);
        session->stop();
        log(LogLevel::Info, kComponent,
            role_to_string(hello.role) + " disconnected from " + peer);
    }

    void read_from_node_a(const std::shared_ptr<ClientSession>& session) {
        std::string line;
        std::string error;

        while (session->read_line(line, error)) {
            AccelPacket packet;
            if (!parse_accel(line, packet, error)) {
                log(LogLevel::Warning, kComponent,
                    "invalid accel packet from " + session->peer() + ": " + error);
                continue;
            }

            bool accepted = false;
            {
                std::lock_guard<std::mutex> lock(filter_mutex_);
                accepted = duplicate_filter_.accept(packet);
            }

            if (!accepted) {
                log(LogLevel::Debug, kComponent,
                    "duplicate accel packet dropped at timestamp " +
                            std::to_string(packet.timestamp));
                continue;
            }

            // Узел B получает только валидированные данные. Сырые дубликаты не
            // уходят дальше сервера, поэтому обработчик остается простым.
            forward_to(ClientRole::NodeB, serialize_accel(packet));
        }

        log(LogLevel::Warning, kComponent,
            "node_a read loop ended for " + session->peer() + ": " + error);
    }

    void read_from_node_b(const std::shared_ptr<ClientSession>& session) {
        std::string line;
        std::string error;

        while (session->read_line(line, error)) {
            AccelModule module;
            if (!parse_module(line, module, error)) {
                log(LogLevel::Warning, kComponent,
                    "invalid module packet from " + session->peer() + ": " + error);
                continue;
            }

            forward_to(ClientRole::NodeA, serialize_module(module));
        }

        log(LogLevel::Warning, kComponent,
            "node_b read loop ended for " + session->peer() + ": " + error);
    }

    void register_session(const std::shared_ptr<ClientSession>& session) {
        std::shared_ptr<ClientSession> old;
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            auto& slot = session->role() == ClientRole::NodeA ? node_a_ : node_b_;
            old = slot;
            slot = session;

            if (session->role() == ClientRole::NodeA) {
                // При новом источнике сбрасываем состояние фильтра, чтобы первое
                // измерение после переподключения не сравнивалось со старым потоком.
                std::lock_guard<std::mutex> filter_lock(filter_mutex_);
                duplicate_filter_.reset();
            }
        }

        if (old) {
            log(LogLevel::Warning, kComponent,
                "replacing previous " + role_to_string(session->role()) +
                        " connection from " + old->peer());
            old->stop();
        }
    }

    void unregister_session(const std::shared_ptr<ClientSession>& session) {
        std::lock_guard<std::mutex> lock(clients_mutex_);
        auto& slot = session->role() == ClientRole::NodeA ? node_a_ : node_b_;
        if (slot == session) {
            slot.reset();
        }
    }

    void forward_to(ClientRole role, std::string json_line) {
        std::shared_ptr<ClientSession> target;
        {
            std::lock_guard<std::mutex> lock(clients_mutex_);
            target = role == ClientRole::NodeA ? node_a_ : node_b_;
        }

        if (!target) {
            log(LogLevel::Warning, kComponent,
                "cannot forward to " + role_to_string(role) + ": client is not connected");
            return;
        }

        target->enqueue_json(std::move(json_line));
    }

    ServerConfig config_;
    DuplicateFilter duplicate_filter_;
    std::mutex filter_mutex_;
    std::mutex clients_mutex_;
    std::shared_ptr<ClientSession> node_a_;
    std::shared_ptr<ClientSession> node_b_;
};

void print_help() {
    std::cout
            << "Usage: accel_server [--config configs/server.conf] [--port 5050] "
               "[--api_key KEY] [--duplicate_precision 3]\n";
}

ServerConfig load_config(int argc, char** argv) {
    const CliOptions cli = CliOptions::parse(argc, argv);
    if (cli.has("help")) {
        print_help();
        std::exit(EXIT_SUCCESS);
    }

    const std::string config_path = choose_string(cli, {}, "config", "");
    const KeyValueConfig file_config =
            config_path.empty() ? KeyValueConfig{} : KeyValueConfig::load_required(config_path);

    ServerConfig config;
    config.port = static_cast<uint16_t>(choose_int(cli, file_config, "port", config.port));
    config.api_key = choose_string(cli, file_config, "api_key", config.api_key);
    config.duplicate_precision =
            choose_int(cli, file_config, "duplicate_precision", config.duplicate_precision);
    return config;
}

} // namespace

int main(int argc, char** argv) {
    try {
        RelayServer server(load_config(argc, argv));
        return server.run();
    } catch (const std::exception& ex) {
        accel::log(accel::LogLevel::Error, kComponent, ex.what());
        return EXIT_FAILURE;
    }
}
