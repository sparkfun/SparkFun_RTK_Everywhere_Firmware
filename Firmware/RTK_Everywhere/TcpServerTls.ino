/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
TcpServerTls.ino

  TLS for the TCP server (settings.tcpServerUseTls).

  The device acts like an HTTPS server: it proves its identity with a certificate
  and encrypts the connection. The certificate is self-signed, so a client trusts
  it by pinning it: load the certificate (or its SHA-256 fingerprint) into the
  client.

  Clients prove who they are with a client token, a secret unique to the device.
  Pairing creates it:

      $SPEXE,TCPPAIR*hh  ->  $SPEXE,TCPPAIR,rtk_<64 hex digits>,<fingerprint>,OK*hh

  The reply is the only time the token is shown: the device keeps just its
  SHA-256 hash. Pairing turns TLS on and restarts the server. Pairing again
  replaces the token, and $SPEXE,TCPUNPAIR deletes it. Either drops the connected
  clients. With TLS on and no token, every client is refused.

  Pairing works over USB, Bluetooth, or the plain TCP connection ('+++' then the
  command mode). Over plain TCP the token crosses the network unencrypted once,
  like the first SSH connection to a host.

  A client connects, completes the TLS handshake while checking that the server
  certificate's SHA-256 fingerprint matches, then sends the token followed by LF
  (CR LF is fine) within TCP_SERVER_TLS_TOKEN_TIMEOUT. The device sends nothing in
  reply: data starts to flow. A wrong, missing or late token closes the
  connection.

  The P-256 key and certificate are created the first time TLS is used and kept
  in LittleFS, so the identity survives reboots and firmware updates. A factory
  reset (which formats LittleFS) or the menu's new certificate option replaces
  them, and clients must then pin the new certificate.

  TLS needs about 40KB per connection, so it requires PSRAM. It is used only when
  the TCP server runs in TCP server mode, not as the NTRIP caster.

  Testing from a PC:

      openssl s_client -connect <device IP>:2948 -CAfile rtk.pem

  where rtk.pem holds the certificate printed by the TCP/UDP menu. Expect
  "Verify return code: 0 (ok)", then type the token and press Enter: NMEA
  follows. Add -verify_hostname only when the certificate's name matches the
  host used to connect.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_TCP_SERVER

#include <mbedtls/net_sockets.h> // MBEDTLS_ERR_NET_* values for the socket callbacks
#include <esp_random.h>       // esp_fill_random for the client token
#include <mbedtls/sha256.h>

//----------------------------------------
// Constants
//----------------------------------------

#define TCP_SERVER_TLS_HANDSHAKE_TIMEOUT (10 * 1000) // Milliseconds allowed for a client to finish the handshake
#define TCP_SERVER_TLS_WRITE_TIMEOUT (1 * 1000)      // Milliseconds a write may wait for socket space
#define TCP_SERVER_TLS_PEM_SIZE 2048                 // A P-256 certificate PEM is under 1KB, the key about 250 bytes
#define TCP_SERVER_TLS_TOKEN_TIMEOUT (5 * 1000)      // Milliseconds allowed after the handshake to send the token
#define TCP_SERVER_TLS_TOKEN_PREFIX "rtk_"           // Marks the text as a token for people and secret scanners
#define TCP_SERVER_TLS_TOKEN_RANDOM_BYTES 32         // 256 bits, written as 64 hex digits after the prefix

static const char *tcpServerTlsCertFileName = "/tcpServerTlsCert.pem";
static const char *tcpServerTlsKeyFileName = "/tcpServerTlsKey.pem";
static const char *tcpServerTlsTokenFileName = "/tcpServerTlsToken.txt"; // "<SHA-256 hex>,<created epoch>"

// AEAD suites only. TLS 1.2 CBC suites draw a random IV for every record, and the
// random number generator is not thread safe in this build (no MBEDTLS_THREADING_C),
// while records are written from the GNSS data task.
static const int tcpServerTlsCiphersuites[] = {
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
    0, // End of list
};

//----------------------------------------
// Locals
//----------------------------------------

// Shared by all TLS clients of the running server. Set up by tcpServerTlsStart and
// released by tcpServerTlsStop after the clients are gone.
static bool tcpServerTlsReady;
static mbedtls_ssl_config tcpServerTlsConfig;
static mbedtls_x509_crt tcpServerTlsCert;
static mbedtls_pk_context tcpServerTlsKey;
static mbedtls_entropy_context tcpServerTlsEntropy;
static mbedtls_ctr_drbg_context tcpServerTlsDrbg;

// Client token, cached from tcpServerTlsTokenFileName
static bool tcpServerTlsTokenCached;           // The file was read
static bool tcpServerTlsTokenPresent;          // A token is paired
static uint8_t tcpServerTlsTokenHash[32];      // SHA-256 of the token text
static uint32_t tcpServerTlsTokenCreated;      // Epoch seconds, 0 when the clock was not set
static uint32_t tcpServerTlsTokenLastUsedMsec; // millis() of the last accepted token, 0 when not used since boot
static bool tcpServerTlsTokenNew;              // Token was created since boot, so it has never been used

//----------------------------------------
// TlsServerClient
//----------------------------------------

