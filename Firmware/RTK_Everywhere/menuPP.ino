/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
menuPP.ino
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ssl.h" //Needed for certificate validation

//----------------------------------------
// Locals - compiled out
//----------------------------------------

// ZTP tokens, in HEX form. These services are not yet available, so the tokens are empty.
// When a service launches, provide its token at compile time via a build flag.
static const uint8_t ppGlobalToken[16] = {0};
static const uint8_t ppLiveToken[16] = {0};
static unsigned long provisioningStartTime_millis;
static bool provisioningRunning;

// PointPerfect offers are variety of services
// Here we capture the various service levels and types

enum PP_ModelType
{
    PP_MODEL_SSR = 0, // State Space Representation style model (mathematical model covering large geographic area)
    PP_MODEL_OSR,     // Observation Space Representation (lots of static reference stations)
    PP_MODEL_NONE,
};

enum PP_DeliveryMethod
{
    PP_DELIVERY_NTRIP = 0,    // Delivery over an internet connection (essentially TCP)
    PP_DELIVERY_LBAND_GLOBAL, // Delivery over L-Band signal, global coverage
    PP_DELIVERY_NONE,
};

enum PP_Encoding
{
    PP_ENCODING_SPARTN = 0, // Low bit rate, u-blox proprietary
    PP_ENCODING_RTCM,       // Classic RTCM encoding that nearly all RTK receivers can understand
    PP_ENCODING_NONE,
};

// PointPerfect offers are variety of services
// Each service will have a printable name, delivery method, and encoding
typedef struct
{
    const char serviceName[40];
    PP_ModelType modelType;
    PP_DeliveryMethod deliveryMethod;
    PP_Encoding encoding;
} PP_Service;

// The various services offered by PointPerfect, indexed by PP_NickName
// Retired services keep their entry so the table stays aligned with the stored setting
const PP_Service ppServices[] = {
    {"Disabled", PP_MODEL_NONE, PP_DELIVERY_NONE, PP_ENCODING_NONE},                 // Do not use PointPerfect corrections
    {"Flex NTRIP/RTCM (Retired)", PP_MODEL_NONE, PP_DELIVERY_NONE, PP_ENCODING_NONE}, // Service ended
    {"Global", PP_MODEL_SSR, PP_DELIVERY_LBAND_GLOBAL, PP_ENCODING_SPARTN},          // Uses "ZTP-Global" profile
    {"Live", PP_MODEL_OSR, PP_DELIVERY_NTRIP, PP_ENCODING_RTCM},                     // Uses "ZTP-Live" profile
    {"Flex MQTT (Retired)", PP_MODEL_NONE, PP_DELIVERY_NONE, PP_ENCODING_NONE},       // Service ended
};

const int ppServiceCount = sizeof(ppServices) / sizeof(ppServices[0]);

#ifdef COMPILE_MENU_POINTPERFECT

// Provision device on ThingStream
// Download keys
void menuPointPerfect()
{
    uint8_t pointPerfectServiceOnEntry = settings.pointPerfectService;

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: PointPerfect Corrections");

        if (pointPerfectServiceUsesKeys() == true)
        {
            systemPrint("Days until keys expire: ");
            if (strlen(settings.pointPerfectCurrentKey) > 0)
            {
                if (online.rtc == false)
                {
                    // If we don't have RTC we can't calculate days to expire
                    systemPrintln("No RTC");
                }
                else
                {
                    int daysRemaining =
                        daysFromEpoch(settings.pointPerfectNextKeyStart + settings.pointPerfectNextKeyDuration + 1);

                    if (daysRemaining < 0)
                        systemPrintln("Expired");
                    else
                        systemPrintln(daysRemaining);
                }
            }
            else
                systemPrintln("No keys");
        }

        // How this works:
        //   Global (L-Band): during ZTP provisioning we receive the current and next SPARTN keys.
        //     The keys are pushed to the GNSS receiver, which decrypts the L-Band corrections.
        //   Live (NTRIP/RTCM): during ZTP provisioning we receive NTRIP credentials and overwrite
        //     any existing NTRIP Client settings. GGA is passed back to the caster.

        systemPrintf("1) Select PointPerfect Service: %s\r\n", ppServices[settings.pointPerfectService].serviceName);

#ifdef COMPILE_NETWORK
        if (pointPerfectIsEnabled())
        {
            if (pointPerfectServiceUsesKeys() == false)
            {
                systemPrint("2) Update Credentials: ");
                if (settings.requestKeyUpdate == true)
                    systemPrintln("Requested");
                else
                    systemPrintln("Not requested");

                systemPrintln("i) Show device ID");
            }
            else
            {
                systemPrint("3) Toggle Auto Key Renewal: ");
                if (settings.autoKeyRenewal == true)
                    systemPrintln("Enabled");
                else
                    systemPrintln("Disabled");
                systemPrint("4) Request Key Update: ");
                if (settings.requestKeyUpdate == true)
                    systemPrintln("Requested");
                else
                    systemPrintln("Not requested");

                systemPrintln("c) Clear the Keys");

                systemPrintln("i) Show device ID");

                systemPrintln("k) Manual Key Entry");

                systemPrint("g) Geographic Region: ");
                systemPrintln(Regional_Information_Table[settings.geographicRegion].name);
            }
        }
        else
        {
            systemPrintln("i) Show device ID");
        }

#endif // COMPILE_NETWORK

        systemPrintln("x) Exit");

        byte incoming = getUserInputCharacterNumber();

        if (incoming == 1)
        {
            menuPointPerfectSelectService();
        }

#ifdef COMPILE_NETWORK
        else if (incoming == 2 && pointPerfectIsEnabled())
        {
            settings.autoKeyRenewal ^= 1;
            settings.requestKeyUpdate = settings.autoKeyRenewal; // Force a key update - or don't
        }
        else if (incoming == 3 && pointPerfectIsEnabled() && pointPerfectServiceUsesKeys() == true)
        {
            settings.autoKeyRenewal ^= 1;
            settings.requestKeyUpdate = settings.autoKeyRenewal; // Force a key update - or don't
        }
        else if (incoming == 4 && pointPerfectIsEnabled() && pointPerfectServiceUsesKeys() == true)
        {
            settings.requestKeyUpdate ^= 1;
        }
#endif // COMPILE_NETWORK
        else if (incoming == 'c' && pointPerfectIsEnabled() && pointPerfectServiceUsesKeys() == true)
        {
            settings.pointPerfectCurrentKey[0] = 0;
            settings.pointPerfectNextKey[0] = 0;
        }
        else if (incoming == 'i')
        {
            systemPrintf("Device ID: %s\r\n", printDeviceId());
        }
        else if (incoming == 'k' && pointPerfectIsEnabled() && pointPerfectServiceUsesKeys() == true)
        {
            menuPointPerfectKeys();
        }
        else if (incoming == 'g' && pointPerfectIsEnabled() && pointPerfectServiceUsesKeys() == true)
        {
            settings.geographicRegion++;
            if (settings.geographicRegion >= numRegionalAreas)
                settings.geographicRegion = 0;
        }
        else if (incoming == 'x')
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_EMPTY)
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    if ((strlen(settings.pointPerfectClientID) > 0) && (pointPerfectServiceUsesKeys() == true))
    {
        gnss->applyPointPerfectKeys();
    }

    // If, on entry, we needed NTRIP, and now we don't, then disable settings.enableNtripClient
    if ((pointPerfectNtripNeeded(pointPerfectServiceOnEntry)) && (!pointPerfectNtripNeeded()))
        settings.enableNtripClient = false;

    clearBuffer(); // Empty buffer of any newline chars
}

