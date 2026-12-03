// Linux simulation of HAL::Mifare.
//
// The "reader" is a TCP server. A client connection == a card put on the reader,
// closing the connection == card removed. Every call the app makes through
// AOP::IMifare is relayed to the client (the simulated card), see mifare_card.py.
//
// Listening port: env MIFARE_SIM_PORT (default 5555)
// Bind address:   env MIFARE_SIM_BIND (default 127.0.0.1)
//
// Wire protocol (binary):
//   request : cmd(1) len(1) payload(len)
//   response: status(1) len(1) payload(len)
//
//   CMD_DETECT (1)  payload: -                    reply status: 0 OK, 1 no serial, 2 wrong card type
//                                                 reply payload: UID (informational)
//   CMD_AUTH_A (2)  payload: firstBlock, key[6]   reply status: MFRC522 status code
//   CMD_READ   (3)  payload: block                reply status + 16 data bytes
//   CMD_WRITE  (4)  payload: block, data[16]      reply status

#include "hal/mifare.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iomanip>

namespace HAL {

namespace {

enum Cmd : uint8_t {
    CMD_DETECT = 1,
    CMD_AUTH_A = 2,
    CMD_READ = 3,
    CMD_WRITE = 4,
};

// Same numeric values as MFRC522Constants::StatusCode, so app code behaves identically.
enum Status : uint8_t {
    STATUS_OK = 0,
    STATUS_ERROR = 1,
    STATUS_TIMEOUT = 3,
    STATUS_NO_ROOM = 4,
};

constexpr int IO_TIMEOUT_MS = 2000;
constexpr int ACCEPT_WAIT_MS = 50; // how long DetectCard() blocks waiting for a card
constexpr uint8_t READ_SIZE = 16; // CRC bytes are not simulated

int g_listen = -1;
int g_client = -1;

struct Reply {
    uint8_t status;
    uint8_t len;
    uint8_t data[255];
};

void DropClient()
{
    if (g_client >= 0) {
        close(g_client);
        g_client = -1;
        std::cerr << "[mifare] card removed\n";
    }
}

bool SendAll(const uint8_t *buf, size_t n)
{
    while (n) {
        ssize_t k = send(g_client, buf, n, MSG_NOSIGNAL);
        if (k <= 0) {
            return false;
        }
        buf += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

bool RecvAll(uint8_t *buf, size_t n)
{
    while (n) {
        // The socket has SO_RCVTIMEO set, so this fails with EAGAIN on timeout.
        ssize_t k = recv(g_client, buf, n, 0);
        if (k < 0 && errno == EINTR) {
            continue;
        }
        if (k <= 0) {
            return false;
        }
        buf += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

// Send a command to the simulated card and wait for its reply.
// On any I/O problem the card is considered lost.
bool Transact(uint8_t cmd, const uint8_t *payload, uint8_t plen, Reply &r)
{
    if (g_client < 0) {
        return false;
    }
    const uint8_t hdr[2] = {cmd, plen};
    if (!SendAll(hdr, 2) || (plen && !SendAll(payload, plen)) ||
        !RecvAll(&r.status, 1) || !RecvAll(&r.len, 1) ||
        (r.len && !RecvAll(r.data, r.len))) {
        DropClient();
        return false;
    }
    return true;
}

bool ClientAlive()
{
    // Non-blocking peek: 0 = peer closed, EAGAIN = still connected and idle.
    char c;
    ssize_t k = recv(g_client, &c, 1, MSG_PEEK | MSG_DONTWAIT);
    if (k == 0) {
        return false;
    }
    if (k < 0) {
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    }
    return true;
}

// Wait up to timeoutMs for an incoming connection; returns the new fd or -1.
int AcceptWait(int timeoutMs)
{
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(g_listen, &rfds);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    if (select(g_listen + 1, &rfds, nullptr, nullptr, &tv) <= 0) {
        return -1;
    }
    return accept(g_listen, nullptr, nullptr); // listening socket is non-blocking
}

} // namespace

struct MifareClassic : AOP::IMifare
{
    uint8_t BlockToSector(uint8_t block) const override
    {
        return block / 4;
    }

    uint8_t AuthenticateSectorWithKeyA(uint8_t sector, const uint8_t *key) override
    {
        uint8_t payload[7];
        payload[0] = static_cast<uint8_t>(sector * 4); // first block, like the real driver
        memcpy(payload + 1, key, 6);

        Reply r;
        if (!Transact(CMD_AUTH_A, payload, sizeof(payload), r)) {
            return STATUS_TIMEOUT; // card lost
        }
        if (r.status != STATUS_OK) {
            std::cerr << "[mifare] auth failed: " << r.status << "\n";
        }
        return r.status;
    }

    uint8_t ReadBlock(uint8_t block, uint8_t *data, uint8_t &dataSize) override
    {
        if (dataSize < READ_SIZE) {
            return STATUS_NO_ROOM;
        }
        Reply r;
        if (!Transact(CMD_READ, &block, 1, r)) {
            return STATUS_TIMEOUT;
        }
        if (r.status != STATUS_OK) {
            std::cerr << "[mifare] read failed: " << r.status << "\n";
            return r.status;
        }
        if (r.len != 16) {
            return STATUS_ERROR;
        }
        memcpy(data, r.data, 16);
        dataSize = READ_SIZE;
        return STATUS_OK;
    }

    uint8_t WriteBlock(uint8_t block, const uint8_t *data, uint8_t dataSize) override
    {
        static_assert(IMifare::BLOCK_SIZE == 16, "simulator protocol assumes 16-byte blocks");
        (void)dataSize;
        uint8_t payload[1 + IMifare::BLOCK_SIZE];
        payload[0] = block;
        memcpy(payload + 1, data, IMifare::BLOCK_SIZE);

        Reply r;
        if (!Transact(CMD_WRITE, payload, sizeof(payload), r)) {
            return STATUS_TIMEOUT;
        }
        if (r.status != STATUS_OK) {
            std::cerr << "[mifare] write failed: " << r.status << "\n";
        }
        return r.status;
    }
};

static MifareClassic mifareClassic;

void Mifare::Setup()
{
    signal(SIGPIPE, SIG_IGN);

    // Can be called repeatedly: keep the listening socket, just re-init the "reader",
    // i.e. forget the current card.
    if (g_listen >= 0) {
        DropClient();
        return;
    }

    const char *portEnv = getenv("MIFARE_SIM_PORT");
    const char *bindEnv = getenv("MIFARE_SIM_BIND");
    int port = portEnv ? atoi(portEnv) : 5555;

    g_listen = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen < 0) {
        perror("[mifare] socket");
        return;
    }
    int one = 1;
    setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, bindEnv ? bindEnv : "127.0.0.1", &addr.sin_addr) != 1) {
        std::cerr << "[mifare] bad MIFARE_SIM_BIND\n";
        close(g_listen);
        g_listen = -1;
        return;
    }
    if (bind(g_listen, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0 ||
        listen(g_listen, 1) < 0) {
        perror("[mifare] bind/listen");
        close(g_listen);
        g_listen = -1;
        return;
    }
    fcntl(g_listen, F_SETFL, fcntl(g_listen, F_GETFL, 0) | O_NONBLOCK);
    std::cerr << "[mifare] reader listening on port " << port << "\n";
}

bool Mifare::SelfCheck()
{
    return g_listen >= 0;
}

AOP::IMifare *Mifare::Get()
{
    return &mifareClassic;
}

void Mifare::Reset()
{
    // Reader reset only; the card (connection) stays in the field.
}

AOP::ErrorCode Mifare::DetectCard()
{
    if (g_listen < 0) {
        return AOP::ErrorCode::NO_CARD;
    }

    if (g_client >= 0 && !ClientAlive()) {
        DropClient();
    }

    if (g_client < 0) {
        int fd = AcceptWait(ACCEPT_WAIT_MS);
        if (fd < 0) {
            return AOP::ErrorCode::NO_CARD;
        }
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        timeval tv{IO_TIMEOUT_MS / 1000, (IO_TIMEOUT_MS % 1000) * 1000};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        g_client = fd;
        std::cerr << "[mifare] card presented\n";
    }

    Reply r;
    if (!Transact(CMD_DETECT, nullptr, 0, r)) {
        return AOP::ErrorCode::NO_CARD;
    }
    switch (r.status) {
    case 0:
        std::cerr << "[mifare] card selected, UID:";
        for (uint8_t i = 0; i < r.len; i++) {
            std::cerr << ' ' << std::hex << std::uppercase
                << std::setw(2) << std::setfill('0')
                << static_cast<int>(r.data[i]);
        }
        std::cerr << std::dec << '\n';
        return AOP::ErrorCode::OK;
    case 1:
        return AOP::ErrorCode::NO_SERIAL;
    default:
        return AOP::ErrorCode::WRONG_CARD;
    }
}

void Mifare::StopCard()
{
    if (g_client < 0) {
        return;
    }
    DropClient();
}

} // namespace HAL