//----------------------------------------
// Take over the socket of a client returned by NetworkServer::accept()
//----------------------------------------
TlsServerClient::TlsServerClient(const NetworkClient &client)
    : NetworkClient(client), _sslAllocated(false), _handshakeDone(false), _failed(false), _peekByte(-1)
{
    mbedtls_ssl_init(&_ssl);
    _mutex = xSemaphoreCreateMutex();
}

//----------------------------------------
TlsServerClient::~TlsServerClient()
{
    if (_mutex)
    {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        tlsFree();
        xSemaphoreGive(_mutex);
        vSemaphoreDelete(_mutex);
    }
    else
        tlsFree();
}

//----------------------------------------
// Release the TLS session. Called with the mutex held.
//----------------------------------------
void TlsServerClient::tlsFree()
{
    mbedtls_ssl_free(&_ssl);
    mbedtls_ssl_init(&_ssl);
    _sslAllocated = false;
    _handshakeDone = false;
}

//----------------------------------------
// Socket send callback for mbedtls. Never blocks.
//----------------------------------------
int TlsServerClient::bioSend(void *ctx, const unsigned char *buf, size_t len)
{
    int socket = ((TlsServerClient *)ctx)->fd();
    if (socket < 0)
        return MBEDTLS_ERR_NET_CONN_RESET;

    int bytes = send(socket, buf, len, MSG_DONTWAIT);
    if (bytes >= 0)
        return bytes;
    if ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR))
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    if ((errno == EPIPE) || (errno == ECONNRESET))
        return MBEDTLS_ERR_NET_CONN_RESET;
    return MBEDTLS_ERR_NET_SEND_FAILED;
}

//----------------------------------------
// Socket receive callback for mbedtls. Never blocks.
//----------------------------------------
int TlsServerClient::bioRecv(void *ctx, unsigned char *buf, size_t len)
{
    int socket = ((TlsServerClient *)ctx)->fd();
    if (socket < 0)
        return MBEDTLS_ERR_NET_CONN_RESET;

    int bytes = recv(socket, buf, len, MSG_DONTWAIT);
    if (bytes > 0)
        return bytes;
    if (bytes == 0)
        return MBEDTLS_ERR_NET_CONN_RESET; // The client closed the connection
    if ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR))
        return MBEDTLS_ERR_SSL_WANT_READ;
    if ((errno == EPIPE) || (errno == ECONNRESET))
        return MBEDTLS_ERR_NET_CONN_RESET;
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

//----------------------------------------
// Create the TLS session. Returns true when the handshake can start.
//----------------------------------------
bool TlsServerClient::tlsBegin(mbedtls_ssl_config *config)
{
    if ((_mutex == nullptr) || (config == nullptr))
        return false;

    if (mbedtls_ssl_setup(&_ssl, config) != 0)
    {
        _failed = true;
        return false;
    }
    _sslAllocated = true;
    mbedtls_ssl_set_bio(&_ssl, this, bioSend, bioRecv, nullptr);
    return true;
}

//----------------------------------------
// Advance the handshake as far as the received data allows. Call from the main
// loop until it returns TLS_HANDSHAKE_DONE or TLS_HANDSHAKE_FAILED. On failure
// mbedtlsError holds the mbedtls error code.
//----------------------------------------
TlsHandshakeResult TlsServerClient::tlsHandshake(int *mbedtlsError)
{
    int status;

    *mbedtlsError = 0;
    if (_failed || (_sslAllocated == false))
        return TLS_HANDSHAKE_FAILED;
    if (_handshakeDone)
        return TLS_HANDSHAKE_DONE;

    xSemaphoreTake(_mutex, portMAX_DELAY);
    status = mbedtls_ssl_handshake(&_ssl);
    xSemaphoreGive(_mutex);

    if (status == 0)
    {
        _handshakeDone = true;
        return TLS_HANDSHAKE_DONE;
    }
    if ((status == MBEDTLS_ERR_SSL_WANT_READ) || (status == MBEDTLS_ERR_SSL_WANT_WRITE))
        return TLS_HANDSHAKE_IN_PROGRESS;

    *mbedtlsError = status;
    _failed = true;
    return TLS_HANDSHAKE_FAILED;
}

//----------------------------------------
// Return the number of decrypted bytes ready to read
//----------------------------------------
int TlsServerClient::available()
{
    int count = (_peekByte >= 0) ? 1 : 0;

    if ((_handshakeDone == false) || _failed)
        return count;

    xSemaphoreTake(_mutex, portMAX_DELAY);
    if (mbedtls_ssl_get_bytes_avail(&_ssl) == 0)
    {
        // Process any received record without consuming application data
        int status = mbedtls_ssl_read(&_ssl, nullptr, 0);
        if ((status < 0) && (status != MBEDTLS_ERR_SSL_WANT_READ) && (status != MBEDTLS_ERR_SSL_WANT_WRITE))
            _failed = true; // Includes the client's close notify
    }
    count += mbedtls_ssl_get_bytes_avail(&_ssl);
    xSemaphoreGive(_mutex);
    return count;
}

//----------------------------------------
// The connection is up while the socket is open and TLS has not failed
//----------------------------------------
uint8_t TlsServerClient::connected()
{
    if (_failed)
        return 0;
    return NetworkClient::connected();
}

