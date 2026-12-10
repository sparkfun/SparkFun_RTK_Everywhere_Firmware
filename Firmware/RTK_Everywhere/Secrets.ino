/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
Secrets.ino

  Encryption of passwords and keys stored in the settings files.

  Settings are stored as name=value lines in LittleFS. A password or key (see
  commandIsSecretSetting()) is stored encrypted with AES-256-GCM:

    wifiNetwork_0Password=enc1:<base64(IV[12] | tag[16] | ciphertext)>

  The setting name is the GCM additional authenticated data, so an encrypted value
  only decrypts for the setting it was written for. Values without the enc1: prefix
  (files written by older firmware) are used as is and are encrypted on the next save.
  Passwords and keys are never written to the settings file on the microSD card.

  The 256-bit key comes from a key provider:
    * NVS (default): a random key generated on first use and kept in the NVS partition.
      This keeps passwords out of plain text in the settings file and out of copies of
      it, but a full dump of the flash contains both the key and the settings file.
    * eFuse BLOCK3 (SECRETS_KEY_IN_EFUSE): a random key burned once into the chip. A
      flash dump no longer contains the key, but firmware running on the chip can still
      read it; only Secure Boot closes that gap. Burning is irreversible and is compiled
      in only when SECRETS_EFUSE_BURN_ALLOWED is defined. Neither is defined by default.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/base64.h>
#include <mbedtls/gcm.h>

// #define SECRETS_KEY_IN_EFUSE       // Use a key in eFuse BLOCK3 when one has been burned
// #define SECRETS_EFUSE_BURN_ALLOWED // Compile in secretsBurnEfuseKey(). Burning is IRREVERSIBLE.

#if defined(SECRETS_KEY_IN_EFUSE) || defined(SECRETS_EFUSE_BURN_ALLOWED)
#include <esp_efuse.h>
#endif

#define SECRETS_PREFIX "enc1:"
#define SECRETS_KEY_BYTES 32
#define SECRETS_IV_BYTES 12
#define SECRETS_TAG_BYTES 16

static const char *secretsNvsNamespace = "rtkSecrets";
static const char *secretsNvsKeyName = "aesKey";

typedef enum
{
    SECRETS_KEY_NONE = 0,
    SECRETS_KEY_NVS,
    SECRETS_KEY_EFUSE,
} SecretsKeySource;

static uint8_t secretsKey[SECRETS_KEY_BYTES];
static SecretsKeySource secretsKeySource = SECRETS_KEY_NONE;

//----------------------------------------
// Return true if all bytes are zero
//----------------------------------------
static bool secretsAllZero(const uint8_t *buffer, size_t length)
{
    for (size_t x = 0; x < length; x++)
        if (buffer[x])
            return false;
    return true;
}

#ifdef SECRETS_KEY_IN_EFUSE
//----------------------------------------
// Read the key from eFuse BLOCK3. Returns false if no key has been burned.
//----------------------------------------
static bool secretsKeyReadEfuse(uint8_t *key)
{
    if (esp_efuse_read_block(EFUSE_BLK3, key, 0, SECRETS_KEY_BYTES * 8) != ESP_OK)
        return false;
    return (secretsAllZero(key, SECRETS_KEY_BYTES) == false);
}
#endif // SECRETS_KEY_IN_EFUSE

//----------------------------------------
// Read the key from NVS, creating a random one on first use
//----------------------------------------
static bool secretsKeyReadNvs(uint8_t *key)
{
    Preferences preferences;
    if (preferences.begin(secretsNvsNamespace, false) == false)
        return false;

    bool status = (preferences.getBytes(secretsNvsKeyName, key, SECRETS_KEY_BYTES) == SECRETS_KEY_BYTES) &&
                  (secretsAllZero(key, SECRETS_KEY_BYTES) == false);
    if (status == false)
    {
        // First use: create the key
        esp_fill_random(key, SECRETS_KEY_BYTES);
        status = (preferences.putBytes(secretsNvsKeyName, key, SECRETS_KEY_BYTES) == SECRETS_KEY_BYTES);
        if (settings.debugSettings)
            systemPrintf("Secrets: %s new key in NVS\r\n", status ? "created" : "failed to store");
    }
    preferences.end();
    return status;
}

//----------------------------------------
// Load the key once. Returns false if no key is available.
//----------------------------------------
static bool secretsKeyLoad()
{
    if (secretsKeySource != SECRETS_KEY_NONE)
        return true;

#ifdef SECRETS_KEY_IN_EFUSE
    if (secretsKeyReadEfuse(secretsKey))
    {
        secretsKeySource = SECRETS_KEY_EFUSE;
        return true;
    }
#endif // SECRETS_KEY_IN_EFUSE

    if (secretsKeyReadNvs(secretsKey))
    {
        secretsKeySource = SECRETS_KEY_NVS;
        return true;
    }

    memset(secretsKey, 0, sizeof(secretsKey));
    systemPrintln("ERROR: Secrets: no key available");
    return false;
}

//----------------------------------------
// Return the name of the key source, for the debug menu
//----------------------------------------
const char *secretsKeySourceName()
{
    secretsKeyLoad();
    switch (secretsKeySource)
    {
    case SECRETS_KEY_NVS:
        return "NVS";
    case SECRETS_KEY_EFUSE:
        return "eFuse BLOCK3";
    default:
        return "None";
    }
}

//----------------------------------------
// Return true if a stored value is encrypted
//----------------------------------------
bool secretIsEncrypted(const char *value)
{
    return (strncmp(value, SECRETS_PREFIX, strlen(SECRETS_PREFIX)) == 0);
}

