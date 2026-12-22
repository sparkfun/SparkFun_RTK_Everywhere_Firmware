/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
OTA.ino

  Over-The-Air (OTA) firmware update support
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef COMPILE_FIRMWARE_UPDATE

//----------------------------------------
// Constants
//----------------------------------------

// Automatic over-the-air (OTA) firmware update support
enum OtaState
{
    OTA_STATE_OFF = 0,
    OTA_STATE_WAIT_FOR_NETWORK,
    OTA_STATE_GET_SYSTEMS_TO_UPDATE,
    OTA_STATE_UPDATE_FIRMWARE,
    OTA_STATE_REBOOT,

    // Add new states here
    OTA_STATE_MAX
};

static const char *const otaStateNames[] = {"OTA_STATE_OFF",
                                            "OTA_STATE_WAIT_FOR_NETWORK",
                                            "OTA_STATE_GET_SYSTEMS_TO_UPDATE",
                                            "OTA_STATE_UPDATE_FIRMWARE",
                                            "OTA_STATE_REBOOT"};
static const int otaStateEntries = sizeof(otaStateNames) / sizeof(otaStateNames[0]);

static const char * const otaChipName[] =
{
    "ESP32",        // 0
    "LG290P",       // 1
    "Mosaic-X5",    // 2
    "UM980",        // 3
    "ZED-F9P",      // 4
    "ZED-X20P",     // 5
    "STM32WL",      // 6
    "IM19",         // 7
};
static const int otaChipNameEntries = sizeof(otaChipName) / sizeof(otaChipName[0]);

static const char * const otaSubsystem[] = {"SOC", "GNSS", "LoRa", "IMU"};
static const int otaSubsystemEntries = sizeof(otaSubsystem) / sizeof(otaSubsystem[0]);

static const char * otaRequestTypeName[] =
{
    "OTA_REQUEST_PRODUCT_RELEASE",  // 0
    "OTA_REQUEST_SKIP_UPDATE",      // 1
    "OTA_REQUEST_LATEST_VERSION",   // 2
    "OTA_REQUEST_USE_RC",           // 3
    "OTA_REQUEST_ALWAYS_UPDATE",    // 4
};
static const int otaRequestTypeNameEntries = sizeof(otaRequestTypeName) / sizeof(otaRequestTypeName[0]);

#define OTA_BUFFER_BYTES        (16 * 1024)

const char * otaGhRawCert = GITHUB_RAW_PUBLIC_CERT;
const char * otaGithubRaw = "https://raw.githubusercontent.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries";
const char * otaRawBranch = "/main";

//----------------------------------------
// Locals
//----------------------------------------

static uint32_t otaConnectTimer;
static uint8_t * otaCsvFileData;
static uint8_t * otaFirmwareBuffer;
static uint32_t otaLastUpdateCheck;
static uint8_t otaState;
static OTA_SUBSYSTEM_MASK otaUpdatesFound;

//----------------------------------------
// Release the URLs of a target
//----------------------------------------
void otaFreeTargetUrls(OTA_TARGET * target)
{
    if (target->_url)
    {
        rtkFree(target->_url, "Target URL");
        target->_url = nullptr;
    }
    if (target->_failsafeUrl)
    {
        rtkFree(target->_failsafeUrl, "Failsafe URL");
        target->_failsafeUrl = nullptr;
    }
    target->_failsafeBytes = 0;
    target->_failsafeCrc = 0;
}

//----------------------------------------
// Cleanup after running the updates
//----------------------------------------
void otaCleanup(bool keepTargets)
{
    OTA_TARGET * target;

    // Keep the targets for configuration (web, serial, ...)
    if (keepTargets == false)
    {
        // Release the targets
        otaUpdatesFound = 0;
        for (int subsysstemIndex = 0; subsysstemIndex < OTA_SUBSYSTEM_MAX; subsysstemIndex++)
        {
            target = &otaTarget[subsysstemIndex];
            target->_requestType = OTA_REQUEST_PRODUCT_RELEASE;
            target->_valid = false;
            otaFreeTargetUrls(target);
        }

        // Restore the developer selections saved in NVM
        otaRequestTypesLoad();
    }

    firmwareUpdateSetLaterSeconds(0);

    // Release the firmware buffer
    if (otaFirmwareBuffer)
    {
        rtkFree(otaFirmwareBuffer, "OTA firmware buffer");
        otaFirmwareBuffer = nullptr;
    }
    online.otaClient = false;
}