//----------------------------------------
int TlsServerClient::peek()
{
    if (_peekByte < 0)
    {
        uint8_t data;
        if (read(&data, 1) == 1)
            _peekByte = data;
    }
    return _peekByte;
}

//----------------------------------------
int TlsServerClient::read()
{
    uint8_t data;
    if (read(&data, 1) == 1)
        return data;
    return -1;
}

//----------------------------------------
// Read decrypted data. Returns the byte count, or -1 when no data is ready.
//----------------------------------------
int TlsServerClient::read(uint8_t *buffer, size_t size)
{
    int status;
    size_t total = 0;

    if ((buffer == nullptr) || (size == 0))
        return 0;

    if (_peekByte >= 0)
    {
        buffer[total++] = (uint8_t)_peekByte;
        _peekByte = -1;
    }

    if ((total < size) && _handshakeDone && (_failed == false))
    {
        xSemaphoreTake(_mutex, portMAX_DELAY);
        status = mbedtls_ssl_read(&_ssl, &buffer[total], size - total);
        xSemaphoreGive(_mutex);

        if (status > 0)
            total += status;
        else if ((status != MBEDTLS_ERR_SSL_WANT_READ) && (status != MBEDTLS_ERR_SSL_WANT_WRITE))
            _failed = true; // Includes the client's close notify (status 0 or PEER_CLOSE_NOTIFY)
    }
    return total ? (int)total : -1;
}

//----------------------------------------
// Close the TLS session and the socket
//----------------------------------------
void TlsServerClient::stop()
{
    if (_mutex)
        xSemaphoreTake(_mutex, portMAX_DELAY);

    // Tell the client the session is ending. Best effort: the socket never blocks.
    if (_handshakeDone && (_failed == false))
        mbedtls_ssl_close_notify(&_ssl);
    _failed = true;
    tlsFree();
    NetworkClient::stop();

    if (_mutex)
        xSemaphoreGive(_mutex);
}

//----------------------------------------
size_t TlsServerClient::write(uint8_t data)
{
    return write(&data, 1);
}

//----------------------------------------
// Encrypt and send data. Returns the number of bytes sent, which is less than
// size only when the connection failed.
//----------------------------------------
size_t TlsServerClient::write(const uint8_t *buffer, size_t size)
{
    int status;
    size_t sent = 0;
    uint32_t startMsec;

    if ((buffer == nullptr) || (size == 0) || (_handshakeDone == false) || _failed)
        return 0;

    // Hold the mutex until the data is out: after WANT_WRITE, mbedtls must be called
    // again with the same data before any other write
    xSemaphoreTake(_mutex, portMAX_DELAY);
    startMsec = millis();
    while (sent < size)
    {
        status = mbedtls_ssl_write(&_ssl, &buffer[sent], size - sent);
        if (status > 0)
        {
            sent += status;
            startMsec = millis();
        }
        else if ((status == MBEDTLS_ERR_SSL_WANT_WRITE) || (status == MBEDTLS_ERR_SSL_WANT_READ))
        {
            // The socket is full. A record may be partly sent, so giving up breaks the session.
            if ((millis() - startMsec) >= TCP_SERVER_TLS_WRITE_TIMEOUT)
            {
                _failed = true;
                break;
            }
            vTaskDelay(1);
        }
        else
        {
            _failed = true;
            break;
        }
    }
    xSemaphoreGive(_mutex);
    return sent;
}

//----------------------------------------
// Server identity: key and self-signed certificate
//----------------------------------------

//----------------------------------------
// Read a text file from LittleFS into buffer and zero terminate it
//----------------------------------------
static bool tcpServerTlsReadFile(const char *fileName, char *buffer, size_t bufferSize)
{
    if (fileExistsLfs(fileName) == false)
        return false;

    File file = LittleFS.open(fileName, FILE_READ);
    if (!file)
        return false;
    size_t length = file.size();
    bool success = (length > 0) && (length < bufferSize) && (file.read((uint8_t *)buffer, length) == length);
    file.close();
    if (success)
        buffer[length] = 0;
    return success;
}

//----------------------------------------
// Write a text file to LittleFS, replacing the old one only once the new one is complete
//----------------------------------------
static bool tcpServerTlsWriteFile(const char *fileName, const char *contents)
{
    char tempFileName[64];

    nvmTempFileName(fileName, tempFileName, sizeof(tempFileName));
    File file = LittleFS.open(tempFileName, FILE_WRITE);
    if (!file)
        return false;
    size_t length = strlen(contents);
    bool written = (file.write((const uint8_t *)contents, length) == length);
    file.close();
    if (written == false)
    {
        LittleFS.remove(tempFileName);
        return false;
    }
    return nvmLfsReplaceFile(tempFileName, fileName);
}

