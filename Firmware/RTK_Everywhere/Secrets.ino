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
      read it; only Secure Boot closes that gap. Values encrypted with the NVS key before
      the burn still decrypt (with the NVS key) and are re-encrypted with the eFuse key.
      With SECRETS_EFUSE_BURN_ALLOWED also defined, the key is burned at the first use
      when BLOCK3 is blank, not reserved for ADC calibration, not write protected and
      uses no coding scheme. Burning is IRREVERSIBLE. Neither is defined by default.

  eFuse BLOCK3 layout used by ESP-IDF on the ESP32: CUSTOM_MAC_CRC (byte 0), CUSTOM_MAC
  (bytes 1-6), ADC calibration (bytes 12-15, only when BLK3_PART_RESERVE is set),
  SECURE_VERSION (bytes 16-19, Secure Boot anti-rollback), MAC_VERSION (byte 23). The key
  keeps MAC_VERSION zero, so the custom MAC is never used: 248 random bits. A unit with a
  burned key cannot use anti-rollback, which needs Secure Boot that units in the field
  can't get anyway.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/base64.h>
#include <mbedtls/gcm.h>

// #define SECRETS_KEY_IN_EFUSE       // Use a key in eFuse BLOCK3 when one has been burned
// #define SECRETS_EFUSE_BURN_ALLOWED // Burn a key into a blank BLOCK3. IRREVERSIBLE. Needs SECRETS_KEY_IN_EFUSE

#if defined(SECRETS_EFUSE_BURN_ALLOWED) && !defined(SECRETS_KEY_IN_EFUSE)
#error "SECRETS_EFUSE_BURN_ALLOWED requires SECRETS_KEY_IN_EFUSE"
#endif

#ifdef SECRETS_KEY_IN_EFUSE
#include <esp_efuse.h>
#include <esp_efuse_table.h>
#endif

#define SECRETS_PREFIX "enc1:"
#define SECRETS_KEY_BYTES 32
#define SECRETS_IV_BYTES 12
#define SECRETS_TAG_BYTES 16
#define SECRETS_EFUSE_MAC_VERSION_BYTE 23 // Kept zero in the eFuse key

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
static bool secretsLegacyKeyUsed; // Set when secretDecrypt() needed the NVS key while the eFuse key is in use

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

