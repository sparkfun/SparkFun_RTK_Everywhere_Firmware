/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
NVM.ino

  For any new setting added to the settings struct, we must add it to setting file
  recording and logging, and to the WiFi AP load/read in the following places:

  recordSystemSettingsToFile();
    In this file NVM.ino
    Records all settings to the selected file (LFS or SD) as setting=value\r\n
    Uses standard settingsFile->printf to do the printing / writing

  parseLine();
    In this file NVM.ino
    Splits a line from a settings file (setting=value\r\n) into settingName plus string / double value
    Then updates settings using those
    Called by loadSystemSettingsFromFileSD and loadSystemSettingsFromFileLFS
    Note: there is a _lot_ of commonality between this and updateSettingWithValue. It should be
          possible to update parseLine so it calls updateSettingWithValue to do the actual updating.

  createSettingsString();
    In menuCommands.ino
    Generates a CSV string of all settings and their values - if they are inWebConfig
    Called by webServerStart, onWsEvent, updateSettingWithValue (when setting / resetting a profile),
    Calls the stringRecord methods - also in menuCommands.ino
    Note: there is a _lot_ of commonality between this and recordSystemSettingsToFile. It may be
          possible to share code between the two.

  updateSettingWithValue();
    In menuCommands.ino
    Updates the selected settings using a text value
    Called by Command SET
    Also called by parseIncomingSettings (HTML/JS Config)

  getSettingValue();
    In menuCommands.ino
    Returns the value of the selected setting as text in response to Command GET
    Calls the writeToString methods - also in menuCommands.ino

  printAvailableSettings();
    In menuCommands.ino
    Prints all available settings and their types as CSV in response to Command LIST
    - if they are inCommands

  form.h also needs to be updated to include a space for user input. This is best
  edited in the index.html and main.js files.
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

//----------------------------------------
// Forward routine declarations
//----------------------------------------

bool loadSystemSettingsFromFileLFS(char *fileName,
                                   struct Settings * tempSettings,
                                   const char *findMe = nullptr,
                                   char *found = nullptr,
                                   int len = 0); // Header

bool loadSystemSettingsFromFileSD(char *fileName,
                                  struct Settings * tempSettings,
                                  const char *findMe = nullptr,
                                  char *found = nullptr,
                                  int len = 0); // Header

//----------------------------------------
// Constants
//----------------------------------------

// g(x) = x^32 + x^26 + (x^23 + x^22) + x^16 + x^12 + (x^11 + x^10 + x^8)
//      + (x^5 + x^4) + (x^2 + x^1 + x^0)
// 1 0000 0100 1100 0001 0001 1101 1011 0111
const uint32_t nvmCrc32Polynomial = 0x04c11db7;

const char * nvmSettingsFileHasCrc = "settingsFileHasCrc";

#define NVM_SETTING_NAME_LENGTH     64
#define NVM_LINE_LENGTH             192

//----------------------------------------
// Locals
//----------------------------------------

static uint32_t nvmCrc;
static uint32_t nvmPlainCrc; // CRC of the settings lines before encryption: changes only when a setting changes
static File * nvmSettingsFile; // nullptr: compute nvmPlainCrc only, write nothing
static bool nvmLfsSavedValid; // True when nvmLfsSavedCrc describes the contents of nvmLfsSavedFileName
static uint32_t nvmLfsSavedCrc;
static char nvmLfsSavedFileName[80];
static bool nvmLoadPlainCrc; // True while loading the LittleFS settings file: parseLine() computes nvmPlainCrc
static bool nvmLoadPlainCrcFailed; // A line could not be parsed or decrypted: the next save rewrites the file
static bool nvmOmitSecrets; // True while writing the microSD copy: passwords and keys are left out
static bool nvmPlainTextSecretsLoaded; // Set by parseLine() when a password or key was not encrypted
static const char *nvmScrubFileName = "/scrub.tmp";            // Fills the free LittleFS space
static const char *nvmScrubPendingFileName = "/scrubPending.txt"; // Present until the scrub completes
static const size_t nvmScrubReserveBytes = 256 * 1024; // Kept free for settings saves during the scrub
static TaskHandle_t nvmScrubTaskHandle = nullptr;

//----------------------------------------
// Background task: erase the LittleFS blocks that are not in use, so that old copies of files (ie, settings
// files with passwords in plain text) are gone from the flash. LittleFS erases a block before writing it, so
// writing a file into the free space and then removing it does this. The file never takes the last
// nvmScrubReserveBytes, so settings can still be saved meanwhile. LittleFS allocates blocks in rotation, so a
// second pass reaches the blocks the first pass left in reserve. Takes a few minutes at low priority.
//----------------------------------------
void nvmScrubTask(void *parameter)
{
    const size_t chunkSize = 4096;
    uint32_t startTime = millis();
    size_t totalBytes = 0;
    bool completed = false;

    uint8_t *chunk = (uint8_t *)rtkMalloc(chunkSize, "Scrub buffer");
    if (chunk)
    {
        memset(chunk, 0, chunkSize);
        completed = true;
        for (int pass = 0; pass < 2; pass++)
        {
            size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();
            size_t passBytes = 0;
            File scrubFile = LittleFS.open(nvmScrubFileName, FILE_WRITE);
            if (!scrubFile)
            {
                completed = false;
                break;
            }
            while ((passBytes + chunkSize + nvmScrubReserveBytes) <= freeBytes)
            {
                if (scrubFile.write(chunk, chunkSize) != chunkSize)
                    break;
                passBytes += chunkSize;
                vTaskDelay(pdMS_TO_TICKS(10)); // Leave the flash and CPU to the rest of the system
            }
            scrubFile.close();
            LittleFS.remove(nvmScrubFileName);
            totalBytes += passBytes;
        }
        rtkFree(chunk, "Scrub buffer");
    }

    // Done: don't scrub again at the next power on
    if (completed)
        LittleFS.remove(nvmScrubPendingFileName);
    systemPrintf("Erased %d bytes of unused LittleFS space in %d seconds\r\n", totalBytes,
                 (millis() - startTime) / 1000);

    nvmScrubTaskHandle = nullptr;
    vTaskDelete(nullptr);
}

//----------------------------------------
// Start the background scrub of unused LittleFS space when one is pending (see nvmScrubTask())
//----------------------------------------
void nvmScrubStart()
{
    if ((online.fs == false) || nvmScrubTaskHandle || (LittleFS.exists(nvmScrubPendingFileName) == false))
        return;

    // Remove a scrub file left by a power loss during an earlier scrub
    if (LittleFS.exists(nvmScrubFileName))
        LittleFS.remove(nvmScrubFileName);

    systemPrintln("Erasing unused LittleFS space in the background");
    xTaskCreate(nvmScrubTask, "Scrub", 4096, nullptr, tskIDLE_PRIORITY + 1, &nvmScrubTaskHandle);
}

//----------------------------------------
// Request a scrub of unused LittleFS space, now and after a power loss until it completes
//----------------------------------------
void nvmScrubRequest()
{
    if (online.fs == false)
        return;
    File pending = LittleFS.open(nvmScrubPendingFileName, FILE_WRITE);
    if (pending)
    {
        pending.println("Erase unused LittleFS space");
        pending.close();
    }
    nvmScrubStart();
}

//----------------------------------------
// Macros
//----------------------------------------

#define SETTINGS_FILE_PRINTF_3(format, name, value)             \
    snprintf(line, sizeof(line), format, name, value);          \
    nvmRecordStringToFile(line)

#define SETTINGS_FILE_PRINTF_4(format, name, index, value)      \
    snprintf(line, sizeof(line), format, name, index, value);   \
    nvmRecordStringToFile(line)

//----------------------------------------
// We use the LittleFS library to store user profiles in SPIFFs
// Move selected user profile from SPIFFs into settings struct (RAM)
// We originally used EEPROM but it was limited to 4096 bytes. Each settings struct is ~4000 bytes
// so multiple user profiles wouldn't fit. Preferences was limited to a single putBytes of ~3000 bytes.
// So we moved again to SPIFFs. It's being replaced by LittleFS so here we are.
//
// Return true if profile name was updated
//----------------------------------------
bool loadSettingsUsingTempSetting(bool startFromDefault)
{
    bool loadSuccessful;
    bool profileNameUpdate;
    bool settingsAllocated;
    struct Settings * tempSettings;

    // Allocate the tempSettings structure
    settingsAllocated = false;
    tempSettings = (struct Settings *)rtkMalloc(sizeof(*tempSettings), "loadSettings tempSettings");
    if (tempSettings)
    {
        settingsAllocated = true;
        if (settings.debugSettings)
            systemPrintf("Allocated tempSettings: %p\r\n", (void *)tempSettings);

        // Initialize the temporary settings
        if (startFromDefault)
            getDefaultSettings(tempSettings);
        else
            memcpy(tempSettings, &settings, sizeof(settings));
    }
    else
    {
        systemPrintf("ERROR: loadSettings failed to allocate tempSettings, using settings!\r\n");
        reportHeapNow(true);
        tempSettings = &settings;
    }

    // If we have a profile in both LFS and SD, the SD settings will overwrite LFS
    // This will fail if LFS has been erased, a read error occurs or the file is
    // corrupt.
    loadSuccessful = loadSystemSettingsFromFileLFS(settingsFileName, tempSettings);
    if ((loadSuccessful == false) && (settings.debugSettings == false))
    {
        settings.debugSettings = true;
        loadSystemSettingsFromFileLFS(settingsFileName, tempSettings);
        settings.debugSettings = false;
    }
    if (settingsAllocated)
    {
        if (loadSuccessful)
            // Update the settings
            memcpy(&settings, tempSettings, sizeof(settings));

        // Restore the temporary settings upon load failure
        else if (startFromDefault)
            getDefaultSettings(tempSettings);
        else
            memcpy(tempSettings, &settings, sizeof(settings));
    }

    // Temporarily store any variables from LFS that should override SD
    int resetCount = tempSettings->resetCount;
    uint32_t gnssConfigureRequest = tempSettings->gnssConfigureRequest;

    // Load the settings from the SD card
    // This will fail if no SD is present. That's OK.
    // Skip entirely on platforms with no microSD slot so we don't print a misleading failure reason.
    loadSuccessful = false;
    if (present.microSd)
    {
        loadSuccessful = loadSystemSettingsFromFileSD(settingsFileName, tempSettings);
        if ((loadSuccessful == false) && (settings.debugSettings == false))
        {
            settings.debugSettings = true;
            loadSystemSettingsFromFileSD(settingsFileName, tempSettings);
            settings.debugSettings = false;
        }
    }
    if (settingsAllocated)
    {
        // Update the settings with the values read from the SD card
        if (loadSuccessful)
            memcpy(&settings, tempSettings, sizeof(settings));

        // Done with the tempSettings
        if (settings.debugSettings)
            systemPrintf("Freeing tempSettings: %p\r\n", (void *)tempSettings);
        rtkFree(tempSettings, "loadSettings tempSettings");

        // Restore the LFS settings values that should override SD card values
        settings.resetCount = resetCount; // resetCount from LFS should override SD

        // Trust gnssConfigureRequest from LittleFS over SD.
        // LittleFS may have been erased, SD could be stale.
        settings.gnssConfigureRequest = gnssConfigureRequest;
    }

    // Change empty profile name to 'Profile1' etc
    profileNameUpdate = (strlen(settings.profileName) == 0);
    if (profileNameUpdate)
        snprintf(settings.profileName, sizeof(settings.profileName), "Profile%d", profileNumber + 1);
    return profileNameUpdate;
}

//----------------------------------------
// We use the LittleFS library to store user profiles in SPIFFs
// Move selected user profile from SPIFFs into settings struct (RAM)
// We originally used EEPROM but it was limited to 4096 bytes. Each settings struct is ~4000 bytes
// so multiple user profiles wouldn't fit. Preferences was limited to a single putBytes of ~3000 bytes.
// So we moved again to SPIFFs. It's being replaced by LittleFS so here we are.
//----------------------------------------
void loadSettings()
{
    // Load the settings from NVM and SD card
    nvmPlainTextSecretsLoaded = false;
    bool recordSettings = loadSettingsUsingTempSetting(false);

    // Move units off any PointPerfect service that has been retired
    if (pointPerfectRetireService())
        recordSettings = true;

    // A file written by older firmware holds passwords in plain text. Save now so that LittleFS holds them
    // encrypted and the microSD copy no longer holds them at all.
    if (nvmPlainTextSecretsLoaded)
    {
        systemPrintln("Encrypting stored passwords");
        recordSettings = true;
        nvmLfsSettingsRewriteNeeded(); // The settings are unchanged, only how they are stored
    }

    // Record these settings to LittleFS and SD file to be sure they are the same
    if (recordSettings)
        recordSystemSettings();

    // LittleFS never overwrites in place: the plain text copies are still in blocks the file system
    // no longer uses. Erase them in the background. Also resumes a scrub cut short by a power loss.
    if (nvmPlainTextSecretsLoaded)
        nvmScrubRequest();
    else
        nvmScrubStart();

    // Get bitmask of active profiles
    activeProfiles = loadProfileNames();

    systemPrintf("Profile '%s' loaded\r\n", profileNames[profileNumber]);
}