//----------------------------------------
// Create a P-256 key and a self-signed certificate for it, both as PEM
//----------------------------------------
static bool tcpServerTlsCreateIdentity(char *certPem, char *keyPem, size_t pemSize)
{
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;
    mbedtls_pk_context key;
    mbedtls_x509write_cert crt;
    mbedtls_x509_san_list san;
    char subject[sizeof(deviceName) + 8];
    char dnsName[sizeof(settings.mdnsHostName) + 8];
    uint8_t serial[16];
    int status;

    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_entropy_init(&entropy);
    mbedtls_pk_init(&key);
    mbedtls_x509write_crt_init(&crt);

    do
    {
        static const char personalization[] = "tcpServerTlsIdentity";
        status = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)personalization,
                                       strlen(personalization));
        if (status)
            break;

        // Key
        status = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
        if (status)
            break;
        status = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), mbedtls_ctr_drbg_random, &drbg);
        if (status)
            break;
        status = mbedtls_pk_write_key_pem(&key, (unsigned char *)keyPem, pemSize);
        if (status)
            break;

        // Certificate, laid out like one from "openssl req -x509": a self-signed CA
        // certificate that the client loads as its trust anchor
        snprintf(subject, sizeof(subject), "CN=%s", deviceName);
        status = mbedtls_ctr_drbg_random(&drbg, serial, sizeof(serial));
        if (status)
            break;
        serial[0] &= 0x7f; // Keep the serial number positive
        serial[0] |= 0x01; // and without a leading zero byte

        mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&crt, &key);
        mbedtls_x509write_crt_set_issuer_key(&crt, &key);
        status = mbedtls_x509write_crt_set_subject_name(&crt, subject);
        if (status)
            break;
        status = mbedtls_x509write_crt_set_issuer_name(&crt, subject);
        if (status)
            break;
        status = mbedtls_x509write_crt_set_serial_raw(&crt, serial, sizeof(serial));
        if (status)
            break;

        // The device clock may not be set, so use a fixed range. 2049 is the last year of UTCTime.
        status = mbedtls_x509write_crt_set_validity(&crt, "20250101000000", "20491231235959");
        if (status)
            break;
        status = mbedtls_x509write_crt_set_basic_constraints(&crt, 1, 0);
        if (status)
            break;
        status = mbedtls_x509write_crt_set_key_usage(&crt, MBEDTLS_X509_KU_DIGITAL_SIGNATURE |
                                                               MBEDTLS_X509_KU_KEY_CERT_SIGN);
        if (status)
            break;
        status = mbedtls_x509write_crt_set_subject_key_identifier(&crt);
        if (status)
            break;
        status = mbedtls_x509write_crt_set_authority_key_identifier(&crt);
        if (status)
            break;

        // The mDNS name, for clients that check the host name
        snprintf(dnsName, sizeof(dnsName), "%s.local", settings.mdnsHostName);
        memset(&san, 0, sizeof(san));
        san.node.type = MBEDTLS_X509_SAN_DNS_NAME;
        san.node.san.unstructured_name.p = (unsigned char *)dnsName;
        san.node.san.unstructured_name.len = strlen(dnsName);
        san.next = nullptr;
        status = mbedtls_x509write_crt_set_subject_alternative_name(&crt, &san);
        if (status)
            break;

        status = mbedtls_x509write_crt_pem(&crt, (unsigned char *)certPem, pemSize, mbedtls_ctr_drbg_random, &drbg);
    } while (0);

    if (status)
        systemPrintf("ERROR: TCP server TLS certificate creation failed, mbedtls error -0x%04x\r\n", -status);

    mbedtls_x509write_crt_free(&crt);
    mbedtls_pk_free(&key);
    mbedtls_entropy_free(&entropy);
    mbedtls_ctr_drbg_free(&drbg);
    return (status == 0);
}

//----------------------------------------
// Create a new identity and store it, replacing any old one
//----------------------------------------
bool tcpServerTlsNewIdentity()
{
    char *certPem;
    char *keyPem;
    bool success = false;

    if (online.fs == false)
    {
        systemPrintln("ERROR: TCP server TLS needs the internal file system");
        return false;
    }

    certPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsCertPem");
    keyPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsKeyPem");
    if (certPem && keyPem)
    {
        systemPrintln("Creating the TCP server TLS certificate");
        if (tcpServerTlsCreateIdentity(certPem, keyPem, TCP_SERVER_TLS_PEM_SIZE))
        {
            // Write the key last: a certificate without its key is replaced on the next start
            success = tcpServerTlsWriteFile(tcpServerTlsCertFileName, certPem) &&
                      tcpServerTlsWriteFile(tcpServerTlsKeyFileName, keyPem);
            if (success == false)
                systemPrintln("ERROR: Failed to store the TCP server TLS certificate");
        }
    }
    else
        systemPrintln("ERROR: Failed to allocate the TCP server TLS buffers");

    if (keyPem)
    {
        memset(keyPem, 0, TCP_SERVER_TLS_PEM_SIZE);
        rtkFree(keyPem, "tcpServerTlsKeyPem");
    }
    if (certPem)
        rtkFree(certPem, "tcpServerTlsCertPem");
    return success;
}

//----------------------------------------
// Replace the identity from the menu. A running TLS server restarts to use it.
//----------------------------------------
void tcpServerTlsReplaceIdentity()
{
    if (tcpServerTlsNewIdentity() == false)
        return;
    systemPrintln("New TCP server TLS certificate created");
    if (tcpServerTlsReady)
        tcpServerStop(); // tcpServerUpdate starts it again with the new certificate
    tcpServerTlsPrintCertificate();
}