// Present user with list of available services, list depends on platform
void menuPointPerfectSelectService()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: PointPerfect Service Selection");
        systemPrintln("Select from the following PointPerfect services compatible with this device:");

        for (int x = 0; x < ppServiceCount; x++)
        {
            if (productVariantSupportsService(x))
                systemPrintf("%d) %s\r\n", x + 1, ppServices[x].serviceName);
        }

        systemPrintln("x) Exit");

        byte incoming = getUserInputCharacterNumber();

        if (incoming >= 1 && incoming <= ppServiceCount)
        {
            if (productVariantSupportsService(incoming - 1) == true) // Align incoming to array
            {
                settings.pointPerfectService = incoming - 1; // Align incoming to array

                settings.requestKeyUpdate =
                    settings.pointPerfectService != PP_NICKNAME_DISABLED; // Force a key update - or don't

                break; // Exit menu once selected
            }
            else
            {
                printUnknown(incoming);
            }
        }

        else if (incoming == 'x')
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_EMPTY)
            break;
        else if (incoming == INPUT_RESPONSE_GETCHARACTERNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    if (strlen(settings.pointPerfectClientID) > 0)
    {
        gnss->applyPointPerfectKeys();
    }

    clearBuffer(); // Empty buffer of any newline chars
}

void menuPointPerfectKeys()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: PointPerfect Keys");

        systemPrint("1) Set ThingStream Device Profile Token: ");
        if (strlen(settings.pointPerfectDeviceProfileToken) > 0)
            systemPrintln(settings.pointPerfectDeviceProfileToken);
        else
            systemPrintln("Use SparkFun Token");

        systemPrint("2) Set Current Key: ");
        if (strlen(settings.pointPerfectCurrentKey) > 0)
            systemPrintln(settings.pointPerfectCurrentKey);
        else
            systemPrintln("N/A");

        systemPrint("3) Set Current Key Expiration Date (DD/MM/YYYY): ");
        if (strlen(settings.pointPerfectCurrentKey) > 0 && settings.pointPerfectCurrentKeyStart > 0 &&
            settings.pointPerfectCurrentKeyDuration > 0)
        {
            long long gpsEpoch = thingstreamEpochToGPSEpoch(settings.pointPerfectCurrentKeyStart);

            gpsEpoch += (settings.pointPerfectCurrentKeyDuration / MILLISECONDS_IN_A_SECOND) -
                        1; // Add key duration back to the key start date to get key expiration

            systemPrintf("%s\r\n", printDateFromGPSEpoch(gpsEpoch));

            if (settings.debugCorrections == true)
                systemPrintf("settings.pointPerfectCurrentKeyDuration: %lld (%s)\r\n",
                             settings.pointPerfectCurrentKeyDuration,
                             printDaysFromDuration(settings.pointPerfectCurrentKeyDuration));
        }
        else
            systemPrintln("N/A");

        systemPrint("4) Set Next Key: ");
        if (strlen(settings.pointPerfectNextKey) > 0)
            systemPrintln(settings.pointPerfectNextKey);
        else
            systemPrintln("N/A");

        systemPrint("5) Set Next Key Expiration Date (DD/MM/YYYY): ");
        if (strlen(settings.pointPerfectNextKey) > 0 && settings.pointPerfectNextKeyStart > 0 &&
            settings.pointPerfectNextKeyDuration > 0)
        {
            long long gpsEpoch = thingstreamEpochToGPSEpoch(settings.pointPerfectNextKeyStart);

            gpsEpoch += (settings.pointPerfectNextKeyDuration /
                         MILLISECONDS_IN_A_SECOND); // Add key duration back to the key start date to get key expiration

            systemPrintf("%s\r\n", printDateFromGPSEpoch(gpsEpoch));
        }
        else
            systemPrintln("N/A");

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
        {
            systemPrint("Enter Device Profile Token: ");
            getUserInputString(settings.pointPerfectDeviceProfileToken,
                               sizeof(settings.pointPerfectDeviceProfileToken));
        }
        else if (incoming == 2)
        {
            systemPrint("Enter Current Key: ");
            getUserInputString(settings.pointPerfectCurrentKey, sizeof(settings.pointPerfectCurrentKey));
        }
        else if (incoming == 3)
        {
            clearBuffer();

            systemPrintln("Enter Current Key Expiration Date: ");
            uint8_t expDay;
            uint8_t expMonth;
            uint16_t expYear;
            while (getDate(expDay, expMonth, expYear) == false)
            {
                systemPrintln("Date invalid. Please try again.");
            }

            dateToKeyStart(expDay, expMonth, expYear, &settings.pointPerfectCurrentKeyStart);

            // The u-blox API reports key durations of 5 weeks, but the web interface reports expiration dates
            // that are 4 weeks.
            // If the user has manually entered a date, force duration down to four weeks
            settings.pointPerfectCurrentKeyDuration = 28LL * MILLISECONDS_IN_A_DAY;

            // Calculate the next key expiration date
            settings.pointPerfectNextKeyStart = settings.pointPerfectCurrentKeyStart +
                                                settings.pointPerfectCurrentKeyDuration +
                                                1; // Next key starts after current key
            settings.pointPerfectNextKeyDuration = settings.pointPerfectCurrentKeyDuration;

            if (settings.debugCorrections == true)
                pointperfectPrintKeyInformation("Menu PP");
        }
        else if (incoming == 4)
        {
            systemPrint("Enter Next Key: ");
            getUserInputString(settings.pointPerfectNextKey, sizeof(settings.pointPerfectNextKey));
        }
        else if (incoming == 5)
        {
            clearBuffer();

            systemPrintln("Enter Next Key Expiration Date: ");
            uint8_t expDay;
            uint8_t expMonth;
            uint16_t expYear;
            while (getDate(expDay, expMonth, expYear) == false)
            {
                systemPrintln("Date invalid. Please try again.");
            }

            dateToKeyStart(expDay, expMonth, expYear, &settings.pointPerfectNextKeyStart);
        }
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    clearBuffer(); // Empty buffer of any newline chars
}