//----------------------------------------
// Set the settingsFileName and coordinate file names used many places
//----------------------------------------
void setSettingsFileName()
{
    snprintf(settingsFileName, sizeof(settingsFileName), "/%s_Settings_%d.txt", platformFilePrefix, profileNumber);
    snprintf(stationCoordinateECEFFileName, sizeof(stationCoordinateECEFFileName), "/StationCoordinates-ECEF_%d.csv",
             profileNumber);
    snprintf(stationCoordinateGeodeticFileName, sizeof(stationCoordinateGeodeticFileName),
             "/StationCoordinates-Geodetic_%d.csv", profileNumber);

    if (settings.debugSettings)
        systemPrintf("Settings file name: %s\r\n", settingsFileName);
}

//----------------------------------------
// Display the difference
//----------------------------------------
void nvmDisplayDifference(const uint8_t * u8_1,
                          const char * name1,
                          const uint8_t * u8_2,
                          const char * name2,
                          size_t diffStart,
                          size_t diffEnd,
                          const uint16_t * const sorted)
{
    if (sorted)
    {
        const uint8_t * u8_3 = (uint8_t *)&settings;

        // Attempt to locate the parameter name at the difference start
        const char * nameStart = "settings";
        for (int y = 0; y < numRtkSettingsEntries; y++)
        {
            const uint8_t * u8_4 = (uint8_t *)(rtkSettingsEntries[sorted[y]].var);
            ssize_t settingsOffset = u8_4 - u8_3;
            if ((settingsOffset >= 0) && (settingsOffset < sizeof(struct Settings)))
            {
                if (settingsOffset <= diffStart)
                    nameStart = rtkSettingsEntries[sorted[y]].name;
                else
                    break;
            }
        }

        // Attempt to locate the parameter name at the difference end
        const char * nameEnd = "sizeof(settings)";
        for (int y = numRtkSettingsEntries - 1; y >= 0 ; y--)
        {
            const uint8_t * u8_4 = (uint8_t *)(rtkSettingsEntries[sorted[y]].var);
            ssize_t settingsOffset = u8_4 - u8_3;
            if ((settingsOffset >= 0) && (settingsOffset < sizeof(struct Settings)))
            {
                if (settingsOffset >= diffEnd)
                    nameEnd = rtkSettingsEntries[sorted[y]].name;
                else
                    break;
            }
        }

        // Display the variable range
        systemPrintf("%s <= difference < %s\r\n", nameStart, nameEnd);
    }

    // Display the differences
    systemPrintf("%s:\r\n", name1);
    dumpBuffer(diffStart, &u8_1[diffStart], diffEnd - diffStart);
    systemPrintf("%s:\r\n", name2);
    dumpBuffer(diffStart, &u8_2[diffStart], diffEnd - diffStart);
}

//----------------------------------------
// Compare two sets of settings
//----------------------------------------
bool nvmCompareSettings(struct Settings * settings1, const char * name1,
                        struct Settings * settings2, const char * name2)
{
    bool difference;
    bool differenceFound;
    size_t diffStart;
    static uint16_t * sorted = nullptr;
    const uint8_t * u8_1;
    const uint8_t * u8_2;

    // Do a fast check for differences
    if (memcmp(settings1, settings2, sizeof(struct Settings)) == 0)
        return false;

    // Differences were found
    u8_1 = (const uint8_t *)settings1;
    u8_2 = (const uint8_t *)settings2;

    // Allocate the sort array
    if (sorted == nullptr)
    {
        sorted = (uint16_t *)rtkMalloc(numRtkSettingsEntries * sizeof(*sorted),
                                       "Command sort buffer");
        if (sorted != nullptr)
        {
            // Initialize the index values
            for (int x = 0; x < numRtkSettingsEntries; x++)
                sorted[x] = x;

            // Perform a bubble sort on the setting address
            for (int x = 0; x < numRtkSettingsEntries - 1; x++)
                for (int y = x + 1; y < numRtkSettingsEntries; y++)
                    if (rtkSettingsEntries[sorted[y]].var < rtkSettingsEntries[sorted[x]].var)
                    {
                        // Swap the two entries
                        uint16_t temp = sorted[x];
                        sorted[x] = sorted[y];
                        sorted[y] = temp;
                    }
        }
    }

    // Walk the settings to determine the difference locations
    differenceFound = false;
    difference = false;
    for (size_t x = 0; x < sizeof(settings); x++)
    {
        if (difference)
        {
            if (u8_1[x] == u8_2[x])
            {
                difference = false;
                nvmDisplayDifference(u8_1, name1,
                                     u8_2, name2,
                                     diffStart, x, sorted);
            }
        }
        else if (u8_1[x] != u8_2[x])
        {
            if (differenceFound == false)
            {
                differenceFound = true;
                systemPrintf("Differences:\r\n");
            }
            diffStart = x;
            difference = true;
        }
    }

    // Display the final differences
    if (difference)
        nvmDisplayDifference(u8_1, name1,
                             u8_2, name2,
                             diffStart, sizeof(settings), sorted);

    // Done with the sorted array
//    if (sorted)
//    {
//        rtkFree(sorted, "Command sort buffer");
//        sorted = nullptr;
//    }
    return true;
}

//----------------------------------------
// Load only LFS settings without recording
// Used at very first boot to test for resetCounter
//----------------------------------------
void loadSettingsPartial()
{
    bool loadSuccessful;
    bool settingsAllocated;
    struct Settings * tempSettings;

    // Allocate the tempSettings structure
    settingsAllocated = false;
    loadSuccessful = false;
    tempSettings = (struct Settings *)rtkMalloc(sizeof(*tempSettings), "loadSettings tempSettings");
    if (tempSettings)
    {
        settingsAllocated = true;
        if (settings.debugSettings)
            systemPrintf("Allocated tempSettings: %p\r\n", (void *)tempSettings);

        // Initialize the temporary settings
        memcpy(tempSettings, &settings, sizeof(settings));
    }
    else
    {
        systemPrintf("ERROR: loadSettings failed to allocate tempSettings, using settings!\r\n");
        reportHeapNow(true);
        tempSettings = &settings;
    }

    // First, look up the last used profile number
    loadProfileNumber();

    // Set the settingsFileName used in many places
    setSettingsFileName();

    // If we have a profile in both LFS and SD, the SD settings will overwrite LFS
    // This will fail if LFS has been erased, a read error occurs or the file is
    // corrupt.
    loadSuccessful = loadSystemSettingsFromFileLFS(settingsFileName, tempSettings);
    if ((loadSuccessful == false) && (settings.debugSettings == false))
    {
        settings.debugSettings = true;
        loadSystemSettingsFromFileLFS(settingsFileName, tempSettings);
        settings.debugSettings = false;
    }
    if (settingsAllocated)
    {
        // Update the settings with the values read from NVM
        if (loadSuccessful)
            memcpy(&settings, tempSettings, sizeof(settings));

        // Done with the tempSettings
        if (settings.debugSettings)
            systemPrintf("Freeing tempSettings: %p\r\n", (void *)tempSettings);
        rtkFree(tempSettings, "loadSettings tempSettings");
    }
}

//----------------------------------------
// Record settings to files in both the Little File System and SD card
//----------------------------------------
bool recordSystemSettings()
{
    bool status;

    settings.sizeOfSettings = sizeof(settings); // Update to current setting size

    status = recordSystemSettingsToFileSD(settingsFileName);  // Record to SD if available
    status &= recordSystemSettingsToFileLFS(settingsFileName); // Record to LFS if available
    return status;
}

//----------------------------------------
// Export the current settings to a config file on SD
// We share the recording with LittleFS so this is all the semaphore and SD specific handling
//----------------------------------------
bool recordSystemSettingsToFileSD(char *fileName)
{
    bool gotSemaphore = false;
    bool status = true;
    bool wasSdCardOnline;

    // Try to gain access the SD card
    wasSdCardOnline = online.microSD;
    if (online.microSD != true)
        beginSD();

    while (online.microSD == true)
    {
        // Attempt to write to file system. This avoids collisions with file writing from other functions like
        // updateLogs()
        status = false;
        if (xSemaphoreTake(sdCardSemaphore, fatSemaphore_longWait_ms) == pdPASS)
        {
            markSemaphore(FUNCTION_RECORDSETTINGS);

            gotSemaphore = true;

            // Write a temporary file, then swap it in for the settings file. A power loss during the write
            // leaves the old settings file untouched. O_TRUNC: a temporary file left over is overwritten, never
            // appended to.
            char tempFileName[80];
            nvmTempFileName(fileName, tempFileName, sizeof(tempFileName));
            SdFile settingsFile; // FAT32
            if (settingsFile.open(tempFileName, O_CREAT | O_TRUNC | O_WRITE) == false)
            {
                systemPrintf("Failed to create SD:%s\r\n", tempFileName);
                break; // /while (online.microSD == true)
            }

            sdUpdateFileCreateTimestamp(&settingsFile); // Update the file to create time & date

            // Record all the settings via strings to file. Passwords and keys stay off the microSD card.
            recordSystemSettingsToFile((File *)&settingsFile, true);

            // Write the CRC to the file
            if (settings.debugSettings)
                systemPrintf("Writing CRC 0x%08x to file SD:%s\r\n", nvmCrc, fileName);
            status = (settingsFile.write((uint8_t *)&nvmCrc, sizeof(nvmCrc)) == sizeof(nvmCrc));
            if (status)
            {
                if (settings.debugSettings)
                    systemPrintf("Successfully wrote CRC 0x%08x to file SD:%s\r\n", nvmCrc, fileName);

                // Update the access timestamp
                sdUpdateFileAccessTimestamp(&settingsFile); // Update the file access time & date
                if (settings.debugSettings)
                    systemPrintf("Updated file access timestampon file SD:%s\r\n", fileName);
            }
            else
                systemPrintf("ERROR: Failed to write CRC to file SD:%s\r\n", fileName);

            // Close the file, then replace the settings file with it. FAT can't rename over an existing file, so
            // the old file is removed first; loadSystemSettingsFromFileSD() recovers the temporary file if
            // power is lost between the two.
            if (settingsFile.close() == false)
                status = false;
            if (status)
            {
                if (sd->exists(fileName) && (sd->remove(fileName) == false))
                {
                    // A file damaged by a power loss may not be removable. Renaming changes only its directory
                    // entry, so move it out of the way instead.
                    char damagedFileName[80];
                    snprintf(damagedFileName, sizeof(damagedFileName), "%s.bad", fileName);
                    sd->remove(damagedFileName);
                    if (sd->rename(fileName, damagedFileName))
                        systemPrintf("Unable to remove SD:%s, renamed it to %s\r\n", fileName, damagedFileName);
                    else
                        status = false;
                }
                if (status)
                    status = sd->rename(tempFileName, fileName);
                if (status == false)
                    systemPrintf("ERROR: Failed to replace SD:%s\r\n", fileName);
            }
            else
                sd->remove(tempFileName); // Keep the previous settings
            if (status && settings.debugSettings)
                systemPrintf("Settings recorded to SD:%s\r\n", fileName);
        }
        else
        {
            char semaphoreHolder[50];
            getSemaphoreFunction(semaphoreHolder);

            // This is an error because the current settings no longer match the settings
            // on the microSD card, and will not be restored to the expected settings!
            systemPrintf("sdCardSemaphore failed to yield, held by %s, NVM.ino line %d\r\n", semaphoreHolder, __LINE__);
        }
        break; // /while (online.microSD == true)
    } // /while (online.microSD == true)

    // Release access the SD card
    if (online.microSD && (!wasSdCardOnline))
        endSD(gotSemaphore, true);
    else if (gotSemaphore)
        xSemaphoreGive(sdCardSemaphore);
    return status;
}