//----------------------------------------
// Parse the stored identity into the server's certificate and key
//----------------------------------------
static bool tcpServerTlsLoadIdentity(char *certPem, char *keyPem, size_t pemSize)
{
    bool success = false;

    if (tcpServerTlsReadFile(tcpServerTlsCertFileName, certPem, pemSize) &&
        tcpServerTlsReadFile(tcpServerTlsKeyFileName, keyPem, pemSize))
    {
        success = (mbedtls_x509_crt_parse(&tcpServerTlsCert, (const unsigned char *)certPem, strlen(certPem) + 1) == 0) &&
                  (mbedtls_pk_parse_key(&tcpServerTlsKey, (const unsigned char *)keyPem, strlen(keyPem) + 1, nullptr, 0,
                                        mbedtls_ctr_drbg_random, &tcpServerTlsDrbg) == 0);
    }
    memset(keyPem, 0, pemSize);

    if (success == false)
    {
        // Clear any partial parse before trying again
        mbedtls_x509_crt_free(&tcpServerTlsCert);
        mbedtls_x509_crt_init(&tcpServerTlsCert);
        mbedtls_pk_free(&tcpServerTlsKey);
        mbedtls_pk_init(&tcpServerTlsKey);
    }
    return success;
}

//----------------------------------------
// Format the SHA-256 fingerprint of a DER certificate as AA:BB:...
//----------------------------------------
static void tcpServerTlsFingerprint(const uint8_t *der, size_t derLength, char *text, size_t textSize)
{
    uint8_t hash[32];
    size_t offset = 0;

    text[0] = 0;
    if (mbedtls_sha256(der, derLength, hash, 0) != 0)
        return;
    for (int index = 0; (index < (int)sizeof(hash)) && ((offset + 4) <= textSize); index++)
        offset += snprintf(&text[offset], textSize - offset, "%s%02X", index ? ":" : "", hash[index]);
}

//----------------------------------------
// Read the server certificate, creating the identity if TLS has not been used
// yet, and compute its fingerprint. Returns false with a message printed on failure.
//----------------------------------------
static bool tcpServerTlsReadCertificate(char *certPem, char *fingerprint, size_t fingerprintSize)
{
    mbedtls_x509_crt cert;
    bool success = false;

    if ((fileExistsLfs(tcpServerTlsCertFileName) == false) || (fileExistsLfs(tcpServerTlsKeyFileName) == false))
        tcpServerTlsNewIdentity();

    if (tcpServerTlsReadFile(tcpServerTlsCertFileName, certPem, TCP_SERVER_TLS_PEM_SIZE) == false)
    {
        systemPrintln("No TCP server TLS certificate is stored");
        return false;
    }

    mbedtls_x509_crt_init(&cert);
    if (mbedtls_x509_crt_parse(&cert, (const unsigned char *)certPem, strlen(certPem) + 1) == 0)
    {
        tcpServerTlsFingerprint(cert.raw.p, cert.raw.len, fingerprint, fingerprintSize);
        success = (fingerprint[0] != 0);
    }
    else
        systemPrintln("ERROR: The stored TCP server TLS certificate is unreadable, create a new one");
    mbedtls_x509_crt_free(&cert);
    return success;
}

//----------------------------------------
// Print the server certificate and its fingerprint for setting up clients
//----------------------------------------
void tcpServerTlsPrintCertificate()
{
    char *certPem;
    char fingerprint[100];

    certPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsCertPem");
    if (certPem == nullptr)
    {
        systemPrintln("ERROR: Failed to allocate the TCP server TLS buffer");
        return;
    }

    if (tcpServerTlsReadCertificate(certPem, fingerprint, sizeof(fingerprint)))
    {
        systemPrintln();
        systemPrintln("TCP server TLS certificate. Copy the lines from BEGIN to END into a .pem file and give");
        systemPrintln("it to the TCP client as the trusted (CA) certificate.");
        systemPrintln();
        systemPrint(certPem);
        systemPrintln();
        systemPrintf("SHA-256 fingerprint: %s\r\n", fingerprint);
    }

    rtkFree(certPem, "tcpServerTlsCertPem");
}

//----------------------------------------
// Client token
//----------------------------------------

//----------------------------------------
// Load the stored token hash once. Returns true when a token is paired.
//----------------------------------------
static bool tcpServerTlsTokenLoad()
{
    char contents[100];

    if (tcpServerTlsTokenCached)
        return tcpServerTlsTokenPresent;
    if (online.fs == false)
        return false; // Try again once the file system is up

    tcpServerTlsTokenCached = true;
    tcpServerTlsTokenPresent = false;
    tcpServerTlsTokenCreated = 0;
    if (tcpServerTlsReadFile(tcpServerTlsTokenFileName, contents, sizeof(contents)) == false)
        return false;

    // "<64 hex digits>,<epoch>"
    for (int index = 0; index < (int)sizeof(tcpServerTlsTokenHash); index++)
    {
        unsigned int value;
        if ((isxdigit(contents[index * 2]) == 0) || (isxdigit(contents[index * 2 + 1]) == 0) ||
            (sscanf(&contents[index * 2], "%2x", &value) != 1))
        {
            systemPrintln("ERROR: The stored TCP server client token is unreadable, pair again");
            return false;
        }
        tcpServerTlsTokenHash[index] = (uint8_t)value;
    }
    if (contents[64] == ',')
        tcpServerTlsTokenCreated = strtoul(&contents[65], nullptr, 10);
    tcpServerTlsTokenPresent = true;
    return true;
}