#endif // COMPILE_MENU_POINTPERFECT

void pointPerfectVerifyTables()
{
    // Verify the table length
    if (ppServiceCount != PP_NICKNAME_MAX)
        reportFatalError("Please fix ppServices table to match PP_NickNames");
}

// Determine if the PointPerfect menu and settings are shown to the user
// L-Band Global is the only remaining service and it is not yet available, so the menu is hidden
// on all platforms. When Global launches, return productVariantSupportsLbandGlobal() here and
// restore the inWebConfig / inCommands columns of the Point Perfect rows in settings.h.
bool pointPerfectMenuAvailable()
{
    return false;
}

// Determine if the given service has been retired by u-blox
bool pointPerfectServiceIsRetired(uint8_t pointPerfectService)
{
    return (pointPerfectService == PP_NICKNAME_RETIRED_FLEX_RTCM) ||
           (pointPerfectService == PP_NICKNAME_RETIRED_IP_MQTT) || (pointPerfectService >= PP_NICKNAME_MAX);
}

// Move units that are still set to a retired PointPerfect service to Disabled
// Called after the settings are loaded. Returns true if the settings were changed.
bool pointPerfectRetireService()
{
    uint8_t service = settings.pointPerfectService;
    if ((service == PP_NICKNAME_DISABLED) || (pointPerfectServiceIsRetired(service) == false))
        return false;

    if (service < PP_NICKNAME_MAX)
        systemPrintf("PointPerfect %s service has ended. PointPerfect corrections are now disabled.\r\n",
                     ppServices[service].serviceName);
    else
        systemPrintf("Unknown PointPerfect service %d. PointPerfect corrections are now disabled.\r\n", service);

    // Flex NTRIP/RTCM provisioning wrote the u-blox caster into the NTRIP Client and enabled it.
    // Turn the client off so it does not keep retrying a caster that no longer serves this device.
    // The caster settings are left in place so the user can see what was configured.
    if ((service == PP_NICKNAME_RETIRED_FLEX_RTCM) && settings.enableNtripClient &&
        (strstr(settings.ntripClient_CasterHost, "services.u-blox.com") != nullptr))
    {
        settings.enableNtripClient = false;
        systemPrintln("NTRIP Client disabled: it was set to the retired PointPerfect caster.");
    }

    settings.pointPerfectService = PP_NICKNAME_DISABLED;
    settings.requestKeyUpdate = false;
    return true;
}