//----------------------------------------
// Export the current settings to a config file on SD
// We share the recording with LittleFS so this is all the semaphore and SD specific handling
//----------------------------------------
bool recordSystemSettingsToFileLFS(char *fileName)
{
    bool status = false;

    if (online.fs == true)
    {
        // Skip the write when the file already holds these settings. Every write is a chance for a power loss
        // to land in the middle of it, and settings are saved often (each menu exit, for example).
        if (nvmLfsSavedValid && (strcmp(fileName, nvmLfsSavedFileName) == 0) && LittleFS.exists(fileName))
        {
            recordSystemSettingsToFile(nullptr, false); // Compute nvmPlainCrc only
            if (nvmPlainCrc == nvmLfsSavedCrc)
            {
                if (settings.debugSettings)
                    systemPrintf("Settings unchanged, not rewriting LFS:%s\r\n", fileName);
                return true;
            }
        }
        nvmLfsSavedValid = false;

        // Write a temporary file, then rename it over the settings file, so that a reset or power loss during
        // the save leaves either the old settings or the new ones, never a missing or partial file
        char tempFileName[sizeof(nvmLfsSavedFileName)];
        nvmTempFileName(fileName, tempFileName, sizeof(tempFileName));
        File settingsFile = LittleFS.open(tempFileName, FILE_WRITE);
        if (!settingsFile)
        {
            systemPrintf("Failed to create LFS:%s\r\n", tempFileName);
        }
        else
        {
            // Record all the settings via strings to file. Passwords and keys are encrypted.
            recordSystemSettingsToFile(&settingsFile, false);

            // Write the CRC to the file
            if (settings.debugSettings)
                systemPrintf("Writing CRC 0x%08x to file LFS:%s\r\n", nvmCrc, fileName);
            status = (settingsFile.write((uint8_t *)&nvmCrc, sizeof(nvmCrc)) == sizeof(nvmCrc));
            if (status == false)
                systemPrintf("ERROR: Failed to write CRC to file LFS:%s\r\n", fileName);

            // Close the file, then replace the settings file with it
            settingsFile.close();
            if (status)
                status = nvmLfsReplaceFile(tempFileName, fileName);
            else
                LittleFS.remove(tempFileName); // Keep the previous settings

            if (status)
            {
                nvmLfsSavedCrc = nvmPlainCrc;
                snprintf(nvmLfsSavedFileName, sizeof(nvmLfsSavedFileName), "%s", fileName);
                nvmLfsSavedValid = true;
                if (settings.debugSettings)
                    systemPrintf("Settings recorded to LFS:%s\r\n", fileName);
            }
        }
    }
    return status;
}

//----------------------------------------
// Name of the temporary file used to replace a settings or key file (LittleFS or microSD)
//----------------------------------------
void nvmTempFileName(const char *fileName, char *tempFileName, size_t tempFileNameSize)
{
    snprintf(tempFileName, tempFileNameSize, "%s.tmp", fileName);
}

//----------------------------------------
// Replace a LittleFS file with a completely written and closed temporary file. LittleFS renames atomically:
// after a power loss the file holds either its old contents or its new ones.
// Returns true when fileName now holds the new contents.
//----------------------------------------
bool nvmLfsReplaceFile(const char *tempFileName, const char *fileName)
{
    if (LittleFS.rename(tempFileName, fileName))
        return true;

    // Should not happen. Fall back to remove then rename, which is not atomic but keeps the new contents.
    systemPrintf("Rename to LFS:%s failed, removing it first\r\n", fileName);
    LittleFS.remove(fileName);
    if (LittleFS.rename(tempFileName, fileName))
        return true;

    systemPrintf("ERROR: Failed to write LFS:%s\r\n", fileName);
    LittleFS.remove(tempFileName);
    return false;
}

//----------------------------------------
// While loading the LittleFS settings file, add a line to nvmPlainCrc as nvmRecordStringToFile() computed it
// when writing the line: name=value\r\n with the value before encryption
//----------------------------------------
void nvmPlainCrcAddLine(const char *settingName, const char *value)
{
    if (nvmLoadPlainCrc == false)
        return;
    nvmPlainCrc = nvmBitBangCrc32(nvmPlainCrc, (uint8_t *)settingName, strlen(settingName));
    nvmPlainCrc = nvmBitBangCrc32(nvmPlainCrc, (uint8_t *)"=", 1);
    nvmPlainCrc = nvmBitBangCrc32(nvmPlainCrc, (uint8_t *)value, strlen(value));
    nvmPlainCrc = nvmBitBangCrc32(nvmPlainCrc, (uint8_t *)"\r\n", 2);
}

//----------------------------------------
// True for the settings file line that says the file ends with a CRC (settingsFileHasCrc=1)
//----------------------------------------
bool nvmLineDeclaresCrc(const char *line)
{
    size_t length = strlen(nvmSettingsFileHasCrc);
    return (strncmp(line, nvmSettingsFileHasCrc, length) == 0) && (line[length] == '=') && (line[length + 1] == '1');
}

//----------------------------------------
// Make the next settings save write the file even when no setting changed (ie, to re-encrypt passwords)
//----------------------------------------
void nvmLfsSettingsRewriteNeeded()
{
    nvmLfsSavedValid = false;
}

//----------------------------------------
// Compute the next byte of CRC32
// x32 + x26 + x23 + x22 + x16 + x12 + x11 + x10 + x8 + x7 + x5 + x4 + x2 + x + 1
// Inputs:
//   crc: Initial or previous CRC value
//   byte: Data byte to use in the CRC calculation
//
// Output:
//   Returns the updated CRC value
//----------------------------------------
uint32_t nvmBitBangCrc32Byte(uint32_t crc, uint8_t byte)
{
    uint32_t bit;
    int bitNumber;

    // XOR byte into the LSB of the CRC
    crc ^= byte;

    // Compute the updated CRC32 value
    for (int bitNumber = 0; bitNumber < 8; bitNumber++)
    {
        bit = crc & 1;
        crc >>= 1;
        if (bit)
            crc ^= nvmCrc32Polynomial;
    }
    return crc;
}

//----------------------------------------
// Compute the CRC32 for a range of data
// Inputs:
//   crc: Initial or previous CRC value
//   data: Address of a buffer containing data for the CRC
//   length: Number of data bytes in the buffer
//
// Output:
//   Returns the updated CRC value
//----------------------------------------
uint32_t nvmBitBangCrc32(uint32_t crc, const uint8_t * data, size_t length)
{
    const uint8_t * end;

    // Compute the CRC for the data buffer
    end = &data[length];
    while (data < end)
        crc = nvmBitBangCrc32Byte(crc, *data++);
    return crc;
}

//----------------------------------------
// Compute the CRC for the line and write the string to the file
// A password or key (name=value\r\n, see commandIsSecretSetting()) is encrypted (Secrets.ino), or left out
// of the microSD copy
void nvmRecordStringToFile(const char * string)
//----------------------------------------
{
    char encryptedLine[NVM_LINE_LENGTH];

    // Track the settings themselves, independent of the random encryption, to detect unchanged settings
    nvmPlainCrc = nvmBitBangCrc32(nvmPlainCrc, (uint8_t *)string, strlen(string));
    if (nvmSettingsFile == nullptr)
        return;

    const char *equals = strchr(string, '=');
    size_t nameLength = equals ? (size_t)(equals - string) : 0;
    if (equals && (nameLength < NVM_SETTING_NAME_LENGTH))
    {
        char settingName[NVM_SETTING_NAME_LENGTH];
        memcpy(settingName, string, nameLength);
        settingName[nameLength] = 0;

        if (commandIsSecretSetting(settingName))
        {
            // Passwords and keys are never written to the microSD card
            if (nvmOmitSecrets)
                return;

            // Get the value without the line ending
            char value[NVM_LINE_LENGTH];
            snprintf(value, sizeof(value), "%s", equals + 1);
            value[strcspn(value, "\r\n")] = 0;

            // An empty value is written as is
            if (value[0])
            {
                char encrypted[NVM_LINE_LENGTH];
                if (secretEncrypt(settingName, value, encrypted, sizeof(encrypted)))
                {
                    snprintf(encryptedLine, sizeof(encryptedLine), "%s=%s\r\n", settingName, encrypted);
                    string = encryptedLine;
                }
                else
                    // Keep the setting rather than lose it
                    systemPrintf("ERROR: Failed to encrypt %s, stored without encryption\r\n", settingName);
                memset(value, 0, sizeof(value));
            }
        }
    }

    nvmCrc = nvmBitBangCrc32(nvmCrc, (uint8_t *)string, strlen(string));
    nvmSettingsFile->printf("%s", string);
    memset(encryptedLine, 0, sizeof(encryptedLine));
}