//----------------------------------------
// Determine if the running ESP32 firmware is the same image as a CSV entry.
// Release candidate and locally built firmware all report the same version
// number, so compare the image itself: the first fileBytes of the running
// app partition hold the image file that was installed.
// Inputs:
//   fileBytes: Size of the image file from the CSV file
//   crc: CRC-32 of the image file from the CSV file
// Outputs:
//   Returns true when the running firmware is this image
//----------------------------------------
bool otaEsp32RunningImageMatches(uint32_t fileBytes, uint32_t crc)
{
    const esp_partition_t *partition = esp_ota_get_running_partition();
    if ((partition == nullptr) || (fileBytes == 0) || (fileBytes > partition->size))
        return false;

    // Flash reads go to internal RAM: the cache is off during the read, so they
    // can't land in PSRAM
    const size_t chunkBytes = 4096;
    uint8_t *chunk = (uint8_t *)heap_caps_malloc(chunkBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (chunk == nullptr)
        return false;

    uint32_t imageCrc = 0;
    bool readOk = true;
    for (uint32_t offset = 0; offset < fileBytes; offset += chunkBytes)
    {
        size_t length = ((fileBytes - offset) < chunkBytes) ? (fileBytes - offset) : chunkBytes;
        if (esp_partition_read(partition, offset, chunk, length) != ESP_OK)
        {
            readOk = false;
            break;
        }
        imageCrc = crc32Compute(imageCrc, chunk, length);
    }
    heap_caps_free(chunk);

    if (settings.debugFirmwareUpdate)
        systemPrintf("Running ESP32 image (%s at 0x%06x) CRC: 0x%08x, server image CRC: 0x%08x\r\n",
                     partition->label, partition->address, imageCrc, crc);
    return readOk && (imageCrc == crc);
}

//----------------------------------------
// Compare local and remote version components; returns -1, 0, or 1.
// -1 if update is available, 0 if up to date, 1 if local version is newer than remote.
//----------------------------------------
int otaCompareVersions(int localMajor, int localMinor, int localPatch, int localRevision, int localReleaseCandidate,
                       int remoteMajor, int remoteMinor, int remotePatch, int remoteRevision, int remoteReleaseCandidate)
{
    int delta;
    const int No_Update_Higher_Version = 1;
    const int No_Update_Same_Version = 0;
    const int Update_Lower_Version = -1;

    // Display the parameters
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
        systemPrintf("%d.%d.%d.%d%s .vs. %d.%d.%d.%d%s\r\n",
                     localMajor, localMinor, localPatch, localRevision,
                     localReleaseCandidate ? " (debug build)" : "",
                     remoteMajor, remoteMinor, remotePatch, remoteRevision,
                     remoteReleaseCandidate ? " (debug build)" : "");

    // Always replace local release candidate firmware
    if (localReleaseCandidate)
        delta = Update_Lower_Version;

    // Update firmware if local version < remote version
    else if (localMajor != remoteMajor)
        delta = (localMajor < remoteMajor) ? Update_Lower_Version : No_Update_Higher_Version;
    else if (localMinor != remoteMinor)
        delta = (localMinor < remoteMinor) ? Update_Lower_Version : No_Update_Higher_Version;
    else if (localPatch != remotePatch)
        delta = (localPatch < remotePatch) ? Update_Lower_Version : No_Update_Higher_Version;
    else if (localRevision != remoteRevision)
        delta = (localRevision < remoteRevision) ? Update_Lower_Version : No_Update_Higher_Version;

    // Keep local firmware when the versions are equal
    else
        delta = No_Update_Same_Version;

    // Display the result
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
    {
        const char * selection = (delta == Update_Lower_Version) ? "Update" : "Keep existing";
        systemPrintf("%s\r\n", selection);
    }
    return delta;
}

//----------------------------------------
// Display the firmware update performance
//----------------------------------------
void otaDisplayPerformance(const char * subsystem,
                           const char * chip,
                           uint32_t startMsec,
                           uint32_t endMsec,
                           size_t fileBytes)
{
    uint64_t bytesPerSecond;
    uint32_t milliseconds;
    uint32_t seconds;

    milliseconds = endMsec - startMsec;
    bytesPerSecond = 1000ull * fileBytes / milliseconds;
    seconds = milliseconds / MILLISECONDS_IN_A_SECOND;
    milliseconds -= seconds * MILLISECONDS_IN_A_SECOND;
    systemPrintf("%s (%s) updated %d bytes in %d.%03d seconds with a rate of %lld bytes/second\r\n",
                 chip,
                 subsystem,
                 fileBytes,
                 seconds, milliseconds,
                 bytesPerSecond);
}

//----------------------------------------
// Display the firmware update start
//----------------------------------------
void otaFormatVersion(const int * version,
                      char * buffer,
                      size_t bufferBytes)
{
    // A subsystem that is offline (ie, LoRa not responding) reports 0.0.0.0
    if ((version[0] == 0) && (version[1] == 0) && (version[2] == 0) && (version[3] == 0))
        snprintf(buffer, bufferBytes, "Unknown%s", version[4] ? " (debug build)" : "");
    else if (version[3])
        snprintf(buffer, bufferBytes, "v%d.%d.%d.%d%s",
                 version[0], version[1], version[2], version[3],
                 version[4] ? " (debug build)" : "");
    else if (version[2])
        snprintf(buffer, bufferBytes, "v%d.%d.%d%s",
                 version[0], version[1], version[2],
                 version[4] ? " (debug build)" : "");
    else
        snprintf(buffer, bufferBytes, "v%d.%d%s",
                 version[0], version[1],
                 version[4] ? " (debug build)" : "");
}

//----------------------------------------
// Display the firmware update that is being attempted
//----------------------------------------
void otaPrintUpdateStart(const char * subsystem,
                         const char * chip,
                         const OTA_TARGET * target,
                         uint32_t laterSeconds)
{
    char localVersion[32];
    char remoteVersion[32];

    otaFormatVersion(target->_localVersion, localVersion, sizeof(localVersion));
    otaFormatVersion(target->_remoteVersion, remoteVersion, sizeof(remoteVersion));
    systemPrintf("%s (%s) updating from %s to %s",
                 subsystem, chip, localVersion, remoteVersion);
    firmwareUpdateSetLaterSeconds(laterSeconds);

    // Estimate the time of this file plus any steps that follow it
    uint32_t seconds = firmwareUpdateEstimateSeconds(chip, target->_fileBytes);
    if (seconds != FIRMWARE_UPDATE_TIME_UNKNOWN)
        seconds += laterSeconds;
    firmwareUpdateSetSecondsLeft(seconds);
    if (seconds != FIRMWARE_UPDATE_TIME_UNKNOWN)
    {
        char timeText[32];
        char message[64];
        firmwareUpdateFormatTime(seconds, timeText, sizeof(timeText));
        systemPrintf(", expected to take %s", timeText);

        // Web Config shows the estimate until the first progress report
        const char * statusId = firmwareUpdateWebsocketId(subsystem);
        if (statusId)
        {
            snprintf(message, sizeof(message), "Updating, expected to take %s", timeText);
            firmwareUpdateStatusWebsocket(statusId, message);
        }
    }
    systemPrintln();
}

//----------------------------------------
// Report subsystem firmware update status text to Web Config
//----------------------------------------
void otaFirmwareUpdateStatusWebsocket(uint8_t subsystemIndex, const char * message)
{
    if (subsystemIndex == OTA_SUBSYSTEM_ESP32)
        firmwareUpdateStatusWebsocket("espOtaFirmwareStatus", message);
    else if (subsystemIndex == OTA_SUBSYSTEM_GNSS)
        firmwareUpdateStatusWebsocket("gnssOtaFirmwareStatus", message);
    else if (subsystemIndex == OTA_SUBSYSTEM_LORA)
        firmwareUpdateStatusWebsocket("loraOtaFirmwareStatus", message);
    else if (subsystemIndex == OTA_SUBSYSTEM_IMU)
        firmwareUpdateStatusWebsocket("imuOtaFirmwareStatus", message);
}

//----------------------------------------
// Build the websocket update summary: EGI|E:v1.0>v2.0;G:v1.0>v2.0
//----------------------------------------
void otaBuildUpdateSummary(char * systemsToUpdate,
                           size_t systemsToUpdateBytes,
                           char * versionSummary,
                           size_t versionSummaryBytes)
{
    char localVersion[32];
    char remoteVersion[32];
    OTA_SUBSYSTEM_MASK mask;
    OTA_TARGET * target;

    memset(systemsToUpdate, 0, systemsToUpdateBytes);
    memset(versionSummary, 0, versionSummaryBytes);
    for (int index = 0; index < OTA_SUBSYSTEM_MAX; index++)
    {
        mask = otaGetSubsystemMaskFromSubsystem(index);
        if ((otaUpdatesFound & mask) == 0)
            continue;

        target = &otaTarget[index];
        systemsToUpdate[strlen(systemsToUpdate)] = otaSubsystem[index][0];

        otaFormatVersion(target->_localVersion, localVersion, sizeof(localVersion));
        otaFormatVersion(target->_remoteVersion, remoteVersion, sizeof(remoteVersion));
        snprintf(&versionSummary[strlen(versionSummary)],
                 versionSummaryBytes - strlen(versionSummary),
                 "%c:%s>%s;", otaSubsystem[index][0], localVersion, remoteVersion);
    }
}

//----------------------------------------
// Forget the updates found by an earlier check, so the next update checks again. The targets were chosen
// with the release candidate choices in place at the time of the check.
//----------------------------------------
void otaForgetUpdatesFound()
{
    // A check or update in progress keeps its targets
    if ((otaState != OTA_STATE_OFF) || (otaUpdatesFound == 0))
        return;

    otaUpdatesFound = 0;
    for (int index = 0; index < OTA_SUBSYSTEM_MAX; index++)
    {
        OTA_TARGET *target = &otaTarget[index];
        target->_valid = false;
        otaFreeTargetUrls(target);
    }
    if (settings.debugFirmwareUpdate)
        systemPrintln("Release candidate choice changed: the next update checks for firmware again");
}

//----------------------------------------
// Report the subsystems about to be installed, with the version change for each, to the CLI
// Ex: $SPEXE,UPDATEFIRMWARE,INSTALLING,"S:2.2>2.3;G:4.14.4>4.14.10.1;"
//----------------------------------------
void otaReportInstalling()
{
    char systemsToUpdate[OTA_SUBSYSTEM_MAX + 1];
    char versionSummary[320];

    otaBuildUpdateSummary(systemsToUpdate, sizeof(systemsToUpdate), versionSummary, sizeof(versionSummary));
    systemPrintf("Installing firmware: %s\r\n", versionSummary);
    commandSendStringResponse((char *)"SPEXE", (char *)"UPDATEFIRMWARE,INSTALLING", versionSummary);
}

//----------------------------------------
// Display the subsystem
//----------------------------------------
void otaDisplayTarget(OTA_TARGET * target)
{
    int subsystem = target - &otaTarget[0];

    // Display the firmware update status for this subsystem
    target = &otaTarget[subsystem];
    systemPrintln("=================================================");
    systemPrintf("%s: %s\r\n", otaSubsystem[subsystem],
                 otaGetRequestNameFromRequestType(target->_requestType));

    systemPrintf("%d.%d.%d.%d%s",
                 target->_localVersion[0], target->_localVersion[1],
                 target->_localVersion[2], target->_localVersion[3],
                 target->_localVersion[4] ? " (debug build)" : "");

    if ((target->_requestType != OTA_REQUEST_SKIP_UPDATE) && target->_url)
        systemPrintf(" --> %d.%d.%d.%d%s",
                     target->_remoteVersion[0], target->_remoteVersion[1],
                     target->_remoteVersion[2], target->_remoteVersion[3],
                     target->_remoteVersion[4] ? " (debug build)" : "");
    systemPrintln();
    if (target->_url)
        systemPrintf("URL: %s\r\n", target->_url ? target->_url : "None");
    if ((target->_requestType != OTA_REQUEST_SKIP_UPDATE) && target->_url)
    {
        systemPrintf("File bytes: %d (0x%08x)\r\n", target->_fileBytes, target->_fileBytes);
        systemPrintf("CRC: 0x%08x\r\n", target->_crc);
    }
    if (settings.debugFirmwareUpdate && otaDebugVerbose)
    {
        systemPrintf("subsystem; %p\r\n", subsystem);
        systemPrintf("target; %p\r\n", target);
        systemPrintf("subsystemInfo; %p\r\n", &otaSubsystemInfoTable[subsystem]);
    }
}

//----------------------------------------
// Display the subsystem
//----------------------------------------
void otaDisplayTargets()
{
    bool displayed;
    OTA_SUBSYSTEM_MASK productSubsystems;
    OTA_TARGET * target;

    // Debug output only
    if (settings.debugFirmwareUpdate == false)
        return;

    // Display each of the targets for this platform
    displayed = false;
    productSubsystems = otaGetProductSubsystemSupport();
    for (int subsystem = 0; subsystem < OTA_SUBSYSTEM_MAX; subsystem++)
    {
        if ((productSubsystems & otaGetSubsystemMaskFromSubsystem(subsystem)) == 0)
            continue;

        // Skip over invalid entries
        target = &otaTarget[subsystem];

        // Display the firmware update status for this subsystem
        otaDisplayTarget(target);
        displayed = true;
    }

    if (displayed)
        systemPrintln("=================================================");
}

//----------------------------------------
// Tell the serial user the result of the firmware version check
//----------------------------------------
void otaReportVersionCheck()
{
    OTA_SUBSYSTEM_MASK mask;
    OTA_SUBSYSTEM_MASK productSubsystems;
    OTA_TARGET * target;

    productSubsystems = otaGetProductSubsystemSupport();
    systemPrintln(otaEqualSigns);
    for (int subsystem = 0; subsystem < OTA_SUBSYSTEM_MAX; subsystem++)
    {
        mask = otaGetSubsystemMaskFromSubsystem(subsystem);
        if ((productSubsystems & mask) == 0)
            continue;

        target = &otaTarget[subsystem];
        systemPrintf("%s: %d.%d.%d.%d%s", otaSubsystem[subsystem],
                     target->_localVersion[0], target->_localVersion[1],
                     target->_localVersion[2], target->_localVersion[3],
                     target->_localVersion[4] ? " (debug build)" : "");

        if (otaUpdatesFound & mask)
            systemPrintf(" - update available: %d.%d.%d.%d%s\r\n",
                         target->_remoteVersion[0], target->_remoteVersion[1],
                         target->_remoteVersion[2], target->_remoteVersion[3],
                         target->_remoteVersion[4] ? " (debug build)" : "");
        else
            systemPrintln(" - firmware is current");
    }
    if (otaUpdatesFound)
        systemPrintln("Select 'u' in the Firmware Update menu to install the new firmware");
    systemPrintln(otaEqualSigns);
}

//----------------------------------------
// Compute the CRC over a data stream
//----------------------------------------
bool otaStreamCrc(NetworkClient * stream,
                  size_t fileBytes,
                  uint32_t &expectedCrc,
                  uint8_t * buffer,
                  size_t packetBytes)
{
    HardwareSerial * loraSerial;
    bool success;

    do
    {
        success = false;

        // Display the parameters
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
        {
            systemPrintf("fileBytes: %d\r\n", fileBytes);
            systemPrintf("expectedCrc: 0x%08x\r\n", expectedCrc);
            systemPrintf("packetBytes: %d\r\n", packetBytes);
        }

        // Compute the CRC across the entire file
        expectedCrc = 0;

        // Loop until all data has been transferred or another error occurs.
        // HTTPS conections remain open even after the data has been transferred
        // and HTTP connections close after data has been transferred but some
        // may still be available.  Only test the network connection when no
        // data is available.
        unsigned long lastDataTime = millis();
        size_t validData = 0;
        while (fileBytes > 0)
        {
            // Wait until some data is available
            size_t availableBytes = stream->available();
            if (availableBytes == 0)
            {
                // Verify network connection
                if (stream->connected() == false)
                {
                    systemPrintln("ERROR: lost connection to network server");
                    break;
                }

                // Check for network timeout
                if ((millis() - lastDataTime) > OTA_DATA_TIMEOUT)
                {
                    systemPrintln("ERROR: Timed out waiting for data");
                    break;
                }
                delay(1);
                continue;
            }
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("availableBytes: %d\r\n", availableBytes);

            // Read the received data
            size_t bytesToRead = min(availableBytes, packetBytes - validData);
            int bytesRead = stream->readBytes(&buffer[validData], bytesToRead);
            if (settings.debugFirmwareUpdate && otaDebugVerbose)
                systemPrintf("bytesRead: %d\r\n", bytesRead);
            if (bytesRead <= 0)
            {
                systemPrintln("ERROR: Failed reading data from network");
                break;
            }
            validData += bytesRead;

            // Fill the packet
            if ((validData < packetBytes) && (validData != fileBytes))
                continue;

            // Compute the CRC
            expectedCrc = crc32Compute(expectedCrc, buffer, validData);

            // Account for this data
            fileBytes -= validData;
            lastDataTime = millis();
            validData = 0;
        }
        if (fileBytes)
            break;
        success = true;
    } while (0);

    // Display the number of bytes remaining
    if (fileBytes && settings.debugFirmwareUpdate)
        systemPrintf("fileBytes: %d\r\n", fileBytes);

    // Display the CRC value
    else if (settings.debugFirmwareUpdate)
        systemPrintf("expectedCrc: 0x%08x\r\n", expectedCrc);

    return success;
}

//----------------------------------------
// Open the stream to compute the CRC
//----------------------------------------
bool otaComputeCrc(const char * url,
                   size_t &fileBytes,
                   uint32_t &expectedCrc,
                   uint8_t * buffer,
                   size_t packetBytes)
{
    HTTPClient https;
    NetworkClientSecure secureClient;
    NetworkClient * stream;
    bool success;

    do
    {
        success = false;

        // Display the firmware update being attempted
        systemPrintf("Computing the CRC\r\n");

        if (url)
        {
            // Connect to the web server and get the file size and stream
            if (serverConnectUsingUrl("tbd",
                                      "tbd",
                                      url,
                                      secureClient,
                                      stream,
                                      https,
                                      nullptr,
                                      HTTP_CODE_OK,
                                      fileBytes) == false)
            {
                break;
            }
        }
        else
        {
            systemPrintln("URL not specified");
            break;
        }

        // Start the firmware update and display any streaming errors
        if (otaStreamCrc(stream,
                         fileBytes,
                         expectedCrc,
                         buffer,
                         packetBytes) == false)
        {
            break;
        }
        success = true;
    } while (0);

    // Release the resources
    https.end();
    return success;
}

//----------------------------------------
// Get the file from the web, and initiate firmware update
//----------------------------------------
bool otaFirmwareUpdate(const char * subsystem,
                       const char * chip,
                       const char * url,
                       const OTA_TARGET * target,
                       const OTA_SUBSYSTEM_INFO * subsystemInfo,
                       uint8_t * buffer,
                       size_t packetBytes,
                       uint32_t laterSeconds)
{
    size_t fileBytes;
    HTTPClient https;
    NetworkClientSecure secureClient;
    NetworkClient * stream;
    bool success;

    do
    {
        success = false;

        // Verify that a URL was specified
        if(settings.debugFirmwareUpdate)
            systemPrintf("URL: %s\r\n", url ? url : "[nullptr]");
        if ((url == nullptr) || (strlen(url) == 0))
        {
            systemPrintln("ERROR: No URL was specified!");
            break;
        }

        // Display the firmware update being attempted
        otaPrintUpdateStart(subsystem, chip, target, laterSeconds);
        displayFirmwareStartUpdate(subsystem);

        // Connect to the web server and get the file size and stream
        if (serverConnectUsingUrl(subsystem,
                                  chip,
                                  url,
                                  secureClient,
                                  stream,
                                  https,
                                  nullptr,
                                  HTTP_CODE_OK,
                                  fileBytes) == false)
        {
            break;
        }
        otaFileBytes = fileBytes;

        // Verify the file size
        if (fileBytes != target->_fileBytes)
        {
            // The file is different than advertized
            systemPrintf("ERROR: URL file size (%d) is different than CSV file size(%d)!\r\n",
                         fileBytes, target->_fileBytes);
            break;
        }

        // Initialize the progress bar
        firmwareUpdateProgressReset(fileBytes);

        // Start the firmware update and display any streaming errors
        if (subsystemInfo->_streamFirmware(subsystem,
                                           chip,
                                           stream,
                                           fileBytes,
                                           target->_crc,
                                           buffer,
                                           packetBytes) == false)
        {
            break;
        }
        success = true;
    } while (0);

    // Display the firmware update status
    systemPrintln(otaEqualSigns);
    if (success)
        systemPrintf("%s (%s) firmware update completed successfully\r\n", subsystem, chip);
    else
        systemPrintf("%s (%s) firmware update failed!\r\n", subsystem, chip);
    systemPrintln(otaEqualSigns);

    // Done with the web server.  The NetworkClient* and HTTPClient objects are
    // released automatically as the routine exits since they are stack local variables.
    https.end();
    return success;
}

//----------------------------------------
// Get chip name from chip ID
//----------------------------------------
const char * otaGetChipNameFromChipId(uint8_t chipId)
{
    if (chipId < otaChipNameEntries)
        return otaChipName[chipId];
    return "Unknown";
}

//----------------------------------------
// Determine the product subsystem support
//----------------------------------------
OTA_SUBSYSTEM_MASK otaGetProductSubsystemSupport()
{
    const OTA_SUBSYSTEM_INFO * subsystemInfo;
    OTA_SUBSYSTEM_MASK subsystemMask;

    // Walk the subsystems
    subsystemMask = 0;
    for (int subsystem = 0; subsystem < OTA_SUBSYSTEM_MAX; subsystem++)
    {
        // Determine if this platform supports this device
        subsystemInfo = otaGetSubsystemInfo(subsystem);
        if (subsystemInfo)
            subsystemMask |= otaGetSubsystemMaskFromSubsystem(subsystem);
    }

    // Facet FP and Torch hardware can include an IM19 even when corrupt firmware prevents detection.
    if ((productVariant == RTK_FACET_FP) || (productVariant == RTK_TORCH))
        subsystemMask |= OTA_DEVICE_IMU;
    return subsystemMask;
}

//----------------------------------------
// Get the firmware update state name from a firmware state
//----------------------------------------
const char * otaGetRequestNameFromRequestType(uint8_t requestType)
{
    if (requestType == OTA_REQUEST_PRODUCT_RELEASE)
        return "Update to product release";
    if (requestType == OTA_REQUEST_SKIP_UPDATE)
        return "Skip update";
    if (requestType == OTA_REQUEST_LATEST_VERSION)
        return "Check version, select latest version";
    if (requestType == OTA_REQUEST_USE_RC)
        return "Use RC version";
    if (requestType == OTA_REQUEST_ALWAYS_UPDATE)
        return "Always update";

    // This code should only be reached during call to otaVerifyTables
    systemPrintf("ERROR: Unknown request type: %d\r\n", requestType);
    reportFatalError("Add missing request type to OTA_FIRMWARE_UPDATE_REQUEST");
    return "Unknown";
}

//----------------------------------------
// Get the firmware update request name from a subsystem
//----------------------------------------
const char * otaGetRequestNameFromSubsystem(uint8_t subsystem)
{
    return otaGetRequestNameFromRequestType(otaGetRequestTypeFromSubsystem(subsystem));
}

//----------------------------------------
// Get the request type fromm a subsystem
//----------------------------------------
uint8_t otaGetRequestTypeFromSubsystem(uint8_t subsystem)
{
    if (subsystem >= OTA_SUBSYSTEM_MAX)
    {
        // This code should only be reached during call to otaVerifyTables
        systemPrintf("ERROR: Unknown subsystem: %d\r\n", subsystem);
        reportFatalError("Add missing subsystem to OTA_SUBSYSTEM");
        return 0;
    }
    return otaTarget[subsystem]._requestType;
}

//----------------------------------------
// Get the request type name from the request type
//----------------------------------------
const char * otaGetRequestTypeName(uint8_t requestType)
{
    if (requestType < OTA_REQUEST_MAX)
        return otaRequestTypeName[requestType];
    else
        return "Unknown request type";
}

//----------------------------------------
// Determine the request type to actually use for a subsystem's update check.
// The sticky per-subsystem overrides (Always update, Use RC, Skip, etc., set via the
// serial menu's developer options and stored in settings.otaRequest*) only take effect
// while developer options or beta firmware is active for this boot/session. Otherwise
// every subsystem simply follows the normal product-release update path, so a developer
// override left over from a prior session can't silently keep forcing updates.
//----------------------------------------
uint8_t otaEffectiveRequestType(uint8_t subsystemIndex)
{
    if (subsystemIndex == OTA_SUBSYSTEM_ESP32)
    {
        // Beta firmware always means "check for an ESP32 RC", independent of developer options
        if (otaAllowBetaFirmware)
            return OTA_REQUEST_USE_RC;
        if (otaDeveloperOptions)
            return otaTarget[subsystemIndex]._requestType;
        return OTA_REQUEST_PRODUCT_RELEASE;
    }

    // GNSS, LoRa, IMU: beta firmware unlocks whatever override the developer already selected
    if (otaDeveloperOptions || otaAllowBetaFirmware)
        return otaTarget[subsystemIndex]._requestType;
    return OTA_REQUEST_PRODUCT_RELEASE;
}

//----------------------------------------
// Get the required updates
//----------------------------------------
OTA_SUBSYSTEM_MASK otaGetRequiredUpdates(const char * fileData,
                                         size_t fileBytes,
                                         int fieldCount,
                                         int lineCount,
                                         bool debug,
                                         bool verbose)
{    const char * buffer;
    const char * bufferEnd;
    const char * chip;
    const char * csvEntry;
    const OTA_SUBSYSTEM_INFO * subsystemInfo;
    int fieldIndex;
    int lineIndex;
    int major;
    int minor;
    const char * model;
    int patch;
    const char * productSubsystem;
    int releaseCandidate;
    int revision;
    bool skipUpdate;
    const char * subsystem;
    OTA_TARGET * target;
    OTA_SUBSYSTEM_MASK updatesFound;
    int versionDelta;
    uint8_t requestType;

    // Walk the list of subsystems
    updatesFound = 0;
    for (int8_t subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
    {
        productSubsystem = otaSubsystem[subsystemIndex];
        target = &otaTarget[subsystemIndex];
        subsystem = otaSubsystem[subsystemIndex];
        skipUpdate = false;

        // Discard the URLs from any previous check
        otaFreeTargetUrls(target);

        // Set the default version number (0.0.0.0)
        memset(target->_localVersion, 0, sizeof(target->_localVersion));
        memset(target->_remoteVersion, 0, sizeof(target->_remoteVersion));

        // Verify that this platform supports this subsystem
        subsystemInfo = otaGetSubsystemInfo(subsystemIndex);
        if (subsystemInfo == nullptr)
        {
            if (debug && verbose)
                systemPrintf("%s not implemented\r\n", productSubsystem);
            target->_requestType = OTA_REQUEST_SKIP_UPDATE;
            continue;
        }
        chip = otaChipName[subsystemInfo->_chip];

        // Get the current firmware version
        bool localVersionKnown = true;
        if (subsystemInfo->_getVersion)
            localVersionKnown = subsystemInfo->_getVersion(target->_localVersion[0],
                                                           target->_localVersion[1],
                                                           target->_localVersion[2],
                                                           target->_localVersion[3],
                                                           target->_localVersion[4]);

        // Only honor the sticky per-subsystem override (target->_requestType) when developer
        // options or beta firmware is active this session; otherwise use the normal update path
        requestType = otaEffectiveRequestType(subsystemIndex);

        // Determine if this subsystem is being skipped
        if (requestType == OTA_REQUEST_SKIP_UPDATE)
        {
            // Subsystem being skipped
            if (debug && verbose)
                systemPrintf("%s skip requested\r\n", productSubsystem);
            continue;
        }

        // Without the running version, the comparison would use 0.0.0.0 and offer the
        // firmware on every check. Only a forced update installs it in that case.
        if ((localVersionKnown == false) && (requestType != OTA_REQUEST_ALWAYS_UPDATE))
        {
            if (debug)
                systemPrintf("%s firmware version unknown, skipping\r\n", productSubsystem);
            continue;
        }

        // Skip over the CSV file header line
        buffer = fileData;
        bufferEnd = &buffer[fileBytes];
        buffer = csvNextLine(buffer, bufferEnd, fieldCount);

        // Determine if a release candidate should be used
        if (requestType == OTA_REQUEST_USE_RC)
        {
            // Attempt to locate the release candidate line
            for (lineIndex = 1; lineIndex < lineCount; lineIndex++)
            {
                subsystem = csvGetField(fileData, fieldCount, buffer, "subsystem");
                if ((strcmp(subsystem, productSubsystem) == 0)
                    && (strcmp(csvGetField(fileData, fieldCount, buffer, "chip"), chip) == 0))
                {
                    // Get the values from the CSV file
                    major = csvGetNumber(fileData, fieldCount, buffer, "version_major");
                    minor = csvGetNumber(fileData, fieldCount, buffer, "version_minor");
                    patch = csvGetNumber(fileData, fieldCount, buffer, "version_patch");
                    revision = csvGetNumber(fileData, fieldCount, buffer, "version_revision");
                    releaseCandidate = csvGetNumber(fileData, fieldCount, buffer, "release_candidate");

                    // Determine if a release candidate version is available
                    if (releaseCandidate)
                    {
                        if (debug && verbose)
                            systemPrintf("%s release candidate firmware found\r\n", productSubsystem);

                        // Save the URL for the update
                        otaGetUrl(target, subsystemInfo, csvGetField(fileData,
                                                                     fieldCount,
                                                                     buffer,
                                                                     "file_name"));
                        target->_fileBytes = csvGetNumber(fileData, fieldCount, buffer, "file_bytes");
                        target->_crc = csvGetNumber(fileData, fieldCount, buffer, "file_crc32");
                        otaGetFailsafe(target, subsystemInfo, fileData, fileBytes, fieldCount, lineCount);

                        // Save the new firmware version
                        target->_remoteVersion[0] = major;
                        target->_remoteVersion[1] = minor;
                        target->_remoteVersion[2] = patch;
                        target->_remoteVersion[3] = revision;
                        target->_remoteVersion[4] = releaseCandidate;

                        // Skip the release candidate that is already running
                        if ((subsystemInfo->_subsystem == OTA_SUBSYSTEM_ESP32)
                            && otaEsp32RunningImageMatches(target->_fileBytes, target->_crc))
                        {
                            if (debug)
                                systemPrintf("%s release candidate is already installed\r\n", productSubsystem);
                        }
                        else
                            updatesFound |= otaGetSubsystemMaskFromSubsystem(subsystemInfo->_subsystem);
                        break;
                    }
                    if (debug && verbose)
                        systemPrintf("%s not a release candidate\r\n", productSubsystem);
                }

                // Try the next line
                buffer = csvNextLine(buffer, bufferEnd, fieldCount);
            }

            // Skip to next subsystem if RC is being used
            if (lineIndex < lineCount)
                continue;
        }

        // Skip over the CSV file header line
        buffer = fileData;
        bufferEnd = &buffer[fileBytes];
        buffer = csvNextLine(buffer, bufferEnd, fieldCount);

        // Locate the subsystem line
        for (lineIndex = 1; lineIndex < lineCount; lineIndex++)
        {
            model = csvGetField(fileData, fieldCount, buffer, "model");
            subsystem = csvGetField(fileData, fieldCount, buffer, "subsystem");
            if ((strcmp(subsystem, productSubsystem) == 0)
                && (strcmp(csvGetField(fileData, fieldCount, buffer, "chip"), chip) == 0))
            {
                // Release candidates are not allowed for forced updates or newer versions
                releaseCandidate = csvGetNumber(fileData, fieldCount, buffer, "release_candidate");
                if (releaseCandidate)
                {
                    if (debug && verbose)
                        systemPrintf("%s skipping the release candidate\r\n", productSubsystem);

                    // Try the next line
                    buffer = csvNextLine(buffer, bufferEnd, fieldCount);
                    continue;
                }

                // Get the values from the CSV file
                major = csvGetNumber(fileData, fieldCount, buffer, "version_major");
                minor = csvGetNumber(fileData, fieldCount, buffer, "version_minor");
                patch = csvGetNumber(fileData, fieldCount, buffer, "version_patch");
                revision = csvGetNumber(fileData, fieldCount, buffer, "version_revision");

                // Compare the versions
                // Returns (local version - CSV version): -1, 0, 1
                versionDelta = otaCompareVersions(target->_localVersion[0],
                                                  target->_localVersion[1],
                                                  target->_localVersion[2],
                                                  target->_localVersion[3],
                                                  target->_localVersion[4],
                                                  major, minor, patch, revision,
                                                  releaseCandidate);

                // Determine if a newer version of firmware is available
                if (debug && verbose)
                    systemPrintf("%s firmware found, versionDelta: %d\r\n",
                                 productSubsystem, versionDelta);

                // Subsystem not implemented is handled in the outer loop above
                // Skip is handled in the outer loop above
                // RC is handled in the previous line loop section above

                // Product release firmware always matches the first entry
                if (requestType == OTA_REQUEST_PRODUCT_RELEASE)
                {
                    // This is the first entry. Skip the update when the versions
                    // match, but leave the request type alone so that a later
                    // check still looks for newer firmware.
                    skipUpdate = (versionDelta == 0);
                    break;
                }

                // Forced and latest always match the wildcard entry
                if (strcmp(model, "*") != 0)
                {
                    // Not a wild card entry, try the next line
                    buffer = csvNextLine(buffer, bufferEnd, fieldCount);
                    continue;
                }

                // Check the version for latest or RC requests
                if (((requestType == OTA_REQUEST_LATEST_VERSION)
                    || (requestType == OTA_REQUEST_USE_RC))
                    && (versionDelta >= 0))
                {
                    skipUpdate = true;
                }
                break;
            }

            // Try the next line
            buffer = csvNextLine(buffer, bufferEnd, fieldCount);
        }

        // Save the firmware update URL if found
        if (lineIndex < lineCount)
        {
            // Release candidate or local firmware is always replaced, unless it is
            // already this image
            if ((skipUpdate == false)
                && (requestType != OTA_REQUEST_ALWAYS_UPDATE)
                && (subsystemInfo->_subsystem == OTA_SUBSYSTEM_ESP32)
                && target->_localVersion[4]
                && otaEsp32RunningImageMatches(csvGetNumber(fileData, fieldCount, buffer, "file_bytes"),
                                               csvGetNumber(fileData, fieldCount, buffer, "file_crc32")))
                skipUpdate = true;

            if (skipUpdate == false)
            {
                // Save the URL for the update
                otaGetUrl(target, subsystemInfo, csvGetField(fileData,
                                                             fieldCount,
                                                             buffer,
                                                             "file_name"));
                target->_fileBytes = csvGetNumber(fileData, fieldCount, buffer, "file_bytes");
                target->_crc = csvGetNumber(fileData, fieldCount, buffer, "file_crc32");
                updatesFound |= otaGetSubsystemMaskFromSubsystem(subsystemInfo->_subsystem);
                otaGetFailsafe(target, subsystemInfo, fileData, fileBytes, fieldCount, lineCount);
            }

            // Save the new firmware version
            target->_remoteVersion[0] = major;
            target->_remoteVersion[1] = minor;
            target->_remoteVersion[2] = patch;
            target->_remoteVersion[3] = revision;
            target->_remoteVersion[4] = releaseCandidate;
        }
    }
    return updatesFound;
}

//----------------------------------------
// Locate the subsystem info table entry
//----------------------------------------
const OTA_SUBSYSTEM_INFO * otaGetSubsystemInfo(uint8_t subsystem)
{
    const OTA_SUBSYSTEM_INFO * subsystemInfo;

    if (settings.debugFirmwareUpdate && otaDebugVerbose)
    {
        systemPrintf("Searching for productVariant: %d or All: %d\r\n",
                     productVariant, RTK_ALL);
        systemPrintf("Searching for subsystem: %d (%s)\r\n",
                     subsystem, otaSubsystem[subsystem]);
    }

    // Walk the device table
    for (int index = 0; index < otaSubsystemInfoTableEntries; index++)
    {
        // Determine if this product supports this device
        // RTK_ALL, present == nullptr: All products use the ESP32
        // RTK_ALL, present != nullptr: Detect subsystem across products, all use same chip
        //                              IMU, LoRa
        // product, present == nullptr: All postcards use the LG290P GNSS
        // product, present != nullptr: Detect subsystem in product
        //                              GNSS in Facet FP needs to be detected
        subsystemInfo = &otaSubsystemInfoTable[index];
        if ((subsystemInfo->_subsystem == subsystem)
            && (((subsystemInfo->_productVariant == RTK_ALL)
                && ((subsystemInfo->_present == nullptr)
                    || *subsystemInfo->_present))
                || ((subsystemInfo->_productVariant == productVariant)
                    && ((subsystemInfo->_present == nullptr)
                        || *subsystemInfo->_present))))
        {
            return subsystemInfo;
        }

        // Allow explicit IMU recovery updates when tilt detection failed.
        // Requires developer options (or beta firmware) to be active - see otaEffectiveRequestType()
        if ((subsystem == OTA_SUBSYSTEM_IMU)
            && ((productVariant == RTK_FACET_FP) || (productVariant == RTK_TORCH))
            && (subsystemInfo->_subsystem == OTA_SUBSYSTEM_IMU)
            && (subsystemInfo->_chip == OTA_CHIP_IM19)
            && (otaEffectiveRequestType(OTA_SUBSYSTEM_IMU) == OTA_REQUEST_ALWAYS_UPDATE))
        {
            return subsystemInfo;
        }
    }
    return nullptr;
}

//----------------------------------------
// Convert the subsystem ID into a subsystem mask
//----------------------------------------
OTA_SUBSYSTEM_MASK otaGetSubsystemMaskFromSubsystem(uint8_t subsystem)
{
    return (1 << subsystem);
}

//----------------------------------------
// Get the URL and CERT for the link in the CSV file
//----------------------------------------
void otaGetUrl(OTA_TARGET * target,
               const OTA_SUBSYSTEM_INFO * subsystemInfo,
               const char * fileName)
{
    // Free any previous URL value
    if (target->_url)
    {
        rtkFree(target->_url, "Target URL");
        target->_url = nullptr;
    }
    target->_url = otaBuildUrl(subsystemInfo, fileName, "Target URL");
}

//----------------------------------------
// Get the failsafe file listed for this chip ("<chip>-Failsafe" in the chip field). The firmware
// update installs it first when the receiver needs it, and the size and CRC from the CSV file
// save downloading the file once to compute them. Older firmware skips these lines because it
// does not support the chip name.
//----------------------------------------
void otaGetFailsafe(OTA_TARGET * target,
                    const OTA_SUBSYSTEM_INFO * subsystemInfo,
                    const char * fileData,
                    size_t fileBytes,
                    int fieldCount,
                    int lineCount)
{
    char failsafeChip[32];
    const char * buffer;
    const char * bufferEnd;

    snprintf(failsafeChip, sizeof(failsafeChip), "%s-Failsafe", otaChipName[subsystemInfo->_chip]);

    // Skip over the CSV file header line
    buffer = fileData;
    bufferEnd = &buffer[fileBytes];
    buffer = csvNextLine(buffer, bufferEnd, fieldCount);
    for (int lineIndex = 1; lineIndex < lineCount; lineIndex++)
    {
        if ((strcmp(csvGetField(fileData, fieldCount, buffer, "subsystem"),
                    otaSubsystem[subsystemInfo->_subsystem]) == 0)
            && (strcmp(csvGetField(fileData, fieldCount, buffer, "chip"), failsafeChip) == 0))
        {
            if (target->_failsafeUrl)
                rtkFree(target->_failsafeUrl, "Failsafe URL");
            target->_failsafeUrl = otaBuildUrl(subsystemInfo,
                                               csvGetField(fileData, fieldCount, buffer, "file_name"),
                                               "Failsafe URL");
            target->_failsafeBytes = csvGetNumber(fileData, fieldCount, buffer, "file_bytes");
            target->_failsafeCrc = csvGetNumber(fileData, fieldCount, buffer, "file_crc32");
            return;
        }
        buffer = csvNextLine(buffer, bufferEnd, fieldCount);
    }
}

//----------------------------------------
// Build the URL for a file name or URL in the CSV file. Returns an allocated string or nullptr.
//----------------------------------------
char * otaBuildUrl(const OTA_SUBSYSTEM_INFO * subsystemInfo,
                   const char * fileName,
                   const char * allocationName)
{
    char * buffer;
    String urlString;

    // Handle CSV file without file_name field
    if (fileName == nullptr)
        return nullptr;

    // Determine the new value
    if ((strncmp("http:", fileName, 5) == 0) || (strncmp("https:", fileName, 6) == 0))
        urlString = fileName;
    else
    {
        // https://raw.githubusercontent.com/sparkfun/SparkFun_RTK_Everywhere_Firmware_Binaries
        // /main
        // /imu/im19
        // /20260522185649_VH2_B2.2_A11.4.1_131b44ecee0bdad5670c7.enc
        //
        // Build the raw URL
        urlString = subsystemInfo->_server;
        if (subsystemInfo->_branch)
            urlString += subsystemInfo->_branch;
        urlString += subsystemInfo->_directory;
        urlString += "/";
        urlString += fileName;
    }

    // Allocate a buffer for the URL
    buffer = (char *)rtkMalloc(urlString.length() + 1, allocationName);
    if (buffer == nullptr)
    {
        systemPrintf("Failed to allocate URL buffer for %s\r\n", otaSubsystem[subsystemInfo->_subsystem]);
        return nullptr;
    }

    // Save the URL value
    strcpy(buffer, urlString.c_str());
    return buffer;
}

//----------------------------------------
// Determine if this product supports this chip
//----------------------------------------
bool otaIsChipSupported(const char * subsystem, const char * chip)
{
    const OTA_SUBSYSTEM_INFO * subsystemInfo;

    if (subsystem && chip)
    {
        // Locate the subsystem and chip
        for (int index = 0; index < otaSubsystemInfoTableEntries; index++)
        {
            subsystemInfo = &otaSubsystemInfoTable[index];
            if (strcmp(otaSubsystem[subsystemInfo->_subsystem], subsystem) != 0)
                continue;
            if (strcmp(otaChipName[subsystemInfo->_chip], chip) != 0)
                continue;

            // Verify that this product supports the chip
            return ((subsystemInfo->_present == nullptr) || *subsystemInfo->_present);
        }
    }
    return false;
}

//----------------------------------------
// Determine if this product supports the chip of a failsafe line: "<chip>-Failsafe"
//----------------------------------------
bool otaIsFailsafeChipSupported(const char * subsystem, const char * chip)
{
    const char * suffix = "-Failsafe";
    char baseChip[32];
    size_t length;

    if ((subsystem == nullptr) || (chip == nullptr))
        return false;
    length = strlen(chip);
    if ((length <= strlen(suffix)) || (length >= sizeof(baseChip))
        || (strcmp(&chip[length - strlen(suffix)], suffix) != 0))
        return false;
    memcpy(baseChip, chip, length - strlen(suffix));
    baseChip[length - strlen(suffix)] = 0;
    return otaIsChipSupported(subsystem, baseChip);
}

//----------------------------------------
// Display the OTA portion of the firmware menu
//----------------------------------------
void otaMenuDisplay(OTA_SUBSYSTEM_MASK platformDevices,
                    bool * developerOptionsAddr,
                    char *currentVersion)
{
    bool developerOptions = *developerOptionsAddr;
    OTA_SUBSYSTEM_MASK productSubsystems = otaGetProductSubsystemSupport();
    OTA_TARGET * target;
    int targetCount;
    bool targetsValid;

    // Initialize the OTA targets
    targetsValid = true;
    targetCount = 0;
    for (int subsystem = 0; subsystem < OTA_SUBSYSTEM_MAX; subsystem++)
    {
        if (otaUpdatesFound & otaGetSubsystemMaskFromSubsystem(subsystem))
            targetCount += 1;
    }

    // Display the targets
    otaDisplayTargets();

    // Display the results of the last firmware version check
    if (otaUpdatesFound)
        otaReportVersionCheck();

    // Automatic firmware updates
    systemPrintf("a) Automatic firmware updates: %s\r\n", settings.enableAutoFirmwareUpdate ? "Enabled" : "Disabled");

    systemPrintf("c) Check for product firmware updates: %s\r\n",
                 otaRequestFirmwareVersionCheck ? "Requested" : "Not requested");
    if (developerOptions)
        systemPrintf("C) Check for newer firmware for all subssystems\r\n");

    systemPrintf("d) %s developer options\r\n", developerOptions ? "Disable" : "Enable");
    if (developerOptions)
        systemPrintf("D) Firmware debugging: %s\r\n", settings.debugFirmwareUpdate ? "Enabled" : "Disabled");

    if (developerOptions && (otaEsp32AreFirmwareWritesSupported()))
        systemPrintf("E) ESP32: %s\r\n", otaGetRequestNameFromSubsystem(OTA_SUBSYSTEM_ESP32));

    if (developerOptions)
    {
        systemPrintf("F) Force updates to all subsystems\r\n");
        if (platformDevices & OTA_DEVICE_GNSS)
            systemPrintf("G) GNSS: %s\r\n", otaGetRequestNameFromSubsystem(OTA_SUBSYSTEM_GNSS));
    }

    if (settings.enableAutoFirmwareUpdate)
        systemPrintf("i) Automatic firmware check minutes: %d\r\n", settings.autoFirmwareCheckMinutes);
    if (developerOptions && (platformDevices & OTA_DEVICE_IMU))
        systemPrintf("I) IMU: %s\r\n", otaGetRequestNameFromSubsystem(OTA_SUBSYSTEM_IMU));

    if (developerOptions && (platformDevices & OTA_DEVICE_LORA))
        systemPrintf("L) LoRa: %s\r\n", otaGetRequestNameFromSubsystem(OTA_SUBSYSTEM_LORA));

    systemPrintf("P) Update to latest product specific firmware\r\n");
    systemPrintf("q) Cancel check and update requests\r\n");

    if (developerOptions)
        systemPrintf("S) Change Firmware CSV URL: %s\r\n", settings.csvUrl);

    if (developerOptions && networkHasInternet())
        systemPrintln("T) Display file length and CRC32 for a file");

    // Allow user to initiate a firmware update without checking for new firmware first
    // If all systems are up to date, the process will exit
    if (targetCount == 0)
        systemPrintf("u) Run system update: %s\r\n", otaRequestFirmwareUpdate ? "Requested" : "Not Requested");
    else
        systemPrintf("u) Run %d system update%s: %s\r\n", targetCount,
                     (targetCount == 1) ? "" : "s",
                     otaRequestFirmwareUpdate ? "Requested" : "Not Requested");

    if (developerOptions && settings.debugFirmwareUpdate)
            systemPrintf("V) Verbose firmware debugging: %s\r\n", otaDebugVerbose ? "Enabled" : "Disabled");
}

//----------------------------------------
// Locate the NVM setting holding the developer selected request type
//----------------------------------------
uint8_t * otaGetRequestTypeSetting(uint8_t subsystem)
{
    switch (subsystem)
    {
    case OTA_SUBSYSTEM_ESP32:
        return &settings.otaRequestEsp32;
    case OTA_SUBSYSTEM_GNSS:
        return &settings.otaRequestGnss;
    case OTA_SUBSYSTEM_LORA:
        return &settings.otaRequestLora;
    case OTA_SUBSYSTEM_IMU:
        return &settings.otaRequestImu;
    }
    return nullptr;
}

//----------------------------------------
// Apply the saved request types to the targets
//----------------------------------------
void otaRequestTypesLoad()
{
    uint8_t * setting;

    for (int subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
    {
        setting = otaGetRequestTypeSetting(subsystemIndex);
        if (setting && (*setting < OTA_REQUEST_MAX))
            otaTarget[subsystemIndex]._requestType = *setting;
    }
}

//----------------------------------------
// Set the next subsystem request type
//----------------------------------------
void otaMenuNextSubsystemRequestType(uint8_t subsystemIndex)
{
    // Set the next value for this subsystem
    OTA_TARGET * target = &otaTarget[subsystemIndex];
    const OTA_SUBSYSTEM_INFO * subsystemInfo = &otaSubsystemInfoTable[subsystemIndex];
    target->_requestType += 1;

    // Skip release candidate if not supported
    if ((target->_requestType == OTA_REQUEST_USE_RC) && !subsystemInfo->_rcSupport)
        target->_requestType += 1;

    // Wrap the value as necessary
    if (target->_requestType >= OTA_REQUEST_MAX)
        target->_requestType = 0;

    // Remember the developer selection across reboots
    uint8_t * setting = otaGetRequestTypeSetting(subsystemIndex);
    if (setting)
        *setting = target->_requestType;

    // An earlier check chose its targets with the previous request type
    otaForgetUpdatesFound();
}

//----------------------------------------
// Process the OTA specific firmware menu input
//----------------------------------------
bool otaMenuProcessInput(OTA_SUBSYSTEM_MASK platformDevices,
                         bool * developerOptionsAddr,
                         byte incoming)
{
    bool developerOptions = *developerOptionsAddr;
    if (incoming == 'a')
        settings.enableAutoFirmwareUpdate ^= 1;

    else if (incoming == 'c')
    {
        for (int subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
            otaTarget[subsystemIndex]._requestType = OTA_REQUEST_PRODUCT_RELEASE;
        otaRequestFirmwareVersionCheck = true;
        otaRequestFirmwareUpdate = false;
    }

    // Check for updates to all subsystems
    else if (developerOptions && (incoming == 'C'))
    {
        for (int subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
            otaTarget[subsystemIndex]._requestType = OTA_REQUEST_LATEST_VERSION;
        otaRequestFirmwareVersionCheck = true;
        otaRequestFirmwareUpdate = false;
    }

    // Enable / disable developer options
    else if (incoming == 'd')
        *developerOptionsAddr ^= 1;

    // Toggle firmware debugging
    else if (developerOptions && (incoming == 'D'))
    {
        settings.debugFirmwareUpdate ^= 1;
        if (settings.debugFirmwareUpdate == false)
            otaDebugVerbose = false;
    }

    // Select ESP32 request type
    else if (developerOptions && (incoming == 'E') && otaEsp32AreFirmwareWritesSupported()) // ESP32 requires second APP partition
        otaMenuNextSubsystemRequestType(OTA_SUBSYSTEM_ESP32);

    // Force updates to all subsystems
    else if (developerOptions && (incoming == 'F'))
    {
        for (int subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
            otaTarget[subsystemIndex]._requestType = OTA_REQUEST_ALWAYS_UPDATE;
        otaRequestFirmwareVersionCheck = false;
        otaRequestFirmwareUpdate = true;
    }

    // Select GNSS request type
    else if (developerOptions && (incoming == 'G') && (platformDevices & OTA_DEVICE_GNSS)) // Check for GNSS on product
        otaMenuNextSubsystemRequestType(OTA_SUBSYSTEM_GNSS);

    else if ((incoming == 'i') && settings.enableAutoFirmwareUpdate)
        getNewSetting("Enter minutes before next firmware check", 1, 999999, &settings.autoFirmwareCheckMinutes);

    // Select IMU request type
    else if (developerOptions && (incoming == 'I') && (platformDevices & OTA_DEVICE_IMU)) // Check for IMU on product
        otaMenuNextSubsystemRequestType(OTA_SUBSYSTEM_IMU);

    // Select LoRa request type
    else if (developerOptions && (incoming == 'L') && (platformDevices & OTA_DEVICE_LORA)) // Check for LoRa on product
        otaMenuNextSubsystemRequestType(OTA_SUBSYSTEM_LORA);

    // Update to latest product firmware
    else if (incoming == 'P')
    {
        for (int subsystemIndex = 0; subsystemIndex < OTA_SUBSYSTEM_MAX; subsystemIndex++)
            otaTarget[subsystemIndex]._requestType = OTA_REQUEST_PRODUCT_RELEASE;
        otaRequestFirmwareVersionCheck = false;
        otaRequestFirmwareUpdate = true;
    }

    // Cancel check and update requests
    else if (incoming == 'q')
    {
        otaRequestFirmwareVersionCheck = false;
        otaRequestFirmwareUpdate = false;
    }

    // Set the CSV URL
    else if ((incoming == 'S') && developerOptions)
    {
        systemPrint("Enter Firmware CSV URL (empty to use default): ");
        memset(settings.csvUrl, 0, sizeof(settings.csvUrl));
        getUserInputString(settings.csvUrl, sizeof(settings.csvUrl) - 1);
        if (strlen(settings.csvUrl) == 0)
            strcpy(settings.csvUrl, OTA_FIRMWARE_CSV_URL);
    }

    else if (developerOptions && networkHasInternet() && (incoming == 'T'))
    {
        uint8_t * buffer;
        const size_t bufferBytes = 16384;
        uint32_t expectedCrc;
        size_t fileBytes;

        // Allocate a buffer
        buffer = (uint8_t *)rtkMalloc(bufferBytes, "CRC buffer");
        if (buffer)
        {
            // Get the URL
            systemPrint("Enter URL: ");
            String urlString = systemGetStringFromUser();
            if (urlString.length())
            {
                if (otaComputeCrc(urlString.c_str(), fileBytes, expectedCrc, buffer, bufferBytes))
                    // Display the summary
                    systemPrintf("%s,%d,0x%08x\r\n", urlString.c_str(), fileBytes, expectedCrc);
            }

            // Free the buffer
            rtkFree(buffer, "CRC buffer");
        }
    }

    else if (incoming == 'u')
        otaRequestFirmwareUpdate ^= 1; // Tell network we need access, and otaUpdate() that we want to update

    // Toggle verbose firmware debugging
    else if (developerOptions && settings.debugFirmwareUpdate && (incoming == 'V'))
        otaDebugVerbose ^= 1;

    // Input not associated with OTA menu items
    else
        return false;
    return true;
}

//----------------------------------------
// Set the next OTA state
//----------------------------------------
void otaSetState(uint8_t newState)
{
    char string1[40];
    char string2[40];
    const char *arrow = nullptr;
    const char *asterisk = nullptr;
    const char *initialState = nullptr;
    const char *endingState = nullptr;

    // Display the state transition
    if (settings.debugFirmwareUpdate)
    {
        arrow = "";
        asterisk = "";
        initialState = "";
        if (newState == otaState)
            asterisk = "*";
        else
        {
            initialState = otaStateNameGet(otaState, string1);
            arrow = " --> ";
        }
    }

    // Set the new state
    otaState = newState;
    if (settings.debugFirmwareUpdate)
    {
        // Display the new firmware update state
        endingState = otaStateNameGet(newState, string2);
        if (!online.rtc)
            systemPrintf("%s%s%s%s\r\n", asterisk, initialState, arrow, endingState);
        else
            // Timestamp the state change
            systemPrintf("%s%s%s%s, %s\r\n", asterisk, initialState, arrow, endingState, getTimeStamp());
    }

    // Validate the firmware update state
    if (newState >= OTA_STATE_MAX)
        reportFatalError("Invalid firmware update state");
}

//----------------------------------------
// Update the subsystem firmware
//----------------------------------------
void otaStateFirmwareUpdate()
{
    bool allUpdatesSucceeded;
    const char * chip;
    OTA_SUBSYSTEM_MASK mask;
    OTA_SUBSYSTEM_MASK productSubsystems;
    const char * subsystem;
    int subsystemIndex;
    bool subsystemSuccess;
    const OTA_SUBSYSTEM_INFO * subsystemInfo;
    const OTA_TARGET * target;
    int updatesPerformed;

    do
    {
        // Allocate the firmware buffer
        otaFirmwareBuffer = (uint8_t *)rtkMalloc(OTA_BUFFER_BYTES, "OTA firmware buffer");
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            systemPrintf("otaFirmwareBuffer: %p, bytes: %d\r\n",
                          otaFirmwareBuffer, OTA_BUFFER_BYTES);
        if (otaFirmwareBuffer == nullptr)
        {
            systemPrintf("ERROR: Failed to allocate the %d byte firmware data buffer\r\n", OTA_BUFFER_BYTES);
            otaUpdateStop(false);
            break;
        }

        online.otaClient = true;

        // Stop tasks that absorb serial data from the GNSS
        tasksStopGnssUart();

        // Display the remaining tasks
        if (settings.debugFirmwareUpdate && otaDebugVerbose)
            rtkTaskList(&Serial);

        allUpdatesSucceeded = true;
        updatesPerformed = 0;
        productSubsystems = otaGetProductSubsystemSupport();
        for (subsystemIndex = OTA_SUBSYSTEM_MAX - 1; subsystemIndex >= 0; subsystemIndex--)
        {
            // Get the target and subsystemInfo
            target = &otaTarget[subsystemIndex];
            subsystemInfo = otaGetSubsystemInfo(subsystemIndex);
            if (subsystemInfo == nullptr)
                continue;
            subsystem = otaSubsystem[subsystemInfo->_subsystem];
            chip = otaGetChipNameFromChipId(subsystemInfo->_chip);
            mask = otaGetSubsystemMaskFromSubsystem(subsystemIndex);

            // Determine if the subsystem should be skipped
            if ((productSubsystems & mask) == 0)
            {
                if (settings.debugFirmwareUpdate && otaDebugVerbose)
                {
                    systemPrintf("%s (%s) is not implemented in this product\r\n",
                                 subsystem, chip);

                    // Display the subsystemInfo table
                    for (int index = 0; index < otaSubsystemInfoTableEntries; index++)
                    {
                        subsystemInfo = &otaSubsystemInfoTable[index];
                        systemPrintf("%s (%s): variant: %d, directory: %s, present: %d\r\n",
                                     chip,
                                     subsystem,
                                     productVariant,
                                     subsystemInfo->_directory,
                                     subsystemInfo->_present ? *subsystemInfo->_present : 1);
                    }
                }
                continue;
            }

            // Skip this update
            if ((target->_requestType == OTA_REQUEST_SKIP_UPDATE)
                || (target->_url == nullptr))
            {
                systemPrintf("%s (%s): nothing to update (%s)\r\n", subsystem, chip,
                             (target->_requestType == OTA_REQUEST_SKIP_UPDATE) ? "skip requested" : "no URL");
                continue;
            }

            // Verify that at firmware update is supported for this subsystem
            if ((subsystemInfo->_firmwareUpdate == nullptr)
                && (subsystemInfo->_streamFirmware == nullptr))
            {
                systemPrintf("WARNING: Need to implement firmwareUpdate or streamFirmware support for %s (%s)!\r\n",
                             subsystem, chip);
                otaFirmwareUpdateStatusWebsocket(subsystemIndex, "Not currently available");
                continue;
            }

            // Perform the update for the current target
            updatesPerformed += 1;
            otaLocalSubsystemStart(subsystem);
            uint32_t startMsec = millis();
            if (subsystemInfo->_firmwareUpdate == nullptr)
            {
                if (settings.debugFirmwareUpdate && otaDebugVerbose)
                    systemPrintf("%s (%s) is using _streamFirmware\r\n",
                                 subsystem, chip);
                subsystemSuccess = otaFirmwareUpdate(subsystem,
                                                     chip,
                                                     target->_url,
                                                     target,
                                                     subsystemInfo,
                                                     otaFirmwareBuffer,
                                                     subsystemInfo->_packetBytes,
                                                     0);
            }
            else
            {
                if (settings.debugFirmwareUpdate && otaDebugVerbose)
                    systemPrintf("%s (%s) is calling _firmwareUpdate\r\n",
                                 subsystem, chip);
                subsystemSuccess = subsystemInfo->_firmwareUpdate(subsystem,
                                                                  chip,
                                                                  target->_url,
                                                                  target,
                                                                  subsystemInfo,
                                                                  otaFirmwareBuffer,
                                                                  subsystemInfo->_packetBytes);
            }

            // A GNSS firmware update, even a partial one, can leave the receiver with its factory
            // configuration. The receiver settings were sent before the update, so request a full
            // reconfiguration and save the request before the reboot.
            if (strcmp(subsystem, "GNSS") == 0)
            {
                gnssConfigureDefaults();
                recordSystemSettings();
            }

            // Display the performance
            if (subsystemSuccess)
                otaDisplayPerformance(subsystem,
                                      chip,
                                      startMsec,
                                      millis(),
                                      target->_fileBytes);
            else
            {
                allUpdatesSucceeded = false;
                otaLocalSubsystemFailed(subsystem, "Update failed");
                otaFirmwareUpdateStatusWebsocket(subsystemIndex,
                                                 "Update failed. Please restart the device and try again.");
            }
        }

        // Only reboot when firmware was actually written
        if (updatesPerformed == 0)
        {
            systemPrintln("No firmware was updated, not rebooting");
            otaUpdateStop(false);
            tasksStartGnssUart(); // Stopped above. Without them, no GNSS data reaches the rest of the system
        }
        else if (allUpdatesSucceeded)
            otaSetState(OTA_STATE_REBOOT);
        else
        {
            systemPrintln("Firmware update failed, not rebooting");
            otaUpdateStop(false);
            tasksStartGnssUart(); // Stopped above. Without them, no GNSS data reaches the rest of the system
        }
    } while (0);
}

//----------------------------------------
// Determine which subsystems need updating
//----------------------------------------
void otaStateGetSystemsToUpdate()
{
    const char * cert;
    int fieldCount;
    size_t fileBytes;
    int lineCount;

    do
    {
        if (settings.debugFirmwareUpdate)
            systemPrintln("Creating list of subsystems to update");

        // Get CVS file listing the firmware for this system
        cert = getCertFromUrl(settings.csvUrl);
        if (csvOpenCsvFile(settings.csvUrl,
                           cert,
                           &otaCsvFileData,
                           &fileBytes,
                           &fieldCount,
                           &lineCount,
                           settings.debugFirmwareUpdate,
                           otaDebugVerbose) == false)
        {
            // Failed to get CVS file for some reason
            systemPrintln("Failed to get version number from server.");

            // The network is connected but the server name lookup failed: no internet
            // beyond the access point. Otherwise the server itself did not answer.
            if (networkDnsLookupFailed)
                otaReportFailure("NO_INTERNET", "No Internet");
            else
                otaReportFailure("NO_SERVER", "No Server");
            break;
        }

        // Reduce this list based upon the requested updates, version
        // number checks and the order of entries found in the CSV file
        // to a list of URLs
        otaUpdatesFound = otaGetRequiredUpdates((const char *)otaCsvFileData,
                                                fileBytes,
                                                fieldCount,
                                                lineCount,
                                                settings.debugFirmwareUpdate,
                                                otaDebugVerbose);

        // Display the targets
        otaDisplayTargets();

        // Done if no updates found
        if (otaUpdatesFound == 0)
        {
            // Nothing to update
            if (settings.debugFirmwareUpdate)
                systemPrintf("All subsystems up to date\r\n");

            // Notify web config
            webServerSendString("newSubsystemFirmware,CURRENT,"); // Report systems are up to date
            commandSendStringResponse((char *)"SPGET", (char *)"newSubsystemFirmware", (char *)"CURRENT");

            otaReportVersionCheck();

            otaRequestFirmwareVersionCheck = false;
            otaUpdateStop(true);
            break;
        }

        // Check for done
        if (otaRequestFirmwareVersionCheck)
        {
            char otaSystemsToUpdate[OTA_SUBSYSTEM_MAX + 1];
            char otaVersionSummary[320];

            otaBuildUpdateSummary(otaSystemsToUpdate, sizeof(otaSystemsToUpdate),
                                  otaVersionSummary, sizeof(otaVersionSummary));

            // Notify web config
            char systemsToUpdate[384];
            snprintf(systemsToUpdate, sizeof(systemsToUpdate), "newSubsystemFirmware,%s|%s,",
                     otaSystemsToUpdate, otaVersionSummary);
            webServerSendString(systemsToUpdate); // Report systems that have new firmware available
            commandSendStringResponse((char *)"SPGET", (char *)"newSubsystemFirmware", otaSystemsToUpdate);

            otaReportVersionCheck();

            otaRequestFirmwareVersionCheck = false;
            otaUpdateStop(true);
            break;
        }

        otaReportInstalling();
        otaSetState(OTA_STATE_UPDATE_FIRMWARE);
    } while (0);

    // The targets hold their own copy of the URL, file size and CRC, so the
    // CSV file data is never needed again
    csvCleanup(&otaCsvFileData);
}

//----------------------------------------
// Get the OTA state name
//----------------------------------------
const char *otaStateNameGet(uint8_t state, char *string)
{
    if (state < OTA_STATE_MAX)
        return otaStateNames[state];
    sprintf(string, "Unknown state (%d)", state);
    return string;
}

//----------------------------------------
// Report why a firmware check or update could not run, then stop
// Inputs:
//   webCode: Status code for the Web Config page, ex: NO_INTERNET
//   verbose: Error text for the CLI response, ex: No Internet
//----------------------------------------
void otaReportFailure(const char *webCode, const char *verbose)
{
    char temp[64];

    systemPrintf("Firmware check failed: %s\r\n", verbose);

    // Report the failure to the Web Config page
    snprintf(temp, sizeof(temp), "newSubsystemFirmware,%s,", webCode);
    webServerSendString(temp);

    // Report failure to the CLI, over USB as well as Bluetooth: the successful replies go to both
    if (otaRequestFirmwareVersionCheck)
        commandSendFirmwareCheckError(verbose);
    else if (otaRequestFirmwareUpdate)
        commandSendExecuteErrorResponse("SPEXE", "UPDATEFIRMWARE", verbose);
    otaUpdateStop(false);
}

//----------------------------------------
// Wait for network
//----------------------------------------
void otaStateWaitForNetwork(bool connected)
{
    // Determine if the OTA request has been canceled while waiting
    if (otaRequestFirmwareVersionCheck == false && otaRequestFirmwareUpdate == false)
        otaUpdateStop(false);

    // Wait until the network is connected to the media
    else if (connected)
    {
        if (settings.debugFirmwareUpdate)
            systemPrintln("Firmware update connected to network");

        // Get the latest firmware version
        networkUserAdd(NETCONSUMER_OTA_CLIENT, __FILE__, __LINE__);
        if (otaRequestFirmwareVersionCheck || (otaUpdatesFound == 0))
            otaSetState(OTA_STATE_GET_SYSTEMS_TO_UPDATE);
        else
        {
            // Install the updates the earlier check found
            otaReportInstalling();
            otaSetState(OTA_STATE_UPDATE_FIRMWARE);
        }
    }

    // A WiFi scan since the request did not find any entered network: report it now rather than
    // waiting out the connect timeout
    else if ((wifiStationFailureCount != otaWifiFailureCountAtRequest)
             && (wifiStationLastFailure == WIFI_STA_FAILURE_NOT_FOUND))
        otaReportFailure("WIFI_NOT_FOUND", "WiFi Not Found");

    else if ((millis() - otaConnectTimer) > settings.wifiConnectTimeoutMs)
    {
        systemPrintf("Firmware update failed to connect to the network within %d mS, increase wifiConnectTimeoutMs\r\n",
                     settings.wifiConnectTimeoutMs);

        // If we are connected to the Web Config or BLE CLI, then we assume the user
        // is requesting the firmware update via those interfaces, thus we attempt an update
        // only once, stopping the state machine on failure
        if (wifiNetworkCount() == 0)
            otaReportFailure("NO_WIFI", "No WiFi");
        else if ((wifiStationFailureCount != otaWifiFailureCountAtRequest)
                 && (wifiStationLastFailure == WIFI_STA_FAILURE_CONNECT))
            otaReportFailure("WIFI_CONNECT_FAILED", "WiFi Connect Failed");
        else
            otaReportFailure("NO_INTERNET", "No Internet");
    }
}

//----------------------------------------
// Initiate firmware version checks, scheduled automatic updates, or requested firmware over-the-air updates
//----------------------------------------
void otaUpdate()
{
    bool connected;

    // Check if we need a scheduled check
    connected = networkConsumerIsConnected(NETCONSUMER_OTA_CLIENT);

    // networkConsumerIsConnected returns false once each time the default network
    // interface changes, so go back to waiting rather than failing the update.
    // Local updates (OTA_Local.ino) download over the soft AP, which has no internet.
    if ((!connected)
        && (otaLocalUpdateRunning() == false)
        && ((otaState == OTA_STATE_GET_SYSTEMS_TO_UPDATE)
            || (otaState == OTA_STATE_UPDATE_FIRMWARE)))
    {
        otaConnectTimer = millis();
        otaSetState(OTA_STATE_WAIT_FOR_NETWORK);
    }

    // Check for auto firmware update
    if (settings.enableAutoFirmwareUpdate)
    {
        // Wait until it is time to check for a firmware update
        uint32_t checkIntervalMillis = settings.autoFirmwareCheckMinutes * 60 * 1000;
        if ((millis() - otaLastUpdateCheck) >= checkIntervalMillis)
        {
            otaRequestFirmwareUpdate = true; // Notify the network we are a consumer and need access

            otaLastUpdateCheck = millis();
        }
    }

    // Perform the OTA firmware update
    if (!inMainMenu)
    {
        // Walk the state machine
        switch (otaState)
        {
        default:
            systemPrintf("ERROR: Unknown OTA state (%d)\r\n", otaState);

            // Stop the machine
            otaUpdateStop(false);
            break;

        // Wait for a request from a user, the Web Config, CLI, or from the scheduler
        case OTA_STATE_OFF:
            if (otaRequestFirmwareVersionCheck || otaRequestFirmwareUpdate)
            {
                // Start the network if necessary
                otaWifiFailureCountAtRequest = wifiStationFailureCount;
                networkConsumerAdd(NETCONSUMER_OTA_CLIENT, NETWORK_ANY, __FILE__, __LINE__);
                otaConnectTimer = millis();
                otaSetState(OTA_STATE_WAIT_FOR_NETWORK);
            }
            break;

        // Wait for connection to the network
        case OTA_STATE_WAIT_FOR_NETWORK:
            otaStateWaitForNetwork(connected);
            break;

        // Create list of subsystems that need updating
        case OTA_STATE_GET_SYSTEMS_TO_UPDATE:
            otaStateGetSystemsToUpdate();
            break;

        case OTA_STATE_UPDATE_FIRMWARE:
            // Advances to OTA_STATE_REBOOT only when the updates succeeded
            otaStateFirmwareUpdate();
            break;

        case OTA_STATE_REBOOT:
            // Update finished
            if (apConfigFirmwareUpdateInProcess)
            {
                webServerSendString("firmwareUpdateComplete,1,");
                delay(500); // Allow websocket delivery before rebooting
            }
            otaLocalComplete(); // Give $SPGET,updateStatus polls a chance to see COMPLETE
            otaEsp32Reboot();
            break;
        }
    }

    // Periodically display the state
    if (PERIODIC_DISPLAY(PD_OTA_STATE))
    {
        char line[30];
        const char *state;

        PERIODIC_CLEAR(PD_OTA_STATE);
        state = otaStateNameGet(otaState, line);
        systemPrintf("OTA Firmware Update state: %s\r\n", state);
    }
}

//----------------------------------------
// Stop the automatic OTA firmware update
//----------------------------------------
void otaUpdateStop(bool keepTargets)
{
    if (settings.debugFirmwareUpdate)
        systemPrintln("otaUpdateStop called");

    if (otaState != OTA_STATE_OFF)
    {
        // Let the network know we no longer are using it
        if (settings.debugFirmwareUpdate)
            systemPrintln("Firmware update releasing network request");
        networkConsumerRemove(NETCONSUMER_OTA_CLIENT, NETWORK_ANY, __FILE__, __LINE__);

        // Release the buffers and restore default values
        otaCleanup(keepTargets);

        // Stop the firmware update
        otaRequestFirmwareVersionCheck = false;
        otaRequestFirmwareUpdate = false;
        otaSetState(OTA_STATE_OFF);
        otaLastUpdateCheck = millis();
    }
};

//----------------------------------------
// Verify the OTA update tables
//----------------------------------------
void otaVerifyTables()
{
    // Verify the table lengths
    if (otaChipNameEntries != OTA_CHIP_MAX)
        reportFatalError("Fix otaChipName table to match OTA_CHIP");

    if (otaStateEntries != OTA_STATE_MAX)
        reportFatalError("Fix otaStateNames table to match OtaState");

    if (otaSubsystemEntries != OTA_SUBSYSTEM_MAX)
        reportFatalError("Fix otaSubsystem table to match OTA_SUBSYSTEM");

    // Verify the request type name "table"
    for (uint8_t index= 0; index < OTA_REQUEST_MAX; index++)
        otaGetRequestNameFromRequestType(index);
    if (otaRequestTypeNameEntries != OTA_REQUEST_MAX)
        reportFatalError("Fix otaRequestTypeName table to match OTA_REQUEST_MAX");
}

//----------------------------------------
// Globals
//----------------------------------------

// Determine if this product supports this device
// RTK_ALL, present == nullptr: All products use the ESP32
// RTK_ALL, present != nullptr: Detect subsystem across products, all use same chip
//                              IMU, LoRa
// product, present == nullptr: All postcards use the LG290P GNSS
// product, present != nullptr: Detect subsystem in product
//                              GNSS in Facet FP needs to be detected
//
// OTA product subsystem support table
extern const OTA_SUBSYSTEM_INFO otaSubsystemInfoTable[] =
{
    // Variant      subsystem               chip                present                 getVersion          firmwareUpdate          streamFirmware          packetBytes         rcSupport   directory          server          branch
    {RTK_ALL,       OTA_SUBSYSTEM_ESP32,    OTA_CHIP_ESP32,     nullptr,                otaEsp32GetVersion, nullptr,                otaEsp32StreamFirmware, OTA_BUFFER_BYTES,   true,       "/soc/esp32",      otaGithubRaw,   otaRawBranch},

    // GNSS devices
#ifdef  COMPILE_LG290P
    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_LG290P,    &present.gnss_lg290p,   gnssGetVersion,     nullptr,                lg290pStreamFirmware,   4096,               false,      "/gnss/lg290p",    otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_LG290P
#ifdef  COMPILE_MOSAICX5
//    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_MOSAIC_X5, &present.gnss_mosaicX5, gnssGetVersion,     mosaicFirmwareUpdate,   nullptr,                4096,               false,      "/gnss/mosaic-x5", otaGithubRaw,   otaRawBranch},
    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_MOSAIC_X5, &present.gnss_mosaicX5, gnssGetVersion,     mosaicOtaUpdate,        mosaicStreamFirmware,   OTA_BUFFER_BYTES,   false,      "/gnss/mosaic-x5", otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_MOSAICX5
#ifdef  COMPILE_UM980
    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_UM980,     &present.gnss_um980,    gnssGetVersion,     nullptr,                nullptr,                256,                false,      "/gnss/um980",     otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_UM980
#ifdef  COMPILE_ZED
    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_ZED_F9P,   &present.gnss_zedf9p,   gnssGetVersion,     nullptr,                nullptr,                256,                false,      "/gnss/zed-f9p",   otaGithubRaw,   otaRawBranch},
    {RTK_ALL,       OTA_SUBSYSTEM_GNSS,     OTA_CHIP_ZED_X20P,  &present.gnss_zedx20p,  gnssGetVersion,     x20pFirmwareUpdate,     x20pStreamFirmware,     256,                false,      "/gnss/zed-x20p",  otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_ZED

    // LoRa devices
#ifdef  COMPILE_LORA
    {RTK_ALL,       OTA_SUBSYSTEM_LORA,     OTA_CHIP_LORA,      &present.radio_lora,    loraGetVersion,     nullptr,                stm32StreamFirmware,    256,                false,      "/lora/stm32wl",   otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_LORA

    // IMU devices
#ifdef  COMPILE_IM19_IMU
    {RTK_ALL,       OTA_SUBSYSTEM_IMU,      OTA_CHIP_IM19,      &present.imu_im19,      tiltGetVersion,     im19FirmwareUpdate,     nullptr,                256,                false,      "/imu/im19",       otaGithubRaw,   otaRawBranch},
#endif  // COMPILE_IM19_IMU
};
const int otaSubsystemInfoTableEntries = sizeof(otaSubsystemInfoTable)
                                       / sizeof(otaSubsystemInfoTable[0]);

#endif // COMPILE_FIRMWARE_UPDATE