bool pointPerfectIsEnabled()
{
    if (settings.pointPerfectService == PP_NICKNAME_DISABLED)
        return false;
    if (pointPerfectServiceIsRetired(settings.pointPerfectService))
        return false;
    return true;
}

// Determine if this service type is encrypted and requires keys for decryption
bool pointPerfectServiceUsesKeys()
{
    if (settings.pointPerfectService == PP_NICKNAME_GLOBAL)
        return true;
    return false;
}

// Determine if this service type uses NTRIP for corrections
bool pointPerfectNtripNeeded()
{
    return pointPerfectNtripNeeded(settings.pointPerfectService);
}

// Determine if this service type uses NTRIP for corrections
bool pointPerfectNtripNeeded(uint8_t pointPerfectService)
{
    if (pointPerfectService == PP_NICKNAME_LIVE)
        return true;
    return false;
}

bool productVariantSupportsLbandGlobal()
{
    // Of all GNSS receiver types, only ZED-X20P supports LBand Global
    // gnss_um980, gnss_zedf9p, gnss_mosaicX5, gnss_lg290p, gnss_zedx20p
    if (present.gnss_zedx20p)
        return true;
    return false;
}

// Given a service nick name, return whether this platform supports it
// Helps with printing the menu
bool productVariantSupportsService(uint8_t ppNickName)
{
    if (ppNickName == PP_NICKNAME_DISABLED)
        return true;
    else if (ppNickName == PP_NICKNAME_GLOBAL)
    {
        return (productVariantSupportsLbandGlobal());
    }
    else if (ppNickName == PP_NICKNAME_LIVE)
    {
        return false; // As of June 2025, PointPerfect Live is not yet available
    }

    return false; // Retired services and unknown values
}

void pointperfectPrintKeyInformation(const char *requestedBy)
{
    // All calls to pointperfectPrintKeyInformation are guarded by settings.debugCorrections
    systemPrintf("  pointPerfect keys print requested by %s\r\n", requestedBy);
    systemPrintf("  pointPerfectCurrentKey: %s\r\n", settings.pointPerfectCurrentKey);
    systemPrintf(
        "  pointPerfectCurrentKeyStart: %lld - %s\r\n", settings.pointPerfectCurrentKeyStart,
        printDateFromUnixEpoch(settings.pointPerfectCurrentKeyStart / 1000)); // printDateFromUnixEpoch expects seconds
    systemPrintf("  pointPerfectCurrentKeyDuration: %lld - %s\r\n", settings.pointPerfectCurrentKeyDuration,
                 printDaysFromDuration(settings.pointPerfectCurrentKeyDuration));
    systemPrintf("  pointPerfectNextKey: %s\r\n", settings.pointPerfectNextKey);
    systemPrintf("  pointPerfectNextKeyStart: %lld - %s\r\n", settings.pointPerfectNextKeyStart,
                 printDateFromUnixEpoch(settings.pointPerfectNextKeyStart / 1000));
    systemPrintf("  pointPerfectNextKeyDuration: %lld - %s\r\n", settings.pointPerfectNextKeyDuration,
                 printDaysFromDuration(settings.pointPerfectNextKeyDuration));
}

void pointperfectPrintNtripInformation(const char *requestedBy)
{
    // All calls to pointperfectPrintNtripInformation are guarded by settings.debugCorrections
    systemPrintf("  pointPerfect RTCM print requested by %s\r\n", requestedBy);
    systemPrintf("  ntripClient_CasterHost: %s\r\n", settings.ntripClient_CasterHost);
    systemPrintf("  ntripClient_CasterPort: %d\r\n", settings.ntripClient_CasterPort);
    systemPrintf("  ntripClient_CasterUser: %s\r\n", settings.ntripClient_CasterUser);
    systemPrintf("  ntripClient_CasterUserPW: %s\r\n", settings.ntripClient_CasterUserPW);
    systemPrintf("  ntripClient_MountPoint: %s\r\n", settings.ntripClient_MountPoint);
}

// Given a GPS Epoch, return a DD/MM/YYYY string
const char *printDateFromGPSEpoch(long long gpsEpoch)
{
    static char response[strlen("01/01/1010") + 1]; // Make room for terminator

    uint16_t keyGPSWeek;
    uint32_t keyGPSToW;
    epochToWeekToW(gpsEpoch, &keyGPSWeek, &keyGPSToW);

    long expDay;
    long expMonth;
    long expYear;
    gpsWeekToWToDate(keyGPSWeek, keyGPSToW, &expDay, &expMonth, &expYear);

    sprintf(response, "%02ld/%02ld/%ld", expDay, expMonth, expYear);
    return ((const char *)response);
}

// Given a Unix Epoch, return a DD/MM/YYYY string
// https://www.epochconverter.com/programming/c
const char *printDateFromUnixEpoch(long long unixEpoch)
{
    static char response[strlen("01/01/2023") + 1]; // Make room for terminator

    time_t rawtime = unixEpoch;

    struct tm ts;
    ts = *localtime(&rawtime);

    // Format time, "dd/mm/yyyy"
    strftime(response, strlen("01/01/2023") + 1, "%d/%m/%Y", &ts);
    return ((const char *)response);
}

// Given a duration in ms, print days
const char *printDaysFromDuration(long long duration)
{
    static char response[strlen("99.99") + 1]; // Make room for terminator

    float days = duration / MILLISECONDS_IN_A_DAY; // Convert ms to days

    sprintf(response, "%0.2f", days);
    return ((const char *)response);
}

