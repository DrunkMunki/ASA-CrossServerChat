#include "Database.h"
#include <winsock2.h>
#include <objbase.h>
#include <mysql.h>
#include <cstring>
#include <stdexcept>

namespace chat {
Event::Event(Message m) : message(std::move(m)) {
    GUID guid{};
    static_assert(sizeof guid == sizeof id);
    if (FAILED(CoCreateGuid(&guid))) throw std::runtime_error("Cannot assign chat event ID");
    std::memcpy(id.data(), &guid, sizeof guid);
}

namespace {
// Avoid exposing credentials, SQL or player data in the ASA log.
[[noreturn]] void fail(unsigned number) {
    throw std::runtime_error("MariaDB error " + std::to_string(number));
}

std::string sqlBytes(const std::string& s) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string out = "X'";
    for (unsigned char b : s) {
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out + "'";
}
}

struct Database::Connection {
    MYSQL* db = mysql_init(nullptr);
    ~Connection() { if (db) mysql_close(db); }

    void option(mysql_option key, const void* value) {
        if (mysql_options(db, key, value)) fail(mysql_errno(db));
    }

    void run(const std::string& sql) {
        if (mysql_real_query(db, sql.data(), static_cast<unsigned long>(sql.size())))
            fail(mysql_errno(db));
    }

    auto select(const std::string& sql) {
        run(sql);
        std::unique_ptr<MYSQL_RES, decltype(&mysql_free_result)> rows(mysql_store_result(db), mysql_free_result);
        if (!rows) fail(mysql_errno(db));
        return rows;
    }
};

Database::Database(const Settings& s)
    : conn(std::make_unique<Connection>()), cluster(sqlBytes(s.cluster)), server(s.server) {
    const auto& cfg = s.db;
    auto db = conn->db;
    if (!db) throw std::runtime_error("MariaDB initialization failed");
    unsigned timeout = 4;
    conn->option(MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    conn->option(MYSQL_OPT_READ_TIMEOUT, &timeout);
    conn->option(MYSQL_OPT_WRITE_TIMEOUT, &timeout);
    conn->option(MYSQL_SET_CHARSET_NAME, "utf8mb4");
    my_bool tls = cfg.tls, reconnect = 0;
    conn->option(MYSQL_OPT_RECONNECT, &reconnect);
    conn->option(MYSQL_OPT_SSL_ENFORCE, &tls);
    conn->option(MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &tls);
    if (tls && !cfg.caFile.empty()) conn->option(MYSQL_OPT_SSL_CA, cfg.caFile.c_str());
    if (!mysql_real_connect(db, cfg.host.c_str(), cfg.user.c_str(), cfg.password.c_str(),
                            cfg.name.c_str(), cfg.port, nullptr, 0))
        fail(mysql_errno(db));
    if (tls && !mysql_get_ssl_cipher(db)) throw std::runtime_error("MariaDB TLS required");
}

Database::~Database() = default;

uint64_t Database::latest() {
    auto rows = conn->select("SELECT last_id FROM asa_chat_sequence WHERE cluster=" + cluster);
    auto row = mysql_fetch_row(rows.get());
    return row ? std::stoull(row[0]) : 0;
}

void Database::publish(const Event& e) {
    auto db = conn->db;
    const std::string sql =
        "INSERT INTO asa_global_chat (cluster,id,event_id,server_name,player_name,tribe_name,message,is_admin) "
        "VALUES (" + cluster + ",LAST_INSERT_ID(),?,?,?,?,?,?) ON DUPLICATE KEY UPDATE event_id=event_id";
    std::unique_ptr<MYSQL_STMT, decltype(&mysql_stmt_close)> stmt(mysql_stmt_init(db), mysql_stmt_close);
    if (!stmt) fail(mysql_errno(db));
    if (mysql_stmt_prepare(stmt.get(), sql.data(), static_cast<unsigned long>(sql.size())))
        fail(mysql_stmt_errno(stmt.get()));
    MYSQL_BIND args[6]{};
    args[0].buffer_type = MYSQL_TYPE_BLOB;
    args[0].buffer = const_cast<unsigned char*>(e.id.data());
    args[0].buffer_length = static_cast<unsigned long>(e.id.size());
    int i = 1;
    for (auto value : {&e.message.server, &e.message.player, &e.message.tribe, &e.message.text}) {
        args[i].buffer_type = MYSQL_TYPE_STRING;
        args[i].buffer = const_cast<char*>(value->data());
        args[i++].buffer_length = static_cast<unsigned long>(value->size());
    }
    unsigned char admin = e.message.admin;
    args[5].buffer_type = MYSQL_TYPE_TINY;
    args[5].buffer = &admin;
    if (mysql_stmt_bind_param(stmt.get(), args)) fail(mysql_stmt_errno(stmt.get()));

    // Auto-increment allocation alone would allow a later id to commit before an earlier one.
    // On error the worker discards this connection, rolling back any open transaction.
    conn->run("START TRANSACTION");
    conn->run("INSERT INTO asa_chat_sequence(cluster,last_id) VALUES(" + cluster +
              ",LAST_INSERT_ID(1)) ON DUPLICATE KEY UPDATE last_id=LAST_INSERT_ID(last_id+1)");
    if (mysql_stmt_execute(stmt.get())) fail(mysql_stmt_errno(stmt.get()));
    conn->run("COMMIT");
}

std::vector<Message> Database::poll(uint64_t& cursor) {
    auto rows = conn->select("SELECT id,server_name,player_name,tribe_name,message,is_admin "
                             "FROM asa_global_chat WHERE cluster=" + cluster + " AND id>" +
                             std::to_string(cursor) + " ORDER BY id LIMIT 64");
    std::vector<Message> incoming;
    while (auto row = mysql_fetch_row(rows.get())) {
        cursor = std::stoull(row[0]);
        if (server == row[1]) continue;
        Message m{row[1], row[2], row[3], row[4], row[5][0] == '1'};
        if (normalize(m)) incoming.push_back(std::move(m));
    }
    return incoming;
}
}