//----------------------------------------
// Write the settings struct to a clear text file
// The order of variables matches the order found in settings.h
// Inputs:
//   settingsFile: File to write
//   omitSecrets: True to leave passwords and keys out of the file (microSD card), false to write them
//                encrypted (LittleFS)
//----------------------------------------
void recordSystemSettingsToFile(File *settingsFile, bool omitSecrets)
{
    char line[256];
    RTK_Settings_Types type;

    // Initialize the CRCs and save the file pointer (nullptr: compute nvmPlainCrc without writing)
    nvmCrc = 0;
    nvmPlainCrc = 0;
    nvmSettingsFile = settingsFile;
    nvmOmitSecrets = omitSecrets;

    // Write the header (required values) to the file
    SETTINGS_FILE_PRINTF_3("%s=%d\r\n", "sizeOfSettings", settings.sizeOfSettings);
    SETTINGS_FILE_PRINTF_3("%s=%d\r\n", "rtkIdentifier", settings.rtkIdentifier);
    SETTINGS_FILE_PRINTF_3("%s=%d\r\n", nvmSettingsFileHasCrc, true);

    if (settings.debugSettings)
        systemPrintf("numRtkSettingsEntries: %d\r\n", numRtkSettingsEntries);

    for (int i = 0; i < numRtkSettingsEntries; i++)
    {
        // Do not record this setting if it is not supported by the current platform
        // But oh what a tangled web we weave...
        // Thanks to Facet FP, initially we should be saving all possible settings.
        // Later, once we know what Flex GNSS is present, we save only the available
        // settings for that platform. Passing usePossibleSettings in as a parameter
        // would be messy. So, we'll use a global flag which is updated by commandIndexFill
        if (savePossibleSettings)
        {
            if (settingPossibleOnPlatform(i) == false)
                continue;
        }
        else
        {
            if (settingAvailableOnPlatform(i) == false)
                continue;
        }

        // Check for a GNSS receiver specific type
        type = rtkSettingsEntries[i].type;
        if (gnssSettingsToFile(line, sizeof(line), type, i))
            continue;

        // Process the generic types
        switch (type)
        {
        default:
            break;
        case _bool: {
            bool *ptr = (bool *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _int: {
            int *ptr = (int *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _float: {
            float *ptr = (float *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_4("%s=%0.*f\r\n", rtkSettingsEntries[i].name, rtkSettingsEntries[i].qualifier, *ptr);
        }
        break;
        case _double: {
            double *ptr = (double *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_4("%s=%0.*f\r\n", rtkSettingsEntries[i].name, rtkSettingsEntries[i].qualifier, *ptr);
        }
        break;
        case _uint8_t: {
            uint8_t *ptr = (uint8_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _uint16_t: {
            uint16_t *ptr = (uint16_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _uint32_t: {
            uint32_t *ptr = (uint32_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%lu\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _uint64_t: {
            uint64_t *ptr = (uint64_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%llu\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _int8_t: {
            int8_t *ptr = (int8_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case _int16_t: {
            int16_t *ptr = (int16_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, *ptr);
        }
        break;
        case tMuxConn: {
            muxConnectionType_e *ptr = (muxConnectionType_e *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        case tSysState: {
            SystemState *ptr = (SystemState *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        case tPulseEdg: {
            pulseEdgeType_e *ptr = (pulseEdgeType_e *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        case tBtRadio: {
            BluetoothRadioType_e *ptr = (BluetoothRadioType_e *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        case tPerDisp: {
            PeriodicDisplay_t *ptr = (PeriodicDisplay_t *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%llu\r\n", rtkSettingsEntries[i].name, *ptr); // PeriodicDisplay_t is uint64_t
        }
        break;
        case tCoordInp: {
            CoordinateInputType *ptr = (CoordinateInputType *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        case tCharArry: {
            char *ptr = (char *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%s\r\n", rtkSettingsEntries[i].name, ptr);
        }
        break;
        case _IPString: {
            IPAddress *ptr = (IPAddress *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%s\r\n", rtkSettingsEntries[i].name, ptr->toString().c_str());
            // Note: toString separates the four bytes with dots / periods "192.168.1.1"
        }
        break;

        case tCmnCnst:
            break; // Nothing to do here. Let each GNSS add its settings
        case tCmnRtNm:
            break; // Nothing to do here. Let each GNSS add its settings
        case tCnRtRtB:
            break; // Nothing to do here. Let each GNSS add its settings
        case tCnRtRtR:
            break; // Nothing to do here. Let each GNSS add its settings

        case tEspNowPr: {
            // Record ESP-NOW peer MAC addresses
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                snprintf(line, sizeof(line), "%s%d=%02X:%02X:%02X:%02X:%02X:%02X\r\n",
                         rtkSettingsEntries[i].name, x, settings.espnowPeers[x][0], settings.espnowPeers[x][1],
                         settings.espnowPeers[x][2], settings.espnowPeers[x][3], settings.espnowPeers[x][4],
                         settings.espnowPeers[x][5]);
                nvmRecordStringToFile(line);
            }
        }
        break;

        case tWiFiNet: {
            // Record WiFi credential table
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                snprintf(line, sizeof(line), "%s%dSSID=%s\r\n", rtkSettingsEntries[i].name, x,
                         settings.wifiNetworks[x].ssid);
                nvmRecordStringToFile(line);
                snprintf(line, sizeof(line), "%s%dPassword=%s\r\n", rtkSettingsEntries[i].name, x,
                         settings.wifiNetworks[x].password);
                nvmRecordStringToFile(line);
            }
        }
        break;
        case tNSCEn: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%d\r\n", rtkSettingsEntries[i].name, x,
                                     settings.ntripServer_CasterEnabled[x]);
            }
        }
        break;
        case tNSCHost: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%s\r\n", rtkSettingsEntries[i].name, x,
                                     &settings.ntripServer_CasterHost[x][0]);
            }
        }
        break;
        case tNSCPort: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%d\r\n", rtkSettingsEntries[i].name, x, settings.ntripServer_CasterPort[x]);
            }
        }
        break;
        case tNSCUser: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%s\r\n", rtkSettingsEntries[i].name, x,
                                     &settings.ntripServer_CasterUser[x][0]);
            }
        }
        break;
        case tNSCUsrPw: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%s\r\n", rtkSettingsEntries[i].name, x,
                                     &settings.ntripServer_CasterUserPW[x][0]);
            }
        }
        break;
        case tNSMtPt: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%s\r\n", rtkSettingsEntries[i].name, x,
                                     &settings.ntripServer_MountPoint[x][0]);
            }
        }
        break;
        case tNSMtPtPw: {
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                SETTINGS_FILE_PRINTF_4("%s%d=%s\r\n", rtkSettingsEntries[i].name, x,
                                     &settings.ntripServer_MountPointPW[x][0]);
            }
        }
        break;

        case tCorrSPri: {
            // Record corrections priorities
            for (int x = 0; x < rtkSettingsEntries[i].qualifier; x++)
            {
                char tempString[80]; // correctionsPriority_External Radio=99
                snprintf(line, sizeof(line), "%s%s=%0d\r\n", rtkSettingsEntries[i].name, correctionGetName(x),
                         settings.correctionsSourcesPriority[x]);
                nvmRecordStringToFile(line);
            }
        }
        break;
        case tGnssReceiver: {
            gnssReceiverType_e *ptr = (gnssReceiverType_e *)rtkSettingsEntries[i].var;
            SETTINGS_FILE_PRINTF_3("%s=%d\r\n", rtkSettingsEntries[i].name, (int)*ptr);
        }
        break;
        }
    }

    // Below are things not part of settings.h

    char firmwareVersion[30]; // v1.3 December 31 2021
    espFirmwareVersionGet(firmwareVersion, sizeof(firmwareVersion), true);
    SETTINGS_FILE_PRINTF_3("%s=%s\r\n", "espFirmwareVersion", firmwareVersion);

    SETTINGS_FILE_PRINTF_3("%s=%s\r\n", "gnssFirmwareVersion", gnssFirmwareVersion);

    SETTINGS_FILE_PRINTF_3("%s=%s\r\n", "gnssUniqueId", gnssUniqueId);

    //------------------------------------------------------------
    // Add any new settings above this line!
    //------------------------------------------------------------

    // Forget the file pointer
    nvmSettingsFile = nullptr;
}

//----------------------------------------
// Given a fileName, parse the file and load the settings struct
// Returns true if some settings were loaded from a file
// Returns false if a file was not opened/loaded
// Optionally search for findMe. If findMe is found, return the remainder of the line in found.
// Don't update settings when searching.
//----------------------------------------
bool loadSystemSettingsFromFileSD(char *fileName,
                                  struct Settings * tempSettings,
                                  const char *findMe,
                                  char *found,
                                  int len)
{
    if ((findMe != nullptr) && (found != nullptr))
        *found = 0; // If searching, set found to NULL

    bool gotSemaphore = false;
    bool status = false; // Return false - until file is opened
    bool wasSdCardOnline;

    // Try to gain access the SD card
    wasSdCardOnline = online.microSD;
    if (online.microSD != true)
        beginSD();

    if (online.microSD != true)
    {
        if ((findMe == nullptr) && settings.debugSettings)
            systemPrintln("SD card not present");
        return false;
    }

    if ((findMe == nullptr) && settings.debugSettings)
        systemPrintf("Loading system settings from SD:%s\r\n", fileName);

    while (online.microSD == true)
    {
        // Attempt to access file system. This avoids collisions with file writing from other functions like
        // recordSystemSettingsToFile() and gnssSerialReadTask()
        if (xSemaphoreTake(sdCardSemaphore, fatSemaphore_longWait_ms) == pdPASS)
        {
            markSemaphore(FUNCTION_LOADSETTINGS);

            gotSemaphore = true;

            // A power loss between removing the old settings file and renaming the new one leaves only the new
            // one, complete, under its temporary name (see recordSystemSettingsToFileSD())
            char tempFileName[80];
            nvmTempFileName(fileName, tempFileName, sizeof(tempFileName));
            if ((!sd->exists(fileName)) && sd->exists(tempFileName))
            {
                systemPrintf("Recovering SD:%s\r\n", fileName);
                sd->rename(tempFileName, fileName);
            }

            if (!sd->exists(fileName))
            {
                if (settings.debugSettings)
                    systemPrintf("SD:%s not found\r\n", fileName);
                break; // /while (online.microSD == true)
            }

            SdFile settingsFile; // FAT32
            if (settingsFile.open(fileName, O_READ) == false)
            {
                systemPrintf("Failed to open settings SD:%s\r\n", fileName);
                break; // /while (online.microSD == true)
            }

            char line[256];
            int lineNumber = 0;
            status = true; // File is open. Default status to true
            bool fileHasCrc = false;
            bool crcVerified = false;

            nvmCrc = 0;
            while (settingsFile.available())
            {
                // Get the next line from the file, stript the \r leaving just \n
                int n = getSdLine(&settingsFile, line, sizeof(line));

                // Handle the file error
                if (n < 0)
                {
                    systemPrintf("Hard read error at line %d in SD:%s!\r\n", lineNumber, fileName);
                    if (findMe)
                        strncpy(found, "SD Card Read Error!", len);
                    break;
                }

                // Handle non-printable data in file
                else if (n == 0)
                {
                    systemPrintf("Line %d contains non-printable data in SD:%s!\r\n", lineNumber, fileName);
                    if (findMe)
                    {
                        strncpy(found, "SD Card corrupt file!", len);
                        break;
                    }
                }
                else if (line[n - 1] != '\n')
                {
                    if (n == (sizeof(line) - 1))
                        systemPrintf("SD:%s line %d too long\r\n", fileName, lineNumber);
                    else
                        systemPrintf("SD:%s line %d not LF terminated\r\n", fileName, lineNumber);
                    if (lineNumber == 0)
                    {
                        // If we can't read the first line of the settings file, give up
                        systemPrintf("Giving up on SD:%s\r\n", fileName);
                        if (findMe)
                            strncpy(found, "SD Card file line too long!", len);
                        status = false;
                        break; // /while (settingsFile.available())
                    }
                }
                else
                {
                    if (findMe == nullptr)
                    {
                        fileHasCrc |= nvmLineDeclaresCrc(line);

                        // parse each line and load into settings
                        if (parseLine(line, tempSettings) == false)
                        {
                            // Debug the parse failure
                            if (settings.debugSettings == false)
                            {
                                settings.debugSettings = true;
                                parseLine(line, tempSettings);
                                settings.debugSettings = false;
                            }
                            line[strlen(line) - 1] = 0; // Remove \n for printing
                            nvmPrintParseFailure("SD", fileName, lineNumber, line);
                            if (lineNumber == 0)
                            {
                                // If we can't read the first line of the settings file, give up
                                systemPrintf("Giving up on SD:%s\r\n", fileName);
                                status = false;
                                break; // /while (settingsFile.available())
                            }
                        }
                    }
                    else
                    {
                        // Check if line contains findMe. If it does, return the remainder of the line in found.
                        // Don't copy the \n (or \r - but there should not be one)
                        const char *ptr = strstr(line, findMe);
                        if (ptr != nullptr)
                        {
                            ptr += strlen(findMe);
                            for (size_t i = strlen(findMe); i < strlen(line); i++)
                            {
                                if ((line[i] == '\r') || (line[i] == '\n'))
                                {
                                    line[i] = 0;
                                }
                            }
                            strncpy(found, ptr, len);
                            break; // /while (settingsFile.available())
                        }
                    }
                }

                lineNumber++;
                if (lineNumber > 800) // Arbitrary limit. Catch corrupt files.
                {
                    systemPrintf("Max line number exceeded. Giving up reading SD:%s\r\n", fileName);
                    if (findMe)
                    {
                        strncpy(found, "SD Card file too many lines!", len);
                        break;
                    }

                    // A damaged file: don't use any of it
                    status = false;
                    break; // /while (settingsFile.available())
                }

                // Read and verify the CRC if present
                if (tempSettings && tempSettings->settingsFileHasCrc && (settingsFile.available() == sizeof(nvmCrc)))
                {
                    if (settings.debugSettings)
                        Serial.printf("Computed CRC 0x%08x before reading in CRC value from SD:%s\r\n",
                                      nvmCrc, fileName);

                    // Finish computing the CRC
                    if (settings.debugSettings)
                        Serial.printf("Read in CRC 0x");
                    while (settingsFile.available())
                    {
                        uint8_t byte = settingsFile.read();
                        if (settings.debugSettings)
                            Serial.printf("%02x", byte);
                        nvmCrc = nvmBitBangCrc32Byte(nvmCrc, byte);
                    }
                    if (settings.debugSettings)
                        Serial.printf(" value from SD:%s\r\n", fileName);

                    // Check for a bad CRC
                    if (nvmCrc)
                    {
                        // Bad file CRC
                        systemPrintf("ERROR: Failed CRC (0x%08x) check for SD:%s!\r\n",
                                     nvmCrc, fileName);
                        status = false;
                        break; // /while (settingsFile.available())
                    }

                    // Good CRC
                    if (settings.debugSettings)
                        systemPrintf("Correct CRC for SD:%s!\r\n", fileName);
                    crcVerified = true;
                    break;
                }
            }

            // A file that declares a CRC but ends before it was cut short while being written: don't use it
            if ((findMe == nullptr) && status && fileHasCrc && (crcVerified == false))
            {
                systemPrintf("ERROR: SD:%s is incomplete, not using it\r\n", fileName);
                status = false;
            }

            // systemPrintln("Config file read complete");
            settingsFile.close();
        } // End Semaphore check
        else
        {
            // This is an error because if the settings exist on the microSD card that
            // those settings are not overriding the current settings as documented!
            systemPrintf("sdCardSemaphore failed to yield, NVM.ino line %d\r\n", __LINE__);
        }
        break; // /while (online.microSD == true)
    } // End SD online

    // Release access the SD card
    if (online.microSD && (!wasSdCardOnline))
        endSD(gotSemaphore, true);
    else if (gotSemaphore)
        xSemaphoreGive(sdCardSemaphore);

    return status;
}

//----------------------------------------
// Given a fileName, parse the file and load the settings struct
// Returns true if some settings were loaded from a file
// Returns false if a file was not opened/loaded
// Optionally search for findMe. If findMe is found, return the remainder of the line in found.
// Don't update settings when searching.
//----------------------------------------
bool loadSystemSettingsFromFileLFS(char *fileName,
                                   struct Settings * tempSettings,
                                   const char *findMe,
                                   char *found,
                                   int len)
{
    if ((findMe != nullptr) && (found != nullptr))
        *found = 0; // If searching, set found to NULL
    else if (settings.debugSettings)
        systemPrintf("Loading system settings from LFS:%s\r\n", fileName);

    if (!LittleFS.exists(fileName))
    {
        if (settings.debugSettings)
            systemPrintf("LFS:%s not found\r\n", fileName);
        return (false);
    }

    File settingsFile = LittleFS.open(fileName, FILE_READ);
    if (!settingsFile)
    {
        if (settings.debugSettings)
            systemPrintln("Failed to open LFS settings file");
        return (false);
    }

    char line[256];
    int lineNumber = 0;
    bool status = true; // File is open. Default status to true
    bool fileHasCrc = false;
    bool crcVerified = false;

    // Compute the CRC of the settings as they were before encryption (see recordSystemSettingsToFileLFS())
    nvmPlainCrc = 0;
    nvmLoadPlainCrc = (findMe == nullptr) && (tempSettings != nullptr);
    nvmLoadPlainCrcFailed = false;

    nvmCrc = 0;
    while (settingsFile.available())
    {
        // Get the next line from the file and remove the \r
        int n = getLfsLine(&settingsFile, line, sizeof(line));

        // Handle the file error
        if (n < 0)
        {
            nvmLoadPlainCrcFailed = true;
            systemPrintf("Hard read error at line %d in LFS:%s!\r\n", lineNumber, fileName);
            if (findMe)
                strncpy(found, "LFS Read Error!", len);
            break;
        }

        // Handle non-printable data in file
        else if (n == 0)
        {
            systemPrintf("Line %d contains non-printable data in LFS:%s!\r\n", lineNumber, fileName);
            if (findMe)
            {
                strncpy(found, "LFS Bad Character!", len);
                break;
            }
        }
        else if (line[n - 1] != '\n')
        {
            if (n == (sizeof(line) - 1))
                systemPrintf("LFS:%s line %d too long\r\n", fileName, lineNumber);
            else
                systemPrintf("LFS:%s line %d not LF terminated\r\n", fileName, lineNumber);
            if (lineNumber == 0)
            {
                // If we can't read the first line of the settings file, give up
                systemPrintf("Giving up on LFS:%s\r\n", fileName);
                if (findMe)
                    strncpy(found, "LFS Line too long!", len);
                status = false;
                break; // /while (settingsFile.available())
            }
        }
        else
        {
            if (findMe == nullptr)
            {
                fileHasCrc |= nvmLineDeclaresCrc(line);

                // parse each line and load into settings
                if (parseLine(line, tempSettings) == false)
                {
                    // Debug the parse failure
                    nvmLoadPlainCrcFailed = true;
                    nvmLoadPlainCrc = false;
                    if (settings.debugSettings == false)
                    {
                        settings.debugSettings = true;
                        parseLine(line, tempSettings);
                        settings.debugSettings = false;
                    }
                    line[strlen(line) - 1] = 0; // Remove \n for printing
                    nvmPrintParseFailure("LFS", fileName, lineNumber, line);
                    if (lineNumber == 0)
                    {
                        // If we can't read the first line of the settings file, give up
                        systemPrintf("Giving up on LFS:%s\r\n", fileName);
                        status = false;
                        break; // /while (settingsFile.available())
                    }
                }
            }
            else
            {
                // Check if line contains findMe. If it does, return the remainder of the line in found.
                // Don't copy the \n (or \r - but there should not be one)
                const char *ptr = strstr(line, findMe);
                if (ptr != nullptr)
                {
                    ptr += strlen(findMe);
                    for (size_t i = strlen(findMe); i < strlen(line); i++)
                    {
                        if ((line[i] == '\r') || (line[i] == '\n'))
                        {
                            line[i] = 0;
                        }
                    }
                    strncpy(found, ptr, len);
                    break; // /while (settingsFile.available())
                }
            }
        }

        lineNumber++;
        if (lineNumber > 800) // Arbitrary limit. Catch corrupt files.
        {
            systemPrintf("Max line number exceeded. Giving up reading LFS:%s\r\n", fileName);
            if (findMe)
            {
                strncpy(found, "LFS Too Many Lines!", len);
                break;
            }

            // A damaged file: don't use any of it
            status = false;
            break; // /while (settingsFile.available())
        }

        // Read and verify the CRC if present
        if (tempSettings && tempSettings->settingsFileHasCrc && (settingsFile.available() == 4))
        {
            if (settings.debugSettings)
                Serial.printf("Computed CRC 0x%08x before reading in CRC value from LFS:%s\r\n",
                              nvmCrc, fileName);

            // Finish computing the CRC
            if (settings.debugSettings)
                Serial.printf("Read in CRC 0x");
            while (settingsFile.available())
            {
                uint8_t byte = settingsFile.read();
                if (settings.debugSettings)
                    Serial.printf("%02x", byte);
                nvmCrc = nvmBitBangCrc32Byte(nvmCrc, byte);
            }
            if (settings.debugSettings)
                Serial.printf(" value from LFS:%s\r\n", fileName);

            // Check for a bad CRC
            if (nvmCrc)
            {
                // Bad file CRC
                systemPrintf("ERROR: Failed CRC (0x%08x) check for LFS:%s!\r\n",
                             nvmCrc, fileName);
                status = false;
                break; // /while (settingsFile.available())
            }

            // Good CRC
            if (settings.debugSettings)
                systemPrintf("Correct CRC for LFS:%s!\r\n", fileName);
            crcVerified = true;
            break;
        }
    }

    settingsFile.close();

    // A file that declares a CRC but ends before it was cut short while being written: don't use it
    if ((findMe == nullptr) && status && fileHasCrc && (crcVerified == false))
    {
        systemPrintf("ERROR: LFS:%s is incomplete, not using it\r\n", fileName);
        status = false;
    }

    // Remember what the file holds, so that saving the same settings again does not rewrite it. Only for a
    // complete file: one with its CRC verified, every line parsed and every password decrypted.
    if (nvmLoadPlainCrc && status && crcVerified && (nvmLoadPlainCrcFailed == false))
    {
        nvmLfsSavedCrc = nvmPlainCrc;
        snprintf(nvmLfsSavedFileName, sizeof(nvmLfsSavedFileName), "%s", fileName);
        nvmLfsSavedValid = true;
    }
    else if (nvmLoadPlainCrc)
        nvmLfsSavedValid = false;
    nvmLoadPlainCrc = false;
    return (status);
}

//----------------------------------------
// Convert the settings in the LFS file into ASCII and display using the
// serial port
//----------------------------------------
bool printSystemSettingsFromFileLFS(char *fileName)
{
    if (settings.debugSettings)
        systemPrintf("Printing LFS:%s\r\n", fileName);

    if (!LittleFS.exists(fileName))
    {
        if (settings.debugSettings)
            systemPrintf("LFS:%s not found\r\n", fileName);
        return (false);
    }

    File settingsFile = LittleFS.open(fileName, FILE_READ);
    if (!settingsFile)
    {
        systemPrintf("Failed to open LFS:%s\r\n", fileName);
        return (false);
    }

    char line[NVM_LINE_LENGTH];
    int lineNumber = 0;
    bool status = true; // File is open. Default status to true

    systemPrintln();
    systemPrintln("--------------------------------------------------------------------------------");

    while (settingsFile.available())
    {
        // Get the next line from the file and remove the \r
        int n = getLfsLine(&settingsFile, line, sizeof(line));

        // Handle the file error
        if (n < 0)
        {
            systemPrintf("Hard read error at line %d in LFS:%s!\r\n", lineNumber, fileName);
            break;
        }

        // Handle non-printable data in file
        else if (n == 0)
        {
            systemPrintf("Line %d contains non-printable data in LFS:%s!\r\n", lineNumber, fileName);
//            break;
        }
        else if (line[n - 1] != '\n')
        {
            if (n == (sizeof(line) - 1))
                systemPrintf("Settings line %d too long\r\n", lineNumber);
            else
                systemPrintf("Settings line %d not LF terminated\r\n", lineNumber);
            if (lineNumber == 0)
            {
                // If we can't read the first line of the settings file, give up
                systemPrintln("Giving up on LFS settings file");
                status = false;
                break; // /while (settingsFile.available())
            }
        }
        else
        {
            line[strlen(line) - 1] = 0; // Remove \n for printing

            // Don't print passwords or keys. Lines are settingName=value.
            char *equals = strchr(line, '=');
            if (equals)
            {
                *equals = 0;
                if (commandIsSecretSetting(line))
                    systemPrintf("%s=%s\r\n", line, secretMask(equals + 1));
                else
                    systemPrintf("%s=%s\r\n", line, equals + 1);
            }
            else
                systemPrintln(line);
        }

        lineNumber++;
        if (lineNumber > 800) // Arbitrary limit. Catch corrupt files.
        {
            systemPrintf("Max line number exceeded. Giving up reading LFS:%s\r\n", fileName);
            // Should we return true or false? Going with true...
            break;
        }
    }

    systemPrintln("--------------------------------------------------------------------------------");
    systemPrintln();

    settingsFile.close();
    return (status);
}

// Report a settings file line that could not be parsed. Lines are settingName=value; the value of a password or
// key is not printed, and neither is a line without '=', since it could be part of one.
void nvmPrintParseFailure(const char *fileSystem, const char *fileName, int lineNumber, const char *line)
{
    const char *equals = strchr(line, '=');
    if (equals == nullptr)
    {
        systemPrintf("Failed to parse %s:%s line %d: no '=' in the line\r\n", fileSystem, fileName, lineNumber);
        return;
    }

    char settingName[100];
    size_t nameLength = equals - line;
    if (nameLength >= sizeof(settingName))
        nameLength = sizeof(settingName) - 1;
    memcpy(settingName, line, nameLength);
    settingName[nameLength] = 0;

    systemPrintf("Failed to parse %s:%s line %d: %s=%s\r\n", fileSystem, fileName, lineNumber, settingName,
                 commandIsSecretSetting(settingName) ? secretMask(equals + 1) : equals + 1);
}

//----------------------------------------
// Convert a given line from file into a settingName and value
// Sets the setting if the name is known
// The order of variables matches the order found in settings.h
// Both fgets and getLine leave theLine terminated with \n only (\r is removed)
//----------------------------------------
bool parseLine(const char *theLine, struct Settings * tempSettings)
{
    // Make a copy. Manipulate the copy, not the original
    size_t strLen = strnlen(theLine, NVM_LINE_LENGTH + NVM_SETTING_NAME_LENGTH);
    if (strLen == (NVM_LINE_LENGTH + NVM_SETTING_NAME_LENGTH))
    {
        if (settings.debugSettings)
            systemPrintln("parseLine: line too long");
        return false;
    }
    char strCopy[strLen + 1];
    memcpy(strCopy, theLine, strLen + 1); // Copy the NULL
    char *strPtr = strCopy;

    // A health warning about strtok:
    // strtok will convert any delimiters it finds ("=" in our case) into NULL characters.
    // Also, be very careful that you do not use strtok within an strtok while loop.
    // The next call of strtok(NULL, ...) in the outer loop will use the pointer saved from the inner loop!
    // The same is true for tasks!
    // The solution is to use strtok_r - the reentrant version of strtok

    // Set strtok start of line.
    char *preservedPointer;
    strPtr = strtok_r(strPtr, "=", &preservedPointer); // This will blow the = away
    if (!strPtr)
    {
        if (settings.debugSettings)
            systemPrintln("parseLine: = fail");
        return false;
    }

    // Store this setting name
    char settingName[NVM_SETTING_NAME_LENGTH];
    snprintf(settingName, sizeof(settingName), "%s", strPtr);

    double d = 0.0;
    char settingString[NVM_LINE_LENGTH] = "";

    // Move pointer past where the = was
    strPtr = strtok_r(nullptr, "\n", &preservedPointer); // This will blow the \n away
    if (!strPtr)
    {
        // This line does not contain a \n or the settingString is zero length
        // so there is nothing to parse
        // https://github.com/sparkfun/SparkFun_RTK_Firmware/issues/77
        nvmPlainCrcAddLine(settingName, "");
    }
    else
    {
        // if (strcmp(settingName, "ntripServer_CasterHost") == 0) //Debug
        // if (strcmp(settingName, "profileName") == 0) //Debug
        //   systemPrintf("Found problem spot raw: %s\r\n", strPtr);

        // Decrypt a password or key (Secrets.ino). The plain text is always shorter than the encrypted text,
        // so it replaces it in place and the value is then parsed as one written without encryption.
        if (commandIsSecretSetting(settingName) && (secretIsEncrypted(strPtr) == false))
            nvmPlainTextSecretsLoaded = true; // Written by older firmware, or still on the microSD card
        else if (commandIsSecretSetting(settingName))
        {
            char plainText[NVM_LINE_LENGTH];
            if (secretDecrypt(settingName, strPtr, plainText, sizeof(plainText)) == false)
            {
                systemPrintf("ERROR: Unable to decrypt %s. Please enter it again.\r\n", settingName);
                nvmLoadPlainCrcFailed = true;
            }
            strcpy(strPtr, plainText); // Empty if decryption failed
            memset(plainText, 0, sizeof(plainText));
        }
        nvmPlainCrcAddLine(settingName, strPtr);

        // Assume the value is a string such as 8d8a48b. The leading number causes skipSpace to fail.
        // If settingString has a mix of letters and numbers, just convert to string
        snprintf(settingString, sizeof(settingString), "%s", strPtr);

        // Check if string is mixed: 8a011EF, 192.168.1.1, -102.4, t6-h4$, etc.
        bool hasSymbol = false;
        int decimalCount = 0;
        for (int x = 0; x < strlen(settingString); x++)
        {
            if (settingString[x] == '.')
                decimalCount++;
            else if (x == 0 && settingString[x] == '-')
            {
                ; // Do nothing
            }
            else if (isAlpha(settingString[x]))
                hasSymbol = true;
            else if (isDigit(settingString[x]) == false)
                hasSymbol = true;
        }

        // See issue: https://github.com/sparkfun/SparkFun_RTK_Firmware/issues/274
        if (hasSymbol || decimalCount > 1)
        {
            // It's a mix. Skip strtod.

            // if (strcmp(settingName, "ntripServer_CasterHost") == 0) //Debug
            //   systemPrintf("Skipping strtod - settingString: %s\r\n", settingString);
        }
        else
        {
            // Attempt to convert string to double
            char *dblPtr;
            d = strtod(strPtr, &dblPtr);

            if (d == 0.0) // strtod failed, may be string or may be 0 but let it pass
            {
                snprintf(settingString, sizeof(settingString), "%s", strPtr); // Redundant?
            }
            else
            {
                // Check that strtod extracted something and that the following character is NULL
                if ((strPtr == dblPtr) || (*skipSpace(dblPtr) != '\0'))
                {
                    if (settings.debugSettings)
                        systemPrintln("parseLine: strtod fail");
                    return false;
                }
            }
        }
    }

    bool knownSetting = false;

    if (settings.debugSettings)
        systemPrintf("settingName: %s - value: %s - d: %0.9f\r\n", settingName,
                     commandIsSecretSetting(settingName) ? secretMask(settingString) : settingString, d);

    // Exceptions:
    if (strcmp(settingName, "sizeOfSettings") == 0)
    {
        // We may want to cause a factory reset from the settings file rather than the menu
        // If user sets sizeOfSettings to -1 in config file, RTK device will factory reset
        if (d == -1)
        {
            // Erase file system, erase settings file, reset GNSS, display message on OLED
            factoryReset(true); // We already have the SD semaphore
        }

        // Check to see if this setting file is compatible with this version of RTK firmware
        if (d != sizeof(Settings))
        {
            if (settings.debugSettings)
                systemPrintf("Settings size is %d but current firmware expects %d. Attempting to use settings from file\r\n",
                             (int)d, (int)sizeof(Settings));
        }

        knownSetting = true;
    }
    else if (strcmp(settingName, nvmSettingsFileHasCrc) == 0)
    {
        tempSettings->settingsFileHasCrc = (bool)d;
        knownSetting = true;
    }

    // Handle unknown settings
    // Do nothing. Just read it to avoid 'Unknown setting' error
    else
    {
        const char *table[] = {
            "gnssFirmwareVersion", "gnssUniqueId", "neoFirmwareVersion", "espFirmwareVersion", "rtkIdentifier",
            "otaRcFirmwareJsonUrl", "otaFirmwareJsonUrl",
        };
        const int tableEntries = sizeof(table) / sizeof(table[0]);

        knownSetting = commandCheckListForVariable(settingName, table, tableEntries);
    }

    if (knownSetting == false)
    {
        int i;
        char *ptr;
        int qualifier;
        char suffix[51];
        char truncatedName[51];
        RTK_Settings_Types type;
        void *var;

        // Loop through the valid command entries
        i = commandLookupSettingName(false, settingName, truncatedName, sizeof(truncatedName), suffix, sizeof(suffix));

        // Determine if settingName is in the command table
        if (i >= 0)
        {
            size_t settingsOffset;
            qualifier = rtkSettingsEntries[i].qualifier;
            type = rtkSettingsEntries[i].type;
            var = rtkSettingsEntries[i].var;
            if (var && (var >= &settings) && (var < &((uint8_t *)&settings)[sizeof(settings)]))
            {
                settingsOffset = ((uint8_t *)var) - (uint8_t *)&settings;
                var = (uint8_t *)tempSettings + settingsOffset;
            }

            // Handle the GNSS specific types
            knownSetting = gnssNewSettingValue(tempSettings, type, suffix, qualifier, d);
            if (knownSetting == false)
            {
                // Handle the generic types
                switch (type)
                {
                default:
                    break;
                case _bool: {
                    bool *ptr = (bool *)var;
                    *ptr = (bool)d;
                    knownSetting = true;
                }
                break;
                case _int: {
                    int *ptr = (int *)var;
                    *ptr = (int)d;
                    knownSetting = true;
                }
                break;
                case _float: {
                    float *ptr = (float *)var;
                    *ptr = (float)d;
                    knownSetting = true;
                }
                break;
                case _double: {
                    double *ptr = (double *)var;
                    *ptr = d;
                    knownSetting = true;
                }
                break;
                case _uint8_t: {
                    uint8_t *ptr = (uint8_t *)var;
                    *ptr = (uint8_t)d;
                    knownSetting = true;
                }
                break;
                case _uint16_t: {
                    uint16_t *ptr = (uint16_t *)var;
                    *ptr = (uint16_t)d;
                    knownSetting = true;
                }
                break;
                case _uint32_t: {
                    uint32_t *ptr = (uint32_t *)var;
                    *ptr = (uint32_t)d;
                    knownSetting = true;
                }
                break;
                case _uint64_t: {
                    uint64_t *ptr = (uint64_t *)var;
                    *ptr = (uint64_t)d;
                    knownSetting = true;
                }
                break;
                case _int8_t: {
                    int8_t *ptr = (int8_t *)var;
                    *ptr = (int8_t)d;
                    knownSetting = true;
                }
                break;
                case _int16_t: {
                    int16_t *ptr = (int16_t *)var;
                    *ptr = (int16_t)d;
                    knownSetting = true;
                }
                break;
                case tMuxConn: {
                    muxConnectionType_e *ptr = (muxConnectionType_e *)var;
                    *ptr = (muxConnectionType_e)d;
                    knownSetting = true;
                }
                break;
                case tSysState: {
                    SystemState *ptr = (SystemState *)var;
                    *ptr = (SystemState)d;
                    knownSetting = true;
                }
                break;
                case tPulseEdg: {
                    pulseEdgeType_e *ptr = (pulseEdgeType_e *)var;
                    *ptr = (pulseEdgeType_e)d;
                    knownSetting = true;
                }
                break;
                case tBtRadio: {
                    BluetoothRadioType_e *ptr = (BluetoothRadioType_e *)var;
                    *ptr = (BluetoothRadioType_e)d;
                    knownSetting = true;
                }
                break;
                case tPerDisp: {
                    PeriodicDisplay_t *ptr = (PeriodicDisplay_t *)var;
                    *ptr = (PeriodicDisplay_t)d;
                    knownSetting = true;
                }
                break;
                case tCoordInp: {
                    CoordinateInputType *ptr = (CoordinateInputType *)var;
                    *ptr = (CoordinateInputType)d;
                    knownSetting = true;
                }
                break;
                case tCharArry: {
                    char *ptr = (char *)var;
                    strncpy(ptr, settingString, qualifier);
                    // strncpy pads with zeros. No need to add them here for ntpReferenceId
                    knownSetting = true;
                }
                break;
                case _IPString: {
                    String tempString = String(settingString);
                    IPAddress *ptr = (IPAddress *)var;
                    ptr->fromString(tempString);
                    knownSetting = true;
                }
                break;
                case tEspNowPr: {
                    int suffixNum;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &suffixNum))
                    {
                        int mac[6];
                        if (sscanf(settingString, "%X:%X:%X:%X:%X:%X", &mac[0], &mac[1], &mac[2], &mac[3], &mac[4],
                                   &mac[5]) == 6)
                        {
                            for (int i = 0; i < 6; i++)
                                tempSettings->espnowPeers[suffixNum][i] = mac[i];
                            knownSetting = true;
                        }
                    }
                }
                break;
                case tWiFiNet: {
                    int network;

                    if (strstr(suffix, "SSID") != nullptr)
                    {
                        if (commandSuffixIndex(suffix, "%dSSID", qualifier, &network))
                        {
                            strncpy(tempSettings->wifiNetworks[network].ssid, settingString,
                                    sizeof(tempSettings->wifiNetworks[0].ssid));
                            knownSetting = true;
                        }
                    }
                    else if (strstr(suffix, "Password") != nullptr)
                    {
                        if (commandSuffixIndex(suffix, "%dPassword", qualifier, &network))
                        {
                            strncpy(tempSettings->wifiNetworks[network].password, settingString,
                                    sizeof(tempSettings->wifiNetworks[0].password));
                            knownSetting = true;
                        }
                    }
                }
                break;
                case tNSCEn: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        tempSettings->ntripServer_CasterEnabled[server] = d;
                        knownSetting = true;
                    }
                }
                break;
                case tNSCHost: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        strncpy(&tempSettings->ntripServer_CasterHost[server][0], settingString,
                                sizeof(tempSettings->ntripServer_CasterHost[server]));
                        knownSetting = true;
                    }
                }
                break;
                case tNSCPort: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        tempSettings->ntripServer_CasterPort[server] = d;
                        knownSetting = true;
                    }
                }
                break;
                case tNSCUser: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        strncpy(&tempSettings->ntripServer_CasterUser[server][0], settingString,
                                sizeof(tempSettings->ntripServer_CasterUser[server]));
                        knownSetting = true;
                    }
                }
                break;
                case tNSCUsrPw: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        strncpy(&tempSettings->ntripServer_CasterUserPW[server][0], settingString,
                                sizeof(tempSettings->ntripServer_CasterUserPW[server]));
                        knownSetting = true;
                    }
                }
                break;
                case tNSMtPt: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        strncpy(&tempSettings->ntripServer_MountPoint[server][0], settingString,
                                sizeof(tempSettings->ntripServer_MountPoint[server]));
                        knownSetting = true;
                    }
                }
                break;
                case tNSMtPtPw: {
                    int server;
                    if (commandSuffixIndex(suffix, "%d", qualifier, &server))
                    {
                        strncpy(&tempSettings->ntripServer_MountPointPW[server][0], settingString,
                                sizeof(tempSettings->ntripServer_MountPointPW[server]));
                        knownSetting = true;
                    }
                }
                break;
                case tCorrSPri: {
                    for (int x = 0; x < qualifier; x++)
                    {
                        if ((suffix[0] == correctionGetName(x)[0]) && (strcmp(suffix, correctionGetName(x)) == 0))
                        {
                            tempSettings->correctionsSourcesPriority[x] = d;
                            knownSetting = true;
                            break;
                        }
                    }
                }
                break;
                case tGnssReceiver: {
                    gnssReceiverType_e *ptr = (gnssReceiverType_e *)var;
                    *ptr = (gnssReceiverType_e)d;
                    knownSetting = true;
                }
                break;
                }
            }
        }
    }

    // Last catch
    if (knownSetting == false)
    {
        if (settings.debugSettings)
            systemPrintf("Unknown / unwanted setting %s\r\n", settingName);
    }

    return (true);
}