// Create a ZTP request to be sent to thingstream JSON API
void createZtpRequest(String &str)
{
    // Assume failure
    str = "";

    // Get the firmware version string
    char versionString[9];
    espFirmwareVersionGet(versionString, sizeof(versionString), false);

    // Build the givenName:   Name vxx.yy - deviceID
    char givenName[100];
    memset(givenName, 0, sizeof(givenName));
    snprintf(givenName, sizeof(givenName), "%s %s - %s", productVariantProperties->platformProvision, versionString,
             printDeviceId());
    if (strlen(givenName) >= 50)
    {
        systemPrintf("Error: GivenName '%s' too long: %d bytes\r\n", givenName, strlen(givenName));
        return;
    }

    // Get the token
    char tokenString[37] = "\0";
    if (strlen(settings.pointPerfectDeviceProfileToken) == 0)
    {
        // Use the built-in SparkFun tokens
        ztpGetToken(tokenString);

        if (settings.debugCorrections == true)
        {
            char tokenChar = tokenString[4];
            tokenString[4] = 0; // Clip token to first four characters
            systemPrintf("Using token: %s\r\n", tokenString);
            tokenString[4] = tokenChar; // Return token to original state
        }
    }
    else
    {
        // Use the user's custom token
        strncpy(tokenString, settings.pointPerfectDeviceProfileToken, sizeof(tokenString));
        systemPrintf("Using custom token: %s\r\n", tokenString);
    }

    // Build the JSON request
    JsonDocument json(&jsonPsramAllocator);
    json["tags"][0] = "ztp";
    json["token"] = tokenString;
    json["hardwareId"] = printDeviceId();
    json["givenName"] = givenName;

    // Debug the request
    if (settings.debugCorrections == true)
    {
        char tokenChar;
        systemPrintln("{");
        tokenChar = tokenString[4];
        tokenString[4] = 0;
        systemPrintf("  token: %s\r\n", tokenString);
        tokenString[4] = tokenChar;
        systemPrintf("  givenName: %s\r\n", givenName);
        systemPrintf("  hardwareId: %s\r\n", printDeviceId());
        systemPrintln("}");
    }

    // Convert the JSON to a string
    serializeJson(json, str);
}

// Given a token array, format it in the proper way and store it in the buffer
void pointperfectCreateTokenString(char *tokenBuffer, uint8_t *tokenArray, int tokenArrayLength)
{
    tokenBuffer[0] = '\0'; // Clear anything in the buffer

    for (int x = 0; x < tokenArrayLength; x++)
    {
        char temp[3];
        snprintf(temp, sizeof(temp), "%02x", tokenArray[x]); // Tokens are case sensitive. Must be lower case.
        strcat(tokenBuffer, temp);
        if (x == 3 || x == 5 || x == 7 || x == 9)
            strcat(tokenBuffer, "-");
    }
}

// Check certificate and privatekey for valid formatting
// Return false if improperly formatted or do not exist
bool checkCertificates()
{
    bool validCertificates = true;
    char *certificateContents = nullptr; // Holds the contents of the certificate
    char *keyContents = nullptr;

    // Allocate the buffers
    certificateContents = (char *)rtkMalloc(PP_CERT_SIZE, "Certificate buffer (certificateContents)");
    keyContents = (char *)rtkMalloc(PP_CERT_SIZE, "Certificate buffer (keyContents)");
    if ((!certificateContents) || (!keyContents))
    {
        if (certificateContents)
            rtkFree(certificateContents, "Certificate buffer (certificateContents)");
        if (keyContents)
            rtkFree(keyContents, "Certificate buffer (keyContents)");
        systemPrintln("Failed to allocate content buffers!");
        return (false);
    }

    // Load the certificate
    memset(certificateContents, 0, PP_CERT_SIZE);
    if (!loadFile("certificate", certificateContents, settings.debugPpCertificate))
    {
        if (settings.debugPpCertificate)
            systemPrintf("ERROR: Failed to open the certificate file\r\n");
        validCertificates = false;
    }
    else if (checkCertificateValidity(certificateContents, strlen(certificateContents)) == false)
    {
        if (settings.debugPpCertificate)
            systemPrintln("Certificate is corrupt.");
        validCertificates = false;
    }

    // Load the private key
    memset(keyContents, 0, PP_CERT_SIZE);
    if (!loadFile("privateKey", keyContents, settings.debugPpCertificate))
    {
        if (settings.debugPpCertificate)
            systemPrintf("ERROR: Failed to open the private key file\r\n");
        validCertificates = false;
    }
    else if (checkPrivateKeyValidity(keyContents, strlen(keyContents)) == false)
    {
        if (settings.debugPpCertificate)
            systemPrintln("PrivateKey is corrupt.");
        validCertificates = false;
    }

    // Free the content buffers
    if (certificateContents)
        rtkFree(certificateContents, "Certificate buffer (certificateContents)");
    if (keyContents)
        rtkFree(keyContents, "Certificate buffer (keyContents)");

    if (settings.debugPpCertificate)
    {
        systemPrintf("Stored certificates are %svalid\r\n", validCertificates ? "" : "NOT ");
    }

    return (validCertificates);
}