//----------------------------------------
// Read the key from NVS
// Inputs:
//   key: Receives the key
//   create: True to create a random key when there is none
// Outputs:
//   Returns true if a key is available
//----------------------------------------
static bool secretsKeyReadNvs(uint8_t *key, bool create)
{
    Preferences preferences;
    if (preferences.begin(secretsNvsNamespace, create == false) == false)
        return false;

    bool status = (preferences.getBytes(secretsNvsKeyName, key, SECRETS_KEY_BYTES) == SECRETS_KEY_BYTES) &&
                  (secretsAllZero(key, SECRETS_KEY_BYTES) == false);
    if ((status == false) && create)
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

#ifdef SECRETS_EFUSE_BURN_ALLOWED
//----------------------------------------
// Burn a random key into eFuse BLOCK3. IRREVERSIBLE: the block can never be changed again.
// Refuses unless BLOCK3 is blank, not reserved for ADC calibration, not write protected and uses
// no coding scheme.
//----------------------------------------
static bool secretsBurnEfuseKey()
{
    uint8_t block[SECRETS_KEY_BYTES];
    const char *reason = nullptr;

    if (esp_efuse_get_coding_scheme(EFUSE_BLK3) != EFUSE_CODING_SCHEME_NONE)
        reason = "BLOCK3 uses a coding scheme";
    else if (esp_efuse_read_field_bit(ESP_EFUSE_BLK3_PART_RESERVE))
        reason = "BLOCK3 holds ADC calibration";
    else if (esp_efuse_read_field_bit(ESP_EFUSE_WR_DIS_BLK3))
        reason = "BLOCK3 is write protected";
    else if (esp_efuse_read_block(EFUSE_BLK3, block, 0, sizeof(block) * 8) != ESP_OK)
        reason = "BLOCK3 read failed";
    else if (secretsAllZero(block, sizeof(block)) == false)
        reason = "BLOCK3 is not blank";
    if (reason)
    {
        systemPrintf("Secrets: not burning an eFuse key: %s\r\n", reason);
        return false;
    }

    // Create the key, keeping MAC_VERSION zero so that BLOCK3 is never taken for a custom MAC
    do
    {
        esp_fill_random(block, sizeof(block));
        block[SECRETS_EFUSE_MAC_VERSION_BYTE] = 0;
    } while (secretsAllZero(block, sizeof(block)));

    bool status = (esp_efuse_write_block(EFUSE_BLK3, block, 0, sizeof(block) * 8) == ESP_OK);

    // Verify the burn
    uint8_t readBack[SECRETS_KEY_BYTES];
    status = status && (esp_efuse_read_block(EFUSE_BLK3, readBack, 0, sizeof(readBack) * 8) == ESP_OK) &&
             (memcmp(block, readBack, sizeof(block)) == 0);
    memset(block, 0, sizeof(block));
    memset(readBack, 0, sizeof(readBack));
    systemPrintf("Secrets: eFuse BLOCK3 key burn %s\r\n", status ? "succeeded" : "FAILED");
    return status;
}
#endif // SECRETS_EFUSE_BURN_ALLOWED
#endif // SECRETS_KEY_IN_EFUSE

//----------------------------------------
// Load the key once. Returns false if no key is available.
//----------------------------------------
static bool secretsKeyLoad()
{
    if (secretsKeySource != SECRETS_KEY_NONE)
        return true;

#ifdef SECRETS_KEY_IN_EFUSE
    bool efuseKey = secretsKeyReadEfuse(secretsKey);
#ifdef SECRETS_EFUSE_BURN_ALLOWED
    if (efuseKey == false)
        efuseKey = secretsBurnEfuseKey() && secretsKeyReadEfuse(secretsKey);
#endif // SECRETS_EFUSE_BURN_ALLOWED
    if (efuseKey)
    {
        secretsKeySource = SECRETS_KEY_EFUSE;
        systemPrintln("Password encryption key: eFuse");
        return true;
    }
#endif // SECRETS_KEY_IN_EFUSE

    if (secretsKeyReadNvs(secretsKey, true))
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
// Return true if the last secretDecrypt() calls needed the NVS key although the eFuse key is in use. The
// settings must then be saved to re-encrypt those values with the eFuse key. Clears the flag.
//----------------------------------------
bool secretsReencryptNeeded()
{
    bool needed = secretsLegacyKeyUsed;
    secretsLegacyKeyUsed = false;
    return needed;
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
// Decrypt an IV | tag | ciphertext binary with the given key into output
//----------------------------------------
static bool secretsDecryptBinary(const uint8_t *key, const char *settingName, const uint8_t *binary, size_t length,
                                 char *output)
{
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    bool status = (mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, SECRETS_KEY_BYTES * 8) == 0) &&
                  (mbedtls_gcm_auth_decrypt(&gcm, length, binary, SECRETS_IV_BYTES, (const uint8_t *)settingName,
                                            strlen(settingName), &binary[SECRETS_IV_BYTES], SECRETS_TAG_BYTES,
                                            &binary[SECRETS_IV_BYTES + SECRETS_TAG_BYTES], (uint8_t *)output) == 0);
    mbedtls_gcm_free(&gcm);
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
        status = secretsDecryptBinary(secretsKey, settingName, binary, length, output);

        // A value written before the eFuse key was burned is encrypted with the NVS key
        if ((status == false) && (secretsKeySource == SECRETS_KEY_EFUSE))
        {
            uint8_t legacyKey[SECRETS_KEY_BYTES];
            if (secretsKeyReadNvs(legacyKey, false))
            {
                status = secretsDecryptBinary(legacyKey, settingName, binary, length, output);
                if (status)
                    secretsLegacyKeyUsed = true;
            }
            memset(legacyKey, 0, sizeof(legacyKey));
        }
    }

    memset(binary, 0, binarySize);
    rtkFree(binary, "Secrets binary");
    if (status)
        output[length] = 0;
    else
        memset(output, 0, outputSize);
    return status;
}