//----------------------------------------
// Read the current line from the LFS file until we hit a EOL char \r or
// \n while computing the CRC.  Remove the \r leaving only the \n.
//----------------------------------------
int getLfsLine(File *lfsFile, char *lineChars, int lineSize)
{
    int count = 0;
    while (lfsFile->available() > 0)
    {
        // Read the next byte from the file
        int data = lfsFile->read();

        // Handle any file errors
        if (data < 0)
            return data;

        // Get the data byte
        byte incoming = (byte)data;
        nvmCrc = nvmBitBangCrc32Byte(nvmCrc, incoming);
        if (incoming == '\0')
        {
            break; // Something bad happened...
        }
        else if (incoming == '\r')
        {
            // Skip \r. fgets does the same thing
        }
        else if (incoming == '\n')
        {
            lineChars[count++] = incoming; // Record the \n. fgets does the same thing
            break; // We are done
        }
        else if ((incoming >= ' ') && (incoming <= '~')) // Reject non-printables
        {
            lineChars[count++] = incoming; // Record everything else
            if (count == lineSize - 1)
                break; // Stop before overrun of buffer
        }
    }
    lineChars[count] = '\0'; // Terminate string
    return (count);
}

//----------------------------------------
// Read the current line from the LFS file until we hit a EOL char \r or
// \n while computing the CRC.  Remove the \r leaving only the \n.
//----------------------------------------
int getSdLine(SdFile *sdFile, char *lineChars, int lineSize)
{
    int count = 0;
    while (sdFile->available() > 0)
    {
        // Read the next byte from the file
        int data = sdFile->read();

        // Handle any file errors
        if (data < 0)
            return data;

        // Get the data byte
        byte incoming = (byte)data;
        nvmCrc = nvmBitBangCrc32Byte(nvmCrc, incoming);
        if (incoming == '\0')
        {
            break; // Something bad happened...
        }
        else if (incoming == '\r')
        {
            // Skip \r. fgets does the same thing
        }
        else if (incoming == '\n')
        {
            lineChars[count++] = incoming; // Record the \n. fgets does the same thing
            break; // We are done
        }
        else if ((incoming >= ' ') && (incoming <= '~')) // Reject non-printables
        {
            lineChars[count++] = incoming; // Record everything else
            if (count == lineSize - 1)
                break; // Stop before overrun of buffer
        }
    }
    lineChars[count] = '\0'; // Terminate string
    return (count);
}