// Check if a given certificate is in a valid format
// This was created to detect corrupt or invalid certificates caused by bugs in v3.0 to and including v3.3.
bool checkCertificateValidity(char *certificateContent, int certificateContentSize)
{
    // Check for valid format of certificate
    // From ssl_client.cpp
    // https://stackoverflow.com/questions/70670070/mbedtls-cannot-parse-valid-x509-certificate
    mbedtls_x509_crt certificate;
    mbedtls_x509_crt_init(&certificate);

    int result_code =
        mbedtls_x509_crt_parse(&certificate, (unsigned char *)certificateContent, certificateContentSize + 1);

    mbedtls_x509_crt_free(&certificate);

    if (result_code < 0)
    {
        if (settings.debugPpCertificate)
            systemPrintln("ERROR - Invalid certificate format!");
        return (false);
    }

    return (true);
}

// Check if a given private key is in a valid format
// This was created to detect corrupt or invalid private keys caused by bugs in v3.0 to and including v3.3.
// See https://github.com/Mbed-TLS/mbedtls/blob/development/library/pkparse.c
bool checkPrivateKeyValidity(char *privateKey, int privateKeySize)
{
    // Check for valid format of private key
    // From ssl_client.cpp
    // https://stackoverflow.com/questions/70670070/mbedtls-cannot-parse-valid-x509-certificate
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);

    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ctr_drbg_init(&ctr_drbg);

    int result_code = mbedtls_pk_parse_key(&pk, (unsigned char *)privateKey, privateKeySize + 1, nullptr, 0,
                                           mbedtls_ctr_drbg_random, &ctr_drbg);
    mbedtls_pk_free(&pk);
    mbedtls_ctr_drbg_free(&ctr_drbg);

    if (result_code < 0)
    {
        if (settings.debugPpCertificate)
            systemPrintln("ERROR - Invalid private key format!");
        return (false);
    }
    return (true);
}

// When called, removes the files used for SSL to PointPerfect obtained during provisioning
// Also deletes keys so the user can immediately re-provision
void erasePointperfectCredentials()
{
    char fileName[80];

    snprintf(fileName, sizeof(fileName), "/%s_%s_%d.txt", platformFilePrefix, "certificate", profileNumber);
    LittleFS.remove(fileName);

    snprintf(fileName, sizeof(fileName), "/%s_%s_%d.txt", platformFilePrefix, "privateKey", profileNumber);
    LittleFS.remove(fileName);
    strcpy(settings.pointPerfectCurrentKey, ""); // Clear contents
    strcpy(settings.pointPerfectNextKey, "");    // Clear contents
}

// Given the key's starting epoch time, and the key's duration
// Convert from ms to s
// Add leap seconds (the API reports start times with GPS leap seconds removed)
// Convert from unix epoch (the API reports unix epoch time) to GPS epoch (the NED-D9S expects)
// Note: I believe the Thingstream API is reporting startEpoch 18 seconds less than actual
long long thingstreamEpochToGPSEpoch(long long startEpoch)
{
    long long epoch = startEpoch;
    epoch /= MILLISECONDS_IN_A_SECOND; // Convert PointPerfect ms Epoch to s

    // Convert Unix Epoch time from PointPerfect to GPS Time Of Week needed for UBX message
    long long gpsEpoch = epoch - 315964800 + gnss->getLeapSeconds(); // Shift to GPS Epoch.
    return (gpsEpoch);
}

// Given a token buffer, decide which token to use for ZTP based on service level
void ztpGetToken(char *tokenString)
{
    // pointperfectCreateTokenString() converts uint8_t array into string with dashes in spots
    // We must assume u-blox will not change the position of their dashes or length of their token

    if (settings.pointPerfectService == PP_NICKNAME_GLOBAL)
        pointperfectCreateTokenString(tokenString, (uint8_t *)ppGlobalToken, sizeof(ppGlobalToken));

    else if (settings.pointPerfectService == PP_NICKNAME_LIVE)
        pointperfectCreateTokenString(tokenString, (uint8_t *)ppLiveToken, sizeof(ppLiveToken));

    else
    {
        systemPrintln("Unknown PointPerfect service for GetToken");
        return;
    }
}

enum ProvisioningStates
{
    PROVISIONING_OFF = 0,
    PROVISIONING_CHECK_REMAINING,
    PROVISIONING_WAIT_FOR_NETWORK,
    PROVISIONING_STARTED,
    PROVISIONING_KEYS_REMAINING,
    PROVISIONING_STATE_MAX,
};
static volatile uint8_t provisioningState = PROVISIONING_OFF;

const char *const provisioningStateName[] = {"PROVISIONING_OFF", "PROVISIONING_CHECK_REMAINING",
                                             "PROVISIONING_WAIT_FOR_NETWORK", "PROVISIONING_STARTED",
                                             "PROVISIONING_KEYS_REMAINING"};

const int provisioningStateNameEntries = sizeof(provisioningStateName) / sizeof(provisioningStateName[0]);

// Determine if provisioning is enabled
bool provisioningEnabled(const char **line)
{
    bool enabled;

    do
    {
        // Provisioning requires PointPerfect corrections
        enabled = pointPerfectIsEnabled();
        if (enabled == false)
        {
            if (line)
                *line = ", PointPerfect corrections disabled!";
            break;
        }

        // Keep running until provisioning attempt is complete
        if (provisioningRunning)
            break;

        // Determine if provisioning should start
        provisioningRunning = settings.requestKeyUpdate              // Manual update
                              || (provisioningStartTime_millis == 0) // Update keys at boot
                              || (settings.autoKeyRenewal &&         // Auto renewal time (24 hours expired)
                                  ((millis() - provisioningStartTime_millis) > MILLISECONDS_IN_A_DAY));

        // Determine if key provisioning is enabled
        enabled = provisioningRunning;
        if (line)
        {
            if (settings.autoKeyRenewal)
                *line = ", Key not requested and auto key renewal running later!";
            else
                *line = ", Key not requested and auto key renewal is disabled!";
        }
    } while (0);
    return enabled;
}