//----------------------------------------
// Return true when a client token is paired
//----------------------------------------
bool tcpServerTlsPaired()
{
    return tcpServerTlsTokenLoad();
}

//----------------------------------------
// Create a new client token, replacing any old one, and turn TLS on. On success
// token holds the token text, the only copy of it, and fingerprint the server
// certificate's SHA-256 fingerprint. On failure errorText holds the reason.
//----------------------------------------
bool tcpServerTlsPair(char *token, size_t tokenSize, char *fingerprint, size_t fingerprintSize,
                      const char **errorText)
{
    uint8_t random[TCP_SERVER_TLS_TOKEN_RANDOM_BYTES];
    uint8_t hash[32];
    char contents[100];
    char *certPem;
    size_t offset;
    uint32_t created;

    token[0] = 0;
    if (online.psram == false)
    {
        *errorText = "TLS needs PSRAM";
        return false;
    }
    if (online.fs == false)
    {
        *errorText = "No file system";
        return false;
    }
    if (tokenSize < (strlen(TCP_SERVER_TLS_TOKEN_PREFIX) + (2 * sizeof(random)) + 1))
    {
        *errorText = "Token buffer too small";
        return false;
    }

    // The client pins this certificate, so make sure it exists before handing out a token
    certPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsCertPem");
    if (certPem == nullptr)
    {
        *errorText = "Insufficient memory";
        return false;
    }
    bool haveCertificate = tcpServerTlsReadCertificate(certPem, fingerprint, fingerprintSize);
    rtkFree(certPem, "tcpServerTlsCertPem");
    if (haveCertificate == false)
    {
        *errorText = "No certificate";
        return false;
    }

    // The hardware random number generator, as mbedtls uses through mbedtls_entropy_func
    esp_fill_random(random, sizeof(random));
    offset = snprintf(token, tokenSize, "%s", TCP_SERVER_TLS_TOKEN_PREFIX);
    for (int index = 0; index < (int)sizeof(random); index++)
        offset += snprintf(&token[offset], tokenSize - offset, "%02x", random[index]);
    memset(random, 0, sizeof(random));

    // Store only the hash
    mbedtls_sha256((const unsigned char *)token, strlen(token), hash, 0);
    created = online.rtc ? (uint32_t)rtc.getEpoch() : 0;
    offset = 0;
    for (int index = 0; index < (int)sizeof(hash); index++)
        offset += snprintf(&contents[offset], sizeof(contents) - offset, "%02x", hash[index]);
    snprintf(&contents[offset], sizeof(contents) - offset, ",%lu\n", (unsigned long)created);
    if (tcpServerTlsWriteFile(tcpServerTlsTokenFileName, contents) == false)
    {
        memset(token, 0, tokenSize);
        *errorText = "Failed to store the token";
        return false;
    }

    memcpy(tcpServerTlsTokenHash, hash, sizeof(hash));
    tcpServerTlsTokenCreated = created;
    tcpServerTlsTokenLastUsedMsec = 0;
    tcpServerTlsTokenNew = true;
    tcpServerTlsTokenPresent = true;
    tcpServerTlsTokenCached = true;

    // Encrypt from now on. Restarting the server drops clients that used the old token.
    if (settings.tcpServerUseTls == false)
    {
        settings.tcpServerUseTls = true;
        recordSystemSettings();
    }
    tcpServerRestartRequested = true;
    return true;
}

//----------------------------------------
// Delete the client token. With TLS on, every client is refused until the next pairing.
//----------------------------------------
bool tcpServerTlsUnpair()
{
    if (online.fs == false)
        return false;
    if (fileExistsLfs(tcpServerTlsTokenFileName) && (LittleFS.remove(tcpServerTlsTokenFileName) == false))
        return false;

    memset(tcpServerTlsTokenHash, 0, sizeof(tcpServerTlsTokenHash));
    tcpServerTlsTokenPresent = false;
    tcpServerTlsTokenCached = true;
    tcpServerTlsTokenCreated = 0;
    tcpServerTlsTokenLastUsedMsec = 0;
    tcpServerRestartRequested = true; // Drop the clients that used the token
    return true;
}

//----------------------------------------
// Return true when the text is the paired token. Compares in constant time.
//----------------------------------------
static bool tcpServerTlsTokenValid(const char *text, size_t length)
{
    uint8_t hash[32];
    uint8_t difference = 0;

    if (tcpServerTlsTokenLoad() == false)
        return false;
    if (mbedtls_sha256((const unsigned char *)text, length, hash, 0) != 0)
        return false;
    for (int index = 0; index < (int)sizeof(hash); index++)
        difference |= hash[index] ^ tcpServerTlsTokenHash[index];
    return (difference == 0);
}