//----------------------------------------
// Check for extra characters in field or find minus sign.
// This will skip spaces \t \n \v \f \r
//----------------------------------------
char *skipSpace(char *str)
{
    while (isspace(*str))
        str++;
    return str;
}

//----------------------------------------
// Load the special profileNumber file in LittleFS and return one byte value
//----------------------------------------
void loadProfileNumber()
{
    if (profileNumber < MAX_PROFILE_COUNT)
        return; // Only load it once

    if (LittleFS.exists("/profileNumber.txt"))
    {
        File fileProfileNumber = LittleFS.open("/profileNumber.txt", FILE_READ);
        if (fileProfileNumber)
        {
            profileNumber = fileProfileNumber.read();
            fileProfileNumber.close();
        }
        else
        {
            systemPrintln("profileNumber.txt not found");
            gnssConfigureDefaults(); // Set all bits in the request bitfield to cause the GNSS receiver to go through a
                                     // full (re)configuration
            recordProfileNumber(0);  // Record profile
        }
    }
    else
    {
        systemPrintln("profileNumber.txt not found");
        gnssConfigureDefaults(); // Set all bits in the request bitfield to cause the GNSS receiver to go through a full
                                 // (re)configuration
        recordProfileNumber(0);  // Record profile
    }

    // We have arbitrary limit of user profiles
    if (profileNumber >= MAX_PROFILE_COUNT)
    {
        systemPrintln("ProfileNumber invalid. Going to zero.");
        gnssConfigureDefaults(); // Set all bits in the request bitfield to cause the GNSS receiver to go through a full
                                 // (re)configuration
        recordProfileNumber(0);  // Record profile
    }

    char selectedProfileFileName[60];
    char selectedProfileName[sizeof(settings.profileName)] = {0};

    getProfileFileName(profileNumber, selectedProfileFileName, sizeof(selectedProfileFileName));
    if (getProfileName(selectedProfileFileName, selectedProfileName, sizeof(selectedProfileName)) &&
        (strlen(selectedProfileName) > 0))
        systemPrintf("Using profile #%d ('%s')\r\n", profileNumber, selectedProfileName);
    else
        systemPrintf("Using profile #%d\r\n", profileNumber);
}