// Determine if the keys are needed
bool provisioningKeysNeeded()
{
    bool keysNeeded;

    do
    {
        keysNeeded = true;

        // If requestKeyUpdate is true, begin provisioning
        // Must come before pointPerfectServiceUsesKeys() check
        if (settings.requestKeyUpdate)
        {
            if (settings.debugPpCertificate)
                systemPrintln("requestKeyUpdate is true.");
            break;
        }

        // If NTRIP service, but no credentials, then start provisioning
        // Must come before pointPerfectServiceUsesKeys() check
        if (pointPerfectNtripNeeded() &&
            strlen(settings.ntripClient_CasterHost) == 0) // NTRIP service, but no credentials
        {
            if (settings.debugPpCertificate)
                systemPrintln("NTRIP credentials empty, starting ZTP.");
            break;
        }

        if (pointPerfectServiceUsesKeys() == false)
        {
            keysNeeded = false;
            break;
        }

        // If we don't have certs or keys, begin zero touch provisioning
        if ((!checkCertificates() || strlen(settings.pointPerfectCurrentKey) == 0 ||
             strlen(settings.pointPerfectNextKey) == 0))
        {
            if (settings.debugPpCertificate)
                systemPrintln("Invalid certificates or keys.");
            break;
        }

        // Determine if RTC is online
        if (!online.rtc)
        {
            if (settings.debugPpCertificate)
                systemPrintln("No RTC.");
            break;
        }

        // RTC is online. Determine days until next key expires
        int daysRemaining = daysFromEpoch(settings.pointPerfectNextKeyStart + settings.pointPerfectNextKeyDuration + 1);

        if (settings.debugPpCertificate)
            systemPrintf("Days until keys expire: %d\r\n", daysRemaining);

        // PointPerfect returns keys that expire at midnight so the primary key
        // is still available with 0 days left, and a Next Key that has 28 days left
        // If there are 28 days remaining, PointPerfect won't have new keys.
        if (daysRemaining < 28)
        {
            // When did we last try to get keys? Attempt every 24 hours
            if (rtc.getEpoch() - settings.lastKeyAttempt > SECONDS_IN_A_DAY)
            {
                settings.lastKeyAttempt = rtc.getEpoch(); // Mark it
                recordSystemSettings();                   // Record these settings to unit
                break;
            }

            if (settings.debugPpCertificate)
                systemPrintln("Already tried to obtain keys for today");
        }

        // Don't need new keys
        keysNeeded = false;
    } while (0);
    if (keysNeeded && settings.debugPpCertificate)
        systemPrintln("Starting provisioning");
    return keysNeeded;
}

void provisioningSetState(uint8_t newState)
{
    if (settings.debugPpCertificate)
    {
        if (provisioningState == newState)
            systemPrint("Provisioning: *");
        else
            systemPrintf("Provisioning: %s --> ", provisioningStateName[provisioningState]);
    }
    provisioningState = newState;
    if (settings.debugPpCertificate)
    {
        if (newState >= PROVISIONING_STATE_MAX)
        {
            systemPrintf("Unknown provisioning state: %d\r\n", newState);
            reportFatalError("Unknown provisioning state");
        }
        else
            systemPrintln(provisioningStateName[provisioningState]);
    }
}

void provisioningStop(const char *file, uint32_t line)
{
    // Done with this request attempt
    settings.requestKeyUpdate = false;
    provisioningRunning = false;

    // Record the time so we can restart after 24 hours
    provisioningStartTime_millis = millis();

    // Done with the network
    networkConsumerRemove(NETCONSUMER_POINTPERFECT_KEY_UPDATE, NETWORK_ANY, file, line);
    provisioningSetState(PROVISIONING_OFF);
}