//----------------------------------------
// Print whether a token is paired, when it was created and when it was last used.
// The token itself is never shown again after pairing.
//----------------------------------------
void tcpServerTlsPrintTokenStatus()
{
    if (tcpServerTlsTokenLoad() == false)
    {
        systemPrintln("Not paired: TLS clients are refused");
        return;
    }

    systemPrint("Paired");
    if (tcpServerTlsTokenCreated)
    {
        time_t created = tcpServerTlsTokenCreated;
        struct tm *timeInfo = gmtime(&created);
        char text[40];
        strftime(text, sizeof(text), "%Y-%m-%d %H:%M UTC", timeInfo);
        systemPrintf(", created %s", text);
    }
    if (tcpServerTlsTokenLastUsedMsec)
        systemPrintf(", last used %lu minutes ago",
                     (unsigned long)((millis() - tcpServerTlsTokenLastUsedMsec) / (60 * 1000)));
    else if (tcpServerTlsTokenNew)
        systemPrint(", not used yet");
    else
        systemPrint(", not used since power on");
    systemPrintln();
}

//----------------------------------------
// Pair from the serial menu: show the new token once
//----------------------------------------
void tcpServerTlsPairFromMenu()
{
    char token[TCP_SERVER_TLS_TOKEN_LINE_SIZE];
    char fingerprint[100];
    const char *errorText = "";

    if (tcpServerTlsPair(token, sizeof(token), fingerprint, sizeof(fingerprint), &errorText) == false)
    {
        systemPrintf("ERROR: Pairing failed: %s\r\n", errorText);
        return;
    }
    systemPrintln();
    systemPrintln("TCP server client token. Copy it now: it is not shown again.");
    systemPrintln();
    systemPrintln(token);
    systemPrintln();
    systemPrintf("Server certificate SHA-256 fingerprint: %s\r\n", fingerprint);
    systemPrintln("TLS is on. The server restarts when the menus are closed, dropping connected clients.");
    memset(token, 0, sizeof(token));
}

//----------------------------------------
// Read the token line from a TLS client. Returns TLS_HANDSHAKE_DONE when the
// token is accepted and TLS_HANDSHAKE_FAILED when the client should be dropped.
// line holds lineSize bytes and *length the bytes received so far.
//----------------------------------------
TlsHandshakeResult tcpServerTlsReadToken(NetworkClient *client, char *line, uint8_t *length, size_t lineSize,
                                         uint32_t startMsec, const char *serverName, IPAddress ipAddress)
{
    const char *reason = nullptr;
    TlsHandshakeResult result = TLS_HANDSHAKE_IN_PROGRESS;

    if (tcpServerTlsTokenLoad() == false)
        reason = "refused, no client token is paired ($SPEXE,TCPPAIR)";

    while ((reason == nullptr) && (result == TLS_HANDSHAKE_IN_PROGRESS) && (client->available() > 0))
    {
        int data = client->read();
        if (data < 0)
            break;

        if (data == '\n')
        {
            size_t tokenLength = *length;
            if (tokenLength && (line[tokenLength - 1] == '\r'))
                tokenLength--;
            if (tcpServerTlsTokenValid(line, tokenLength))
            {
                tcpServerTlsTokenLastUsedMsec = millis();
                if (tcpServerTlsTokenLastUsedMsec == 0)
                    tcpServerTlsTokenLastUsedMsec = 1;
                result = TLS_HANDSHAKE_DONE;
            }
            else
                reason = "sent the wrong client token";
        }
        else if (*length >= (lineSize - 1))
            reason = "sent a client token that is too long";
        else
            line[(*length)++] = (char)data;
    }

    if ((reason == nullptr) && (result == TLS_HANDSHAKE_IN_PROGRESS) &&
        ((millis() - startMsec) >= TCP_SERVER_TLS_TOKEN_TIMEOUT))
        reason = "did not send the client token in time";

    if (reason)
        result = TLS_HANDSHAKE_FAILED;
    if (result != TLS_HANDSHAKE_IN_PROGRESS)
    {
        memset(line, 0, lineSize);
        *length = 0;
    }

    if (reason && (!inMainMenu))
        systemPrintf("%s client %s %s\r\n", serverName, ipAddress.toString().c_str(), reason);
    else if ((result == TLS_HANDSHAKE_DONE) && settings.debugTcpServer && (!inMainMenu))
        systemPrintf("%s client %s sent a valid token\r\n", serverName, ipAddress.toString().c_str());
    return result;
}

//----------------------------------------
// Server-wide TLS configuration
//----------------------------------------

//----------------------------------------
// Release the shared TLS configuration. Call only after every TLS client is deleted.
//----------------------------------------
void tcpServerTlsStop()
{
    if (tcpServerTlsReady == false)
        return;
    mbedtls_ssl_config_free(&tcpServerTlsConfig);
    mbedtls_x509_crt_free(&tcpServerTlsCert);
    mbedtls_pk_free(&tcpServerTlsKey);
    mbedtls_ctr_drbg_free(&tcpServerTlsDrbg);
    mbedtls_entropy_free(&tcpServerTlsEntropy);
    tcpServerTlsReady = false;
}