//----------------------------------------
// Record the given profile number as well as a config bool
//----------------------------------------
void recordProfileNumber(uint8_t newProfileNumber)
{
    profileNumber = newProfileNumber;
    File fileProfileNumber = LittleFS.open("/profileNumber.txt", FILE_WRITE);
    if (!fileProfileNumber)
    {
        if (settings.debugSettings)
            systemPrintln("profileNumber.txt failed to open");
        return;
    }
    fileProfileNumber.write(newProfileNumber);
    fileProfileNumber.close();
}

//----------------------------------------
// Convert the profile number into a file name
//----------------------------------------
bool getProfileFileName(int profileNumber, char * fileName, size_t nameLength)
{
    size_t bytesNeeded;
    bool success;

    bytesNeeded = snprintf(fileName, nameLength, "/%s_Settings_%d.txt", platformFilePrefix, profileNumber);
    success = (bytesNeeded <= nameLength);
    if ((success == false) && settings.debugSettings)
        systemPrintf("ERROR: fileName buffer too small, must be >= %d bytes\r\n", bytesNeeded);
    return success;
}

//----------------------------------------
// Populate profileNames[][] based on names found in LittleFS and SD
// If both SD and LittleFS contain a profile, SD wins.
//----------------------------------------
uint8_t loadProfileNames()
{
    int profiles = 0;

    for (int x = 0; x < MAX_PROFILE_COUNT; x++)
        profileNames[x][0] = '\0'; // Ensure every profile name is terminated

    // Check LittleFS and SD for profile names
    for (int x = 0; x < MAX_PROFILE_COUNT; x++)
    {
        char fileName[60];
        getProfileFileName(x, fileName, sizeof(fileName));

        if (getProfileName(fileName, profileNames[x], sizeof(profileNames[x])) == true)
            // Mark this profile as active
            profiles |= 1 << x;
    }

    return (profiles);
}

//----------------------------------------
// Given a profile number, copy the current settings.profileName into the array of profile names
//----------------------------------------
void setProfileName(uint8_t ProfileNumber)
{
    // Update the name in the array of profile names
    strncpy(profileNames[profileNumber], settings.profileName, sizeof(profileNames[0]) - 1);

    // Mark this profile as active
    activeProfiles |= 1 << ProfileNumber;
}

//----------------------------------------
// Open the clear text file, scan for 'profileName' and return the string
// Returns true if successfully found tag in file, length may be zero
// Looks at LittleFS first, then SD
//----------------------------------------
bool getProfileName(char *fileName, char *profileName, uint8_t profileNameLength)
{
    char profileNameLFS[50];
    loadSystemSettingsFromFileLFS(fileName, nullptr, "profileName=", profileNameLFS, sizeof(profileNameLFS));
    char profileNameSD[50];
    loadSystemSettingsFromFileSD(fileName, nullptr, "profileName=", profileNameSD, sizeof(profileNameSD));

    // Zero terminate the profile name
    *profileName = 0;

    // If we have a profile in both LFS and SD, SD wins
    if (strlen(profileNameLFS) > 0)
        strncpy(profileName, profileNameLFS, profileNameLength); // snprintf handles null terminator
    if (strlen(profileNameSD) > 0)
        strncpy(profileName, profileNameSD, profileNameLength); // snprintf handles null terminator

    return ((strlen(profileNameLFS) > 0) || (strlen(profileNameSD) > 0));
}

//----------------------------------------
// Loads a given profile name.
// Profiles may not be sequential (user might have empty profile #2, but filled #3) so we load the profile unit, not the
// number Return true if successful
//----------------------------------------
bool getProfileNameFromUnit(uint8_t profileUnit, char *profileName, uint8_t profileNameLength)
{
    uint8_t located = 0;

    // Step through possible profiles looking for the specified unit
    for (int x = 0; x < MAX_PROFILE_COUNT; x++)
    {
        if (activeProfiles & (1 << x))
        {
            if (located == profileUnit)
            {
                snprintf(profileName, profileNameLength, "%s", profileNames[x]); // snprintf handles null terminator
                return (true);
            }

            located++; // Valid settingFileName but not the unit we are looking for
        }
    }
    if (settings.debugSettings)
        systemPrintf("Profile unit %d not found\r\n", profileUnit);

    return (false);
}

//----------------------------------------
// Return profile number based on units
// Profiles may not be sequential (user might have empty profile #2, but filled #3) so we look up the profile unit and
// return the count. Return -1 if profileUnit is not found.
//----------------------------------------
int8_t getProfileNumberFromUnit(uint8_t profileUnit)
{
    uint8_t located = 0;

    // Step through possible profiles looking for the 1st, 2nd, 3rd, or 4th unit
    for (int x = 0; x < MAX_PROFILE_COUNT; x++)
    {
        if (activeProfiles & (1 << x))
        {
            if (located == profileUnit)
                return (x);

            located++; // Valid settingFileName but not the unit we are looking for
        }
    }
    if (settings.debugSettings)
        systemPrintf("Profile unit %d not found\r\n", profileUnit);

    return (-1);
}

//----------------------------------------
// Returns the number of available profiles
// https://stackoverflow.com/questions/8871204/count-number-of-1s-in-binary-representation
//----------------------------------------
uint8_t getProfileCount()
{
    int count = 0;
    uint8_t n = activeProfiles;
    while (n != 0)
    {
        n = n & (n - 1);
        count++;
    }
    return (count);
}

//----------------------------------------
// Record large character blob to file
//----------------------------------------
void recordFile(const char *fileID, char *fileContents, uint32_t fileSize)
{
    char fileName[80];
    snprintf(fileName, sizeof(fileName), "/%s_%s_%d.txt", platformFilePrefix, fileID, profileNumber);

    // Write a temporary file and rename it over the old one, so a power loss never leaves a partial file
    char tempFileName[sizeof(fileName)];
    nvmTempFileName(fileName, tempFileName, sizeof(tempFileName));
    File fileToWrite = LittleFS.open(tempFileName, FILE_WRITE);
    if (!fileToWrite)
    {
        if (settings.debugSettings)
            systemPrintf("Failed to write to LFS:%s\r\n", fileName);
    }
    else
    {
        bool written = (fileToWrite.write((uint8_t *)fileContents, fileSize) == fileSize); // Store cert into file
        fileToWrite.close();
        if (written == false)
        {
            systemPrintf("ERROR: Failed to write LFS:%s\r\n", fileName);
            LittleFS.remove(tempFileName); // Keep the previous file
        }
        else if (nvmLfsReplaceFile(tempFileName, fileName) && settings.debugSettings)
            systemPrintf("File recorded to LFS:%s\r\n", fileName);
    }
}

//----------------------------------------
// Read file into given char array
//----------------------------------------
bool loadFile(const char *fileID, char *fileContents, bool debug)
{
    char fileName[80];
    snprintf(fileName, sizeof(fileName), "/%s_%s_%d.txt", platformFilePrefix, fileID, profileNumber);

    if (!LittleFS.exists(fileName))
    {
        if (debug)
            systemPrintf("LFS:%s does not exist\r\n", fileName);
        return false;
    }

    File fileToRead = LittleFS.open(fileName, FILE_READ);
    if (fileToRead)
    {
        int length = fileToRead.size();
        int bytesRead = fileToRead.read((uint8_t *)fileContents, length); // Read contents into pointer
        fileToRead.close();
        if (length == bytesRead)
        {
            if (debug)
                systemPrintf("File loaded from LFS:%s\r\n", fileName);
            return true;
        }
    }
    else if (debug)
        systemPrintf("Failed to read from LFS:%s\r\n", fileName);
    return false;
}

//----------------------------------------
// List the files in NVM
//----------------------------------------
void nvmDirectoryListing()
{
    File rootDir;
    bool directory;
    File file;
    bool headerDisplayed;
    const char * name;
    size_t size;

    // Display the partition name
    systemPrintf("\nNVM Partition spiffs using LittleFS\r\n");

    // Start at the beginning of the directory
    rootDir = LittleFS.open("/", FILE_READ);
    if (rootDir)
    {
        // List the contents of the directory
        headerDisplayed = false;
        while (1)
        {
            // Open the next file
            file = rootDir.openNextFile();
            if (!file)
            {
                if (headerDisplayed == false)
                    systemPrintf("No NVM files found\r\n");
                break;
            }

            // Get the file attributes
            name = file.name();
            size = file.size();
            directory = file.isDirectory();

            // Done with this file
            file.close();

            // Display the attributes
            if (headerDisplayed == false)
            {
                headerDisplayed = true;
                systemPrintf("      Size   Dir   File Name\r\n");
                //                     1                  1         2
                //            1234567890   123   12345678901234567890
                systemPrintf("----------   ---   --------------------\r\n");
            }

            // Display the file attributes
            systemPrintf("%10d   %s   %s\r\n", size, directory ? "Dir" : "   ", name);
        }

        // Close the directory
        rootDir.close();
    }
}

//----------------------------------------
// Fill buffer with LFS file data
//----------------------------------------
ssize_t nvmReadLfsFileData(File * file, uint8_t * buffer, size_t bufferLength)
{
    ssize_t bytesRead;

    // Read some data
    bytesRead = 0;
    do
    {
        int data = file->read();
        if (data < 0)
        {
            if (bytesRead == 0)
                bytesRead = data;
            break;
        }
        buffer[bytesRead] = (uint8_t)data;
        bytesRead += 1;
    } while ((bytesRead > 0) && (bytesRead < bufferLength));
    return bytesRead;
}

//----------------------------------------
// Fill buffer with SD file data
//----------------------------------------
ssize_t nvmReadSdFileData(SdFile * file, uint8_t * buffer, size_t bufferLength)
{
    ssize_t bytesRead;

    // Read some data
    bytesRead = 0;
    do
    {
        int data = file->read();
        if (data < 0)
        {
            if (bytesRead == 0)
                bytesRead = data;
            break;
        }
        buffer[bytesRead] = (uint8_t)data;
        bytesRead += 1;
    } while ((bytesRead > 0) && (bytesRead < bufferLength));
    return bytesRead;
}

//----------------------------------------
// Dump an NVM file
//----------------------------------------
void nvmDumpFile(const char * fileName)
{
    uint8_t * buffer = nullptr;
    const size_t bufferLength = 8192;
    ssize_t bytesRead;
    File file;
    size_t offset;

    do
    {
        // Attempt to open the file
        file = LittleFS.open(fileName, FILE_READ);
        if (! file)
        {
            systemPrintf("ERROR: Failed to open LFS:%s\r\n", fileName);
            break;
        }

        // Allocate the buffer
        buffer = (uint8_t *)rtkMalloc(bufferLength, "NVM file dump buffer");
        if (buffer == nullptr)
        {
            systemPrintf("ERROR: Failed to allocate the dump buffer\r\n");
            break;
        }

        // Display the file name
        systemPrintf("LFS:%s dump:\r\n", fileName);

        // Walk the contents of the file
        offset = 0;
        while (file.available())
        {
            // Read some data
            bytesRead = nvmReadLfsFileData(&file, buffer ,bufferLength);
            if (bytesRead < 0)
            {
                systemPrintf("ERROR: Hard read error at offset %ld in LFS:%s\r\n",
                             offset, fileName);
                break;
            }

            // Display the data
            dumpBuffer(offset, buffer, bytesRead);
            offset += bytesRead;
        }
    } while (0);

    // Done with the file
    if (file)
        file.close();

    // Done with the buffer
    if (buffer)
        rtkFree(buffer, "NVM file dump buffer");
}

