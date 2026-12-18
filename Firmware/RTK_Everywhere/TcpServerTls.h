/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
TcpServerTls.h

  TLS support for the TCP server. See TcpServerTls.ino.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifndef __TCP_SERVER_TLS_H__
#define __TCP_SERVER_TLS_H__

#ifdef COMPILE_TCP_SERVER

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/pk.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

// Room for the client token line: "rtk_" + 64 hex digits, with space for a CR and some slack
#define TCP_SERVER_TLS_TOKEN_LINE_SIZE 80

// Result of TlsServerClient::tlsHandshake() and tcpServerTlsReadToken()
enum TlsHandshakeResult
{
    TLS_HANDSHAKE_FAILED = -1,
    TLS_HANDSHAKE_IN_PROGRESS = 0,
    TLS_HANDSHAKE_DONE = 1,
};

//----------------------------------------
// A TCP server client connection that runs TLS over the accepted socket.
//
// The TCP server code uses NetworkClient pointers. This class overrides the
// read, write and connection calls so the rest of TcpServer.ino works with
// either plain or TLS clients.
//
// The socket is used without blocking: tlsHandshake() is called from the main
// loop until it reports done or failed. The GNSS data task writes while the main
// loop reads, so a mutex guards the TLS session.
//----------------------------------------
class TlsServerClient : public NetworkClient
{
  private:
    mbedtls_ssl_context _ssl;
    bool _sslAllocated;      // mbedtls_ssl_setup() succeeded
    bool _handshakeDone;     // Data may flow
    bool _failed;            // A TLS or socket error ended the session
    int _peekByte;           // -1 when no byte was peeked
    SemaphoreHandle_t _mutex;

    void tlsFree();
    static int bioSend(void *ctx, const unsigned char *buf, size_t len);
    static int bioRecv(void *ctx, unsigned char *buf, size_t len);

  public:
    TlsServerClient(const NetworkClient &client);
    ~TlsServerClient();

    bool tlsBegin(mbedtls_ssl_config *config);
    TlsHandshakeResult tlsHandshake(int *mbedtlsError);

    int available() override;
    uint8_t connected() override;
    int peek() override;
    int read() override;
    int read(uint8_t *buffer, size_t size) override;
    void stop() override;
    size_t write(uint8_t data) override;
    size_t write(const uint8_t *buffer, size_t size) override;
    using Print::write;
};

#endif // COMPILE_TCP_SERVER

#endif // __TCP_SERVER_TLS_H__