void provisioningUpdate()
{
    bool enabled;
    const char *line = "";
    const unsigned long provisioningTimeout_ms = 2 * MILLISECONDS_IN_A_MINUTE;
    static bool rtcOnline;

    // Determine if key provisioning is enabled
    DMW_st(provisioningSetState, provisioningState);
    enabled = provisioningEnabled(&line);

    // Determine if the RTC was properly initialized
    if (rtcOnline == false)
        rtcOnline = online.rtc || settings.requestKeyUpdate || (millis() > provisioningTimeout_ms);

    switch (provisioningState)
    {
    default:
    case PROVISIONING_OFF: {
        // If RTC is not online after provisioningTimeout_ms, try to provision anyway
        if (enabled && rtcOnline)
            provisioningSetState(PROVISIONING_CHECK_REMAINING);
    }
    break;
    case PROVISIONING_CHECK_REMAINING: {
        if (provisioningKeysNeeded() == false)
            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        else
        {
            // Request the network for PointPerfect key provisioning
            networkConsumerAdd(NETCONSUMER_POINTPERFECT_KEY_UPDATE, NETWORK_ANY, __FILE__, __LINE__);
            provisioningSetState(PROVISIONING_WAIT_FOR_NETWORK);
        }
    }
    break;

    // Wait for connection to the network
    case PROVISIONING_WAIT_FOR_NETWORK: {
        // Stop waiting if PointPerfect has been disabled
        if (enabled == false)
            provisioningStop(__FILE__, __LINE__);

        // Wait until the network is available
        else if (networkConsumerIsConnected(NETCONSUMER_POINTPERFECT_KEY_UPDATE))
        {
            if (settings.debugPpCertificate)
                systemPrintln("PointPerfect key/credentials update connected to network");

            // Go get latest keys
            ztpResponse = ZTP_NOT_STARTED;           // HTTP_Client will update this
            httpClientModeNeeded = true;             // This will start the HTTP_Client
            provisioningStartTime_millis = millis(); // Record the start time so we can timeout
            if (pointPerfectServiceUsesKeys() == true)
                paintGettingKeys();
            else
                paintGettingCredentials();
            networkUserAdd(NETCONSUMER_POINTPERFECT_KEY_UPDATE, __FILE__, __LINE__);
            provisioningSetState(PROVISIONING_STARTED);
        }
    }
    break;

    case PROVISIONING_STARTED: {
        // Only leave this state if we timeout or ZTP is complete
        if ((millis() - provisioningStartTime_millis) > provisioningTimeout_ms)
        {
            httpClientModeNeeded = false; // Tell HTTP_Client to give up. (But it probably already has...)
            paintKeyUpdateFail(5 * MILLISECONDS_IN_A_SECOND);
            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
        else if (ztpResponse == ZTP_SUCCESS)
        {
            httpClientModeNeeded = false; // Tell HTTP_Client to give up
            recordSystemSettings();       // Make sure the new cert and keys are recorded

            if (pointPerfectServiceUsesKeys() == true)
                systemPrintln("Keys successfully updated!");
            else
                systemPrintln("Credentials successfully updated!");

            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
        else if (ztpResponse == ZTP_DEACTIVATED)
        {
            systemPrintf("This device has been deactivated. Please contact "
                         "support@sparkfun.com or goto %s to renew the PointPerfect "
                         "subscription. Please reference device ID: %s\r\n",
                         productVariantProperties->platformRegistration, printDeviceId());

            httpClientModeNeeded = false; // Tell HTTP_Client to give up.
            displayAccountExpired(5 * MILLISECONDS_IN_A_SECOND);

            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
        else if (ztpResponse == ZTP_NOT_WHITELISTED)
        {
            systemPrintf("This device is not whitelisted. Please contact "
                         "support@sparkfun.com or goto %s to get the subscription "
                         "activated. Please reference device ID: %s\r\n",
                         productVariantProperties->platformRegistration, printDeviceId());

            httpClientModeNeeded = false; // Tell HTTP_Client to give up.
            displayNotListed(5 * MILLISECONDS_IN_A_SECOND);

            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
        else if (ztpResponse == ZTP_ALREADY_REGISTERED)
        {
            // Device is already registered to a different ZTP profile.
            systemPrintf("This device is registered on a different profile. Please contact "
                         "support@sparkfun.com for more assistance. Please reference device ID: %s\r\n",
                         printDeviceId());

            httpClientModeNeeded = false; // Tell HTTP_Client to give up.
            displayAlreadyRegistered(5 * MILLISECONDS_IN_A_SECOND);

            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
        else if (ztpResponse == ZTP_UNKNOWN_ERROR)
        {
            systemPrintln("updateProvisioning: ZTP_UNKNOWN_ERROR");

            httpClientModeNeeded = false; // Tell HTTP_Client to give up.

            provisioningSetState(PROVISIONING_KEYS_REMAINING);
        }
    }
    break;
    case PROVISIONING_KEYS_REMAINING: {

        // Report expiration of keys if this PointPerfect service uses them
        if (pointPerfectServiceUsesKeys() == true)
        {
            if (online.rtc == true)
            {
                if (settings.pointPerfectNextKeyStart > 0)
                {
                    int daysRemaining =
                        daysFromEpoch(settings.pointPerfectNextKeyStart + settings.pointPerfectNextKeyDuration + 1);
                    systemPrintf("Days until PointPerfect keys expire: %d\r\n", daysRemaining);
                    if (daysRemaining >= 0)
                    {
                        paintKeyDaysRemaining(daysRemaining, 2 * MILLISECONDS_IN_A_SECOND);
                    }
                    else
                    {
                        paintKeysExpired();
                    }
                }
            }

            // Be sure we ignore any external RTCM sources
            gnss->rtcmOnGnssDisable();

            gnss->applyPointPerfectKeys(); // Send current keys, if available, to GNSS

            recordSystemSettings(); // Record these settings to unit
        }

        // Done with the network
        provisioningStop(__FILE__, __LINE__);
    }
    break;
    }

    // Periodically display the provisioning state
    if (PERIODIC_DISPLAY(PD_PROVISIONING_STATE) && !inMainMenu)
    {
        systemPrintf("Provisioning state: %s%s\r\n", provisioningStateName[provisioningState], line);
        PERIODIC_CLEAR(PD_PROVISIONING_STATE);
    }
}

void provisioningVerifyTables()
{
    // Verify the table length
    if (provisioningStateNameEntries != PROVISIONING_STATE_MAX)
        reportFatalError("Please fix provisioningStateName table to match ProvisioningStates");
}