//----------------------------------------
// Verify LFS file CRC
//----------------------------------------
void nvmVerifyLfsFileCrc(const char * fileName)
{
    uint8_t * buffer = nullptr;
    const size_t bufferLength = 8192;
    ssize_t bytesRead;
    uint8_t * data;
    File file;
    size_t length;
    size_t offset;
    size_t remainingBytes;
    const char * rtkIdentifier = "rtkIdentifier";
    const char * sizeOfSettings = "sizeOfSettings=";

    do
    {
        // Attempt to open the file
        file = LittleFS.open(fileName, FILE_READ);
        if (! file)
        {
            systemPrintf("ERROR: Failed to open NVM file %s\r\n", fileName);
            break;
        }
        remainingBytes = file.size();

        // Allocate the buffer
        buffer = (uint8_t *)rtkMalloc(bufferLength, "NVM file dump buffer");
        if (buffer == nullptr)
        {
            systemPrintf("ERROR: Failed to allocate the dump buffer\r\n");
            break;
        }

        // Walk the contents of the file
        bytesRead = 0;
        length = 0;
        offset = 0;
        if (remainingBytes > sizeof(nvmCrc))
        {
            // Determine how much data to read
            length = remainingBytes - sizeof(nvmCrc);
            if (length > bufferLength)
                length = bufferLength;

            // Read some data
            bytesRead = nvmReadLfsFileData(&file, buffer, length);
            if (bytesRead < 0)
            {
                systemPrintf("ERROR: Hard read error at offset %ld in NVM file %s\r\n",
                             offset, fileName);
                break;
            }
            if (bytesRead < length)
            {
                systemPrintf("ERROR: Failed to read all of the bytes!\r\n",
                             offset, fileName);
                break;
            }
            offset += bytesRead;
            remainingBytes -= bytesRead;
        }
        if ((bytesRead < 0) || (bytesRead < length))
            break;

        //--------------------
        // Verify the file header
        //--------------------

        // Check for sizeOfSettings value
        length = strlen(sizeOfSettings);
        if (strncmp((char *)buffer, sizeOfSettings, length) != 0)
        {
            systemPrintf("ERROR: Not a settings file, %s missing!\r\n", sizeOfSettings);
            break;
        }

        // Skip over value
        data = &buffer[length];
        while (*data++ != '\n');

        // Check for rtkIdentifier value
        length = strlen(rtkIdentifier);
        if (strncmp((char *)data, rtkIdentifier, length) != 0)
        {
            systemPrintf("ERROR: Not a settings file, %s missing!\r\n", rtkIdentifier);
            break;
        }

        // Skip over value
        data = &data[length];
        while (*data++ != '\n');

        // Check for sizeOfSettings value
        length = strlen(nvmSettingsFileHasCrc);
        if ((strncmp((char *)data, nvmSettingsFileHasCrc, length) !=0)
            || (data[length] != '=') || (data[length + 1] != '1'))
        {
            systemPrintf("LFS:%s does not contain a CRC\r\n", fileName);
            break;
        }

        //--------------------
        // Compute the CRC across the setting values
        //--------------------

        // Compute the CRC across the first buffer of setting values
        nvmCrc = 0;
        nvmCrc = nvmBitBangCrc32(nvmCrc, buffer, bytesRead);

        // Compute the CRC across the rest of the setting values
        length = 0;
        bytesRead = 0;
        while (remainingBytes > sizeof(nvmCrc))
        {
            // Determine how much data to read
            length = remainingBytes - sizeof(nvmCrc);
            if (length > bufferLength)
                length = bufferLength;

            // Read some data, but not the CRC
            bytesRead = nvmReadLfsFileData(&file, buffer, length);
            if (bytesRead < 0)
            {
                systemPrintf("ERROR: Hard read error at offset %ld in NVM file %s\r\n",
                             offset, fileName);
                break;
            }
            if (bytesRead < length)
            {
                systemPrintf("ERROR: Failed to read all of the bytes!\r\n",
                             offset, fileName);
                break;
            }
            offset += bytesRead;
            remainingBytes -= bytesRead;

            // Compute the CRC across the setting values
            nvmCrc = nvmBitBangCrc32(nvmCrc, buffer, bytesRead);
        }
        if ((bytesRead < 0) || (bytesRead < length))
            break;

        // Verify that the file contains enough bytes for the CRC
        if (remainingBytes < sizeof(nvmCrc))
        {
            systemPrintf("ERROR: File too short to comtain a CRC value!\r\n");
            break;
        }

        //--------------------
        // Verify the final CRC value
        //--------------------

        uint32_t expectedCrc;

        // Get the file CRC
        uint32_t fileCrc;

        bytesRead = nvmReadLfsFileData(&file, (uint8_t *)&fileCrc, sizeof(fileCrc));
        if (bytesRead < 0)
        {
            systemPrintf("ERROR: Hard read error at offset %ld in LFS:%s\r\n",
                         offset, fileName);
            break;
        }
        if (bytesRead != sizeof(fileCrc))
        {
            systemPrintf("ERROR: Failed to read the CRC value from LFS:%s!\r\n", fileName);
            break;
        }

        // Verify the file CRC
        if (fileCrc == nvmCrc)
            systemPrintf("Correct CRC for LFS:%s!\r\n", fileName);
        else
            systemPrintf("ERROR: Bad CRC for LFS:%s, expected: 0x%08x, in file: 0x%08x\r\n",
                         fileName, nvmCrc, fileCrc);

        // Verify that the CRC across the setting values and the fileCrc
        // compute a value of zero
        uint32_t finalCrc = nvmBitBangCrc32(nvmCrc, (uint8_t *)&nvmCrc, sizeof(nvmCrc));
        if (finalCrc)
            systemPrintf("ERROR: Bad CRC calculation, expected: 0x00000000, computed: 0x%08x\r\n", finalCrc);
    } while (0);

    // Done with the file
    if (file)
        file.close();

    // Done with the buffer
    if (buffer)
        rtkFree(buffer, "NVM file dump buffer");
}

//----------------------------------------
// Verify SD file CRC
//----------------------------------------
void nvmVerifySdFileCrc(const char * fileName)
{
    uint8_t * buffer = nullptr;
    const size_t bufferLength = 8192;
    ssize_t bytesRead;
    uint8_t * data;
    bool gotSemaphore = false;
    size_t length;
    size_t offset;
    size_t remainingBytes;
    const char * rtkIdentifier = "rtkIdentifier";
    SdFile settingsFile; // FAT32
    const char * sizeOfSettings = "sizeOfSettings=";
    bool status = false; // Return false - until file is opened
    bool wasSdCardOnline;

    // Try to gain access the SD card
    wasSdCardOnline = online.microSD;
    if (online.microSD != true)
        beginSD();

    while (online.microSD == true)
    {
        // Attempt to access file system. This avoids collisions with file writing from other functions like
        // recordSystemSettingsToFile() and gnssSerialReadTask()
        if (xSemaphoreTake(sdCardSemaphore, fatSemaphore_longWait_ms) == pdPASS)
        {
            markSemaphore(FUNCTION_LOADSETTINGS);

            gotSemaphore = true;

            if (!sd->exists(fileName))
            {
                if (settings.debugSettings)
                    systemPrintf("SD:%s not found\r\n", fileName);
                break; // /while (online.microSD == true)
            }

            // Attempt to open the file
            if (settingsFile.open(fileName, O_READ) == false)
            {
                systemPrintf("Failed to open settings SD:%s\r\n", fileName);
                break; // /while (online.microSD == true)
            }

            do
            {
                remainingBytes = settingsFile.size();

                // Allocate the buffer
                buffer = (uint8_t *)rtkMalloc(bufferLength, "NVM file dump buffer");
                if (buffer == nullptr)
                {
                    systemPrintf("ERROR: Failed to allocate the dump buffer\r\n");
                    break;
                }

                // Walk the contents of the file
                bytesRead = 0;
                length = 0;
                offset = 0;
                if (remainingBytes > sizeof(nvmCrc))
                {
                    // Determine how much data to read
                    length = remainingBytes - sizeof(nvmCrc);
                    if (length > bufferLength)
                        length = bufferLength;

                    // Read some data
                    bytesRead = nvmReadSdFileData(&settingsFile, buffer, length);
                    if (bytesRead < 0)
                    {
                        systemPrintf("ERROR: Hard read error at offset %ld in NVM file %s\r\n",
                                     offset, fileName);
                        break;
                    }
                    if (bytesRead < length)
                    {
                        systemPrintf("ERROR: Failed to read all of the bytes!\r\n",
                                     offset, fileName);
                        break;
                    }
                    offset += bytesRead;
                    remainingBytes -= bytesRead;
                }
                if ((bytesRead < 0) || (bytesRead < length))
                    break;

                //--------------------
                // Verify the file header
                //--------------------

                // Check for sizeOfSettings value
                length = strlen(sizeOfSettings);
                if (strncmp((char *)buffer, sizeOfSettings, length) != 0)
                {
                    systemPrintf("ERROR: Not a settings file, %s missing!\r\n", sizeOfSettings);
                    break;
                }

                // Skip over value
                data = &buffer[length];
                while (*data++ != '\n');

                // Check for rtkIdentifier value
                length = strlen(rtkIdentifier);
                if (strncmp((char *)data, rtkIdentifier, length) != 0)
                {
                    systemPrintf("ERROR: Not a settings file, %s missing!\r\n", rtkIdentifier);
                    break;
                }

                // Skip over value
                data = &data[length];
                while (*data++ != '\n');

                // Check for sizeOfSettings value
                length = strlen(nvmSettingsFileHasCrc);
                if ((strncmp((char *)data, nvmSettingsFileHasCrc, length) !=0)
                    || (data[length] != '=') || (data[length + 1] != '1'))
                {
                    systemPrintf("SD:%s does not contain a CRC\r\n", fileName);
                    break;
                }

                //--------------------
                // Compute the CRC across the setting values
                //--------------------

                // Compute the CRC across the first buffer of setting values
                nvmCrc = 0;
                nvmCrc = nvmBitBangCrc32(nvmCrc, buffer, bytesRead);

                // Compute the CRC across the rest of the setting values
                length = 0;
                bytesRead = 0;
                while (remainingBytes > sizeof(nvmCrc))
                {
                    // Determine how much data to read
                    length = remainingBytes - sizeof(nvmCrc);
                    if (length > bufferLength)
                        length = bufferLength;

                    // Read some data, but not the CRC
                    bytesRead = nvmReadSdFileData(&settingsFile, buffer, length);
                    if (bytesRead < 0)
                    {
                        systemPrintf("ERROR: Hard read error at offset %ld in NVM file %s\r\n",
                                     offset, fileName);
                        break;
                    }
                    if (bytesRead < length)
                    {
                        systemPrintf("ERROR: Failed to read all of the bytes!\r\n",
                                     offset, fileName);
                        break;
                    }
                    offset += bytesRead;
                    remainingBytes -= bytesRead;

                    // Compute the CRC across the setting values
                    nvmCrc = nvmBitBangCrc32(nvmCrc, buffer, bytesRead);
                }
                if ((bytesRead < 0) || (bytesRead < length))
                    break;

                // Verify that the file contains enough bytes for the CRC
                if (remainingBytes < sizeof(nvmCrc))
                {
                    systemPrintf("ERROR: File too short to comtain a CRC value!\r\n");
                    break;
                }

                //--------------------
                // Verify the final CRC value
                //--------------------

                uint32_t expectedCrc;

                // Get the file CRC
                uint32_t fileCrc;

                bytesRead = nvmReadSdFileData(&settingsFile, (uint8_t *)&fileCrc, sizeof(fileCrc));
                if (bytesRead < 0)
                {
                    systemPrintf("ERROR: Hard read error at offset %ld in SD:%s\r\n",
                                 offset, fileName);
                    break;
                }
                if (bytesRead != sizeof(fileCrc))
                {
                    systemPrintf("ERROR: Failed to read the CRC value from SD:%s!\r\n", fileName);
                    break;
                }

                // Verify the file CRC
                if (fileCrc == nvmCrc)
                    systemPrintf("Correct CRC for SD:%s!\r\n", fileName);
                else
                    systemPrintf("ERROR: Bad CRC for SD:%s, expected: 0x%08x, in file: 0x%08x\r\n",
                                 fileName, nvmCrc, fileCrc);

                // Verify that the CRC across the setting values and the fileCrc
                // compute a value of zero
                uint32_t finalCrc = nvmBitBangCrc32(nvmCrc, (uint8_t *)&nvmCrc, sizeof(nvmCrc));
                if (finalCrc)
                    systemPrintf("ERROR: Bad CRC calculation, expected: 0x00000000, computed: 0x%08x\r\n", finalCrc);
            } while (0);

            // Done with the file
            if (settingsFile)
                settingsFile.close();

            // Done with the buffer
            if (buffer)
                rtkFree(buffer, "NVM file dump buffer");
        } // End Semaphore check
        else
        {
            // This is an error because if the settings exist on the microSD card that
            // those settings are not overriding the current settings as documented!
            systemPrintf("sdCardSemaphore failed to yield, NVM.ino line %d\r\n", __LINE__);
        }
        break; // /while (online.microSD == true)
    } // End SD online

    // Release access the SD card
    if (online.microSD && (!wasSdCardOnline))
        endSD(gotSemaphore, true);
    else if (gotSemaphore)
        xSemaphoreGive(sdCardSemaphore);
}

void nvmVerifyTables()
{
    // Verify the line length in the settings files
    if (NVM_LINE_LENGTH < OTA_FIRMWARE_CSV_URL_LENGTH)
        reportFatalError("Increase NVM_LINE_LENGTH to >= OTA_FIRMWARE_CSV_URL_LENGTH\r\n");
}