//----------------------------------------
// Encrypt a password or key for the settings file
// Inputs:
//   settingName: Name of the setting, bound to the result
//   plainText: Zero terminated value to encrypt
//   output: Receives the zero terminated "enc1:<base64>" string
//   outputSize: Size of the output buffer in bytes
// Outputs:
//   Returns true if successful and false otherwise
//----------------------------------------
bool secretEncrypt(const char *settingName, const char *plainText, char *output, size_t outputSize)
{
    if (secretsKeyLoad() == false)
        return false;

    size_t length = strlen(plainText);
    size_t binaryLength = SECRETS_IV_BYTES + SECRETS_TAG_BYTES + length;
    uint8_t *binary = (uint8_t *)rtkMalloc(binaryLength, "Secrets binary");
    if (binary == nullptr)
        return false;
    uint8_t *iv = binary;
    uint8_t *tag = &binary[SECRETS_IV_BYTES];
    uint8_t *cipherText = &binary[SECRETS_IV_BYTES + SECRETS_TAG_BYTES];

    // A new random IV for every encryption
    esp_fill_random(iv, SECRETS_IV_BYTES);

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    bool status = (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, secretsKey, SECRETS_KEY_BYTES * 8) == 0) &&
                  (mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, length, iv, SECRETS_IV_BYTES,
                                             (const uint8_t *)settingName, strlen(settingName),
                                             (const uint8_t *)plainText, cipherText, SECRETS_TAG_BYTES, tag) == 0);
    mbedtls_gcm_free(&gcm);

    // Output the prefix and the base64 encoded binary
    size_t prefixLength = strlen(SECRETS_PREFIX);
    size_t encodedLength = 0;
    if (status && (outputSize > prefixLength))
    {
        memcpy(output, SECRETS_PREFIX, prefixLength);
        status = (mbedtls_base64_encode((uint8_t *)&output[prefixLength], outputSize - prefixLength, &encodedLength,
                                        binary, binaryLength) == 0);
    }
    else
        status = false;

    memset(binary, 0, binaryLength);
    rtkFree(binary, "Secrets binary");
    if (status == false)
        output[0] = 0;
    return status;
}

//----------------------------------------
// Decrypt a password or key read from the settings file
// Inputs:
//   settingName: Name of the setting the value was read for
//   encrypted: Zero terminated "enc1:<base64>" string
//   output: Receives the zero terminated plain text
//   outputSize: Size of the output buffer in bytes
// Outputs:
//   Returns true if successful and false otherwise (output is then empty)
//----------------------------------------
bool secretDecrypt(const char *settingName, const char *encrypted, char *output, size_t outputSize)
{
    output[0] = 0;
    if ((secretIsEncrypted(encrypted) == false) || (secretsKeyLoad() == false))
        return false;

    const char *encoded = &encrypted[strlen(SECRETS_PREFIX)];
    size_t encodedLength = strlen(encoded);
    size_t binarySize = (encodedLength * 3) / 4 + 3;
    uint8_t *binary = (uint8_t *)rtkMalloc(binarySize, "Secrets binary");
    if (binary == nullptr)
        return false;

    size_t binaryLength = 0;
    bool status = (mbedtls_base64_decode(binary, binarySize, &binaryLength, (const uint8_t *)encoded, encodedLength) ==
                   0) &&
                  (binaryLength >= (SECRETS_IV_BYTES + SECRETS_TAG_BYTES));
    size_t length = status ? binaryLength - SECRETS_IV_BYTES - SECRETS_TAG_BYTES : 0;
    status = status && (length < outputSize);

    if (status)
    {
        mbedtls_gcm_context gcm;
        mbedtls_gcm_init(&gcm);
        status = (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, secretsKey, SECRETS_KEY_BYTES * 8) == 0) &&
                 (mbedtls_gcm_auth_decrypt(&gcm, length, binary, SECRETS_IV_BYTES, (const uint8_t *)settingName,
                                           strlen(settingName), &binary[SECRETS_IV_BYTES], SECRETS_TAG_BYTES,
                                           &binary[SECRETS_IV_BYTES + SECRETS_TAG_BYTES], (uint8_t *)output) == 0);
        mbedtls_gcm_free(&gcm);
    }

    memset(binary, 0, binarySize);
    rtkFree(binary, "Secrets binary");
    if (status)
        output[length] = 0;
    else
        memset(output, 0, outputSize);
    return status;
}

#ifdef SECRETS_EFUSE_BURN_ALLOWED
//----------------------------------------
// Burn a random key into eFuse BLOCK3. IRREVERSIBLE: the block can never be changed again.
// Refuses if BLOCK3 is not blank. Stored passwords must be re-saved afterwards, since they
// were encrypted with the NVS key.
//----------------------------------------
bool secretsBurnEfuseKey()
{
    uint8_t block[SECRETS_KEY_BYTES];
    if (esp_efuse_read_block(EFUSE_BLK3, block, 0, SECRETS_KEY_BYTES * 8) != ESP_OK)
    {
        systemPrintln("ERROR: Secrets: failed to read eFuse BLOCK3");
        return false;
    }
    if (secretsAllZero(block, sizeof(block)) == false)
    {
        systemPrintln("ERROR: Secrets: eFuse BLOCK3 is not blank, not burning");
        return false;
    }

    esp_fill_random(block, sizeof(block));
    bool status = (esp_efuse_write_block(EFUSE_BLK3, block, 0, SECRETS_KEY_BYTES * 8) == ESP_OK);
    memset(block, 0, sizeof(block));
    systemPrintf("Secrets: eFuse BLOCK3 key burn %s\r\n", status ? "succeeded" : "FAILED");
    return status;
}
#endif // SECRETS_EFUSE_BURN_ALLOWED