//----------------------------------------
// Set up the TLS configuration shared by the TCP server clients, creating the
// server identity on first use. Returns true when TLS clients can be accepted.
//----------------------------------------
bool tcpServerTlsStart()
{
    char *certPem;
    char *keyPem;
    int status = 0;
    bool success = false;
    static const char personalization[] = "tcpServerTls";

    if (tcpServerTlsReady)
        return true;

    if (online.psram == false)
    {
        systemPrintln("ERROR: TCP server TLS needs PSRAM, which this device does not have");
        return false;
    }
    if (online.fs == false)
    {
        systemPrintln("ERROR: TCP server TLS needs the internal file system");
        return false;
    }

    mbedtls_ssl_config_init(&tcpServerTlsConfig);
    mbedtls_x509_crt_init(&tcpServerTlsCert);
    mbedtls_pk_init(&tcpServerTlsKey);
    mbedtls_entropy_init(&tcpServerTlsEntropy);
    mbedtls_ctr_drbg_init(&tcpServerTlsDrbg);
    tcpServerTlsReady = true; // tcpServerTlsStop releases everything from here on

    certPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsCertPem");
    keyPem = (char *)rtkMalloc(TCP_SERVER_TLS_PEM_SIZE, "tcpServerTlsKeyPem");
    do
    {
        if ((certPem == nullptr) || (keyPem == nullptr))
        {
            systemPrintln("ERROR: Failed to allocate the TCP server TLS buffers");
            break;
        }

        status = mbedtls_ctr_drbg_seed(&tcpServerTlsDrbg, mbedtls_entropy_func, &tcpServerTlsEntropy,
                                       (const unsigned char *)personalization, strlen(personalization));
        if (status)
            break;

        // Load the identity, creating it the first time or when the stored one is unreadable
        if (tcpServerTlsLoadIdentity(certPem, keyPem, TCP_SERVER_TLS_PEM_SIZE) == false)
        {
            if ((tcpServerTlsNewIdentity() == false) ||
                (tcpServerTlsLoadIdentity(certPem, keyPem, TCP_SERVER_TLS_PEM_SIZE) == false))
            {
                systemPrintln("ERROR: No usable TCP server TLS certificate");
                break;
            }
        }

        status = mbedtls_ssl_config_defaults(&tcpServerTlsConfig, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                             MBEDTLS_SSL_PRESET_DEFAULT);
        if (status)
            break;
        mbedtls_ssl_conf_rng(&tcpServerTlsConfig, mbedtls_ctr_drbg_random, &tcpServerTlsDrbg);
        mbedtls_ssl_conf_authmode(&tcpServerTlsConfig, MBEDTLS_SSL_VERIFY_NONE); // Clients present no certificate
        mbedtls_ssl_conf_min_tls_version(&tcpServerTlsConfig, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_ciphersuites(&tcpServerTlsConfig, tcpServerTlsCiphersuites);
        status = mbedtls_ssl_conf_own_cert(&tcpServerTlsConfig, &tcpServerTlsCert, &tcpServerTlsKey);
        if (status)
            break;
        success = true;
    } while (0);

    if (status)
        systemPrintf("ERROR: TCP server TLS setup failed, mbedtls error -0x%04x\r\n", -status);

    if (keyPem)
    {
        memset(keyPem, 0, TCP_SERVER_TLS_PEM_SIZE);
        rtkFree(keyPem, "tcpServerTlsKeyPem");
    }
    if (certPem)
        rtkFree(certPem, "tcpServerTlsCertPem");

    if (success == false)
        tcpServerTlsStop();
    return success;
}

//----------------------------------------
// Create a TLS client for a newly accepted connection. Returns nullptr on failure.
//----------------------------------------
NetworkClient *tcpServerTlsNewClient(const NetworkClient &acceptedClient)
{
    TlsServerClient *client;

    if (tcpServerTlsReady == false)
        return nullptr;

    client = new TlsServerClient(acceptedClient);
    if (client && (client->tlsBegin(&tcpServerTlsConfig) == false))
    {
        client->stop();
        delete client;
        client = nullptr;
    }
    return client;
}

//----------------------------------------
// Advance a TLS client's handshake. Returns TLS_HANDSHAKE_FAILED when the client
// should be dropped.
//----------------------------------------
TlsHandshakeResult tcpServerTlsHandshake(NetworkClient *client, uint32_t startMsec, const char *serverName,
                                         IPAddress ipAddress)
{
    int mbedtlsError;
    TlsHandshakeResult result;

    result = ((TlsServerClient *)client)->tlsHandshake(&mbedtlsError);
    if (result == TLS_HANDSHAKE_FAILED)
    {
        if (!inMainMenu)
            systemPrintf("%s TLS handshake with %s failed, mbedtls error -0x%04x\r\n", serverName,
                         ipAddress.toString().c_str(), -mbedtlsError);
    }
    else if ((result == TLS_HANDSHAKE_IN_PROGRESS) && ((millis() - startMsec) >= TCP_SERVER_TLS_HANDSHAKE_TIMEOUT))
    {
        if (!inMainMenu)
            systemPrintf("%s TLS handshake with %s timed out\r\n", serverName, ipAddress.toString().c_str());
        result = TLS_HANDSHAKE_FAILED;
    }
    else if ((result == TLS_HANDSHAKE_DONE) && settings.debugTcpServer && (!inMainMenu))
        systemPrintf("%s TLS session with %s started\r\n", serverName, ipAddress.toString().c_str());
    return result;
}

#endif // COMPILE_TCP_SERVER
