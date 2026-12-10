/*=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=
menuBase.ino
=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=-=*/

#ifdef  COMPILE_MENU_BASE

//----------------------------------------
// Constants
//----------------------------------------

static const float maxObservationPositionAccuracy = 10.0;
static const float maxSurveyInStartingAccuracy = 10.0;

//----------------------------------------
// Menus
//----------------------------------------

// Configure the survey in settings (time and 3D dev max)
// Set the ECEF coordinates for a known location
void menuBase()
{
    int ntripServerOptionOffset = 11; // NTRIP Server menus start at this value

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Base");

        // Print the combined HAE APC if we are in the given mode
        if (settings.fixedBase == true && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
        {
            systemPrintf(
                "Total Height Above Ellipsoid of Antenna Phase Center (HAE APC): %0.4fm\r\n",
                ((settings.fixedAltitude + (settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000)));
        }

        systemPrint("1) Toggle Base Mode: ");
        if (settings.fixedBase == true)
            systemPrintln("Fixed/Static Position");
        else
            systemPrintln("Use Survey-In");

        if (settings.fixedBase == true)
        {
            systemPrint("2) Toggle Coordinate System: ");
            if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
                systemPrintln("ECEF");
            else
                systemPrintln("Geodetic");

            if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
            {
                systemPrint("3) Set ECEF X/Y/Z coordinates: ");
                systemPrint(settings.fixedEcefX, 4);
                systemPrint("m, ");
                systemPrint(settings.fixedEcefY, 4);
                systemPrint("m, ");
                systemPrint(settings.fixedEcefZ, 4);
                systemPrintln("m");
            }
            else if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                systemPrint("3) Set Lat/Long/Altitude coordinates: ");

                char coordinatePrintable[50];
                coordinateConvertInput(settings.fixedLat, settings.coordinateInputType, coordinatePrintable,
                                       sizeof(coordinatePrintable));
                systemPrint(coordinatePrintable);

                systemPrint(", ");

                if (settings.coordinateInputType == COORDINATE_INPUT_TYPE_DDMM)
                    coordinateConvertInput(settings.fixedLong, COORDINATE_INPUT_TYPE_DDDMM, coordinatePrintable,
                                           sizeof(coordinatePrintable));
                else
                    coordinateConvertInput(settings.fixedLong, settings.coordinateInputType, coordinatePrintable,
                                           sizeof(coordinatePrintable));
                systemPrint(coordinatePrintable);

                systemPrint(", ");
                systemPrint(settings.fixedAltitude, 4);
                systemPrint("m");
                systemPrintln();

                systemPrint("4) Set coordinate display format: ");
                systemPrintln(coordinatePrintableInputType(settings.coordinateInputType));

                systemPrintf("5) Set Antenna Height: %dmm\r\n", settings.antennaHeight_mm);

                systemPrintf("6) Set Antenna Phase Center: %0.1fmm\r\n", settings.antennaPhaseCenter_mm);
            }
        }
        else
        {
            systemPrint("2) Set minimum observation time: ");
            systemPrint(settings.observationSeconds);
            systemPrintln(" seconds");

            // UM980 does not support survey in minimum deviation
            if (present.gnss_zedf9p || present.gnss_zedx20p || present.gnss_lg290p || present.gnss_mosaicX5)
            {
                systemPrint("3) Set required Mean 3D Standard Deviation: ");
                systemPrint(settings.observationPositionAccuracy, 2);
                systemPrintln(" meters");
            }

            // The mosaic-X5 starts the survey without waiting for an initial accuracy
            if (!present.gnss_mosaicX5)
                systemPrintf("4) Set required initial positional accuracy before Survey-In: %0.2f meters\r\n",
                             settings.surveyInStartingAccuracy);
        }

        systemPrintln("7) Commonly Used Base Coordinates");

        systemPrintln("8) Set RTCM Message Rates for Base Mode");

        if (present.rtcm1033AntennaDescription)
            systemPrintln("9) Set RTCM 1033 Antenna Description");

        systemPrint("10) Toggle NTRIP Server: ");
        if (settings.enableNtripServer == true)
            systemPrintln("Enabled");
        else
            systemPrintln("Disabled");

        if (settings.enableNtripServer == true)
        {
            systemPrintln("");

            for (int serverIndex = 0; serverIndex < NTRIP_SERVER_MAX; serverIndex++)
            {
                systemPrintf("NTRIP Server #%d\r\n", serverIndex + 1);

                int menuEntry = (serverIndex * 7) + ntripServerOptionOffset;
                systemPrintf("%d) Caster:             %s\r\n", 0 + menuEntry,
                             settings.ntripServer_CasterEnabled[serverIndex] ? "Enabled" : "Disabled");
                systemPrintf("%d) Set Caster Address: %s\r\n", 1 + menuEntry,
                             &settings.ntripServer_CasterHost[serverIndex][0]);
                systemPrintf("%d) Set Caster Port:    %d\r\n", 2 + menuEntry,
                             settings.ntripServer_CasterPort[serverIndex]);
                systemPrintf("%d) Set Caster User:    %s\r\n", 3 + menuEntry,
                             &settings.ntripServer_CasterUser[serverIndex][0]);
                systemPrintf("%d) Set Caster User PW: %s\r\n", 4 + menuEntry,
                             secretMask(&settings.ntripServer_CasterUserPW[serverIndex][0]));
                systemPrintf("%d) Set Mountpoint:     %s\r\n", 5 + menuEntry,
                             &settings.ntripServer_MountPoint[serverIndex][0]);
                systemPrintf("%d) Set Mountpoint PW:  %s\r\n", 6 + menuEntry,
                             secretMask(&settings.ntripServer_MountPointPW[serverIndex][0]));
            }

            systemPrintln("");
            systemPrintf("%d) Show NTRIP Server passwords\r\n", ntripServerOptionOffset + 7 * NTRIP_SERVER_MAX);
        }

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
        {
            settings.fixedBase ^= 1;

            // Restart Base mode (after the menu exits) if operating as a base, otherwise, just change setting
            gnssBaseTypeChanged();
        }
        else if (settings.fixedBase == true && incoming == 2)
        {
            settings.fixedBaseCoordinateType ^= 1;

            // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just change setting
            gnssFixedBaseSettingsChanged();
        }

        else if (settings.fixedBase == true && incoming == 3)
        {
            // Collect all the values first. The settings are only changed once every value is valid so that a
            // partial or mistyped entry does not leave a mix of new and old coordinates.
            if (settings.fixedBaseCoordinateType == COORD_TYPE_ECEF)
            {
                double fixedEcefX;
                double fixedEcefY;
                double fixedEcefZ;

                systemPrintln("Enter the fixed ECEF coordinates that will be used in Base mode:");

                systemPrint("ECEF X in meters (ex: -1280182.9200): ");
                if (getUserInputDouble(&fixedEcefX) != INPUT_RESPONSE_VALID)
                    systemPrintln("\r\nInvalid ECEF X. Coordinates not changed.");
                else
                {
                    systemPrint("\r\nECEF Y in meters (ex: -4716808.5807): ");
                    if (getUserInputDouble(&fixedEcefY) != INPUT_RESPONSE_VALID)
                        systemPrintln("\r\nInvalid ECEF Y. Coordinates not changed.");
                    else
                    {
                        systemPrint("\r\nECEF Z in meters (ex: 4086669.6393): ");
                        if (getUserInputDouble(&fixedEcefZ) != INPUT_RESPONSE_VALID)
                            systemPrintln("\r\nInvalid ECEF Z. Coordinates not changed.");
                        else
                        {
                            settings.fixedEcefX = fixedEcefX;
                            settings.fixedEcefY = fixedEcefY;
                            settings.fixedEcefZ = fixedEcefZ;

                            // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just
                            // change setting
                            gnssFixedBaseSettingsChanged();
                        }
                    }
                }
            }
            else if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                char userEntry[50];
                double fixedLat = 0.0;
                double fixedLong = 0.0;
                double fixedAltitude;
                CoordinateInputType latCoordinateInputType;
                CoordinateInputType longCoordinateInputType;

                systemPrintln("Enter the fixed Lat/Long/Altitude coordinates that will be used in Base mode:");

                systemPrint("Latitude in degrees (ex: 40.090335429, 40 05.4201257, 40-05.4201257, 4005.4201257, 40 05 "
                            "25.207544, etc): ");
                if ((getUserInputString(userEntry, sizeof(userEntry)) != INPUT_RESPONSE_VALID) ||
                    ((latCoordinateInputType = coordinateIdentifyInputType(userEntry, &fixedLat)) ==
                     COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) ||
                    (fixedLat < -90.0) || (fixedLat > 90.0))
                    systemPrintln("\r\nInvalid latitude. Coordinates not changed.");
                else
                {
                    systemPrint("\r\nLongitude in degrees (ex: -105.184774720, -105 11.0864832, -105-11.0864832, "
                                "-105 11 05.188992, etc): ");
                    if ((getUserInputString(userEntry, sizeof(userEntry)) != INPUT_RESPONSE_VALID) ||
                        ((longCoordinateInputType = coordinateIdentifyInputType(userEntry, &fixedLong)) ==
                         COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) ||
                        (fixedLong < -180.0) || (fixedLong > 180.0))
                        systemPrintln("\r\nInvalid longitude. Coordinates not changed.");
                    else if (latCoordinateInputType != longCoordinateInputType)
                        systemPrintln("\r\nCoordinate types must match! Coordinates not changed.");
                    else
                    {
                        systemPrint("\r\nAltitude in meters (ex: 1560.2284): ");
                        if (getUserInputDouble(&fixedAltitude) != INPUT_RESPONSE_VALID)
                            systemPrintln("\r\nInvalid altitude. Coordinates not changed.");
                        else
                        {
                            settings.fixedLat = fixedLat;
                            settings.fixedLong = fixedLong;
                            settings.fixedAltitude = fixedAltitude;
                            settings.coordinateInputType = latCoordinateInputType;

                            // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just
                            // change setting
                            gnssFixedBaseSettingsChanged();
                        }
                    }
                }
            } // COORD_TYPE_GEODETIC
        } // Fixed base and '3'

        else if (settings.fixedBase == true && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC && incoming == 4)
        {
            menuBaseCoordinateType(); // Set coordinate display format
        }
        else if (settings.fixedBase == true && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC && incoming == 5)
        {
            if (getNewSetting("Enter the antenna height (a.k.a. pole length) in millimeters", -15000, 15000,
                              &settings.antennaHeight_mm) == INPUT_RESPONSE_VALID)
            {
                // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just change setting
                // fixedBaseStart() detects the changed antenna height and re-applies even if already in fixed base
                gnssFixedBaseSettingsChanged();
                // TODO Does any other hardware need to be reconfigured after this setting change? Tilt sensor?
            }
        }
        else if (settings.fixedBase == true && settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC && incoming == 6)
        {
            char arpPrompt[300];
            snprintf(arpPrompt, sizeof(arpPrompt),
                    "Enter the antenna phase center (the distance between the ARP and the APC) in millimeters\r\n"
                    "Common antennas: "
                    "Torch/X2=%.1f, Facet mosaic=%.1f, EVK=%.1f, Postcard=%.1f, Facet FP=%.1f\r\n",
                    getProductHousingPropertiesFromVariant(RTK_TORCH)->antennaPhaseCenter_mm,
                    getProductHousingPropertiesFromVariant(RTK_FACET_MOSAIC)->antennaPhaseCenter_mm,
                    getProductHousingPropertiesFromVariant(RTK_EVK)->antennaPhaseCenter_mm,
                    getProductHousingPropertiesFromVariant(RTK_POSTCARD)->antennaPhaseCenter_mm,
                    getProductHousingPropertiesFromVariant(RTK_FACET_FP)->antennaPhaseCenter_mm);
            if (getNewSetting((const char *)&arpPrompt[0], -200.0, 200.0,
                &settings.antennaPhaseCenter_mm) == INPUT_RESPONSE_VALID)
            {
                // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just change setting
                gnssFixedBaseSettingsChanged();
            }
        }

        else if (settings.fixedBase == false && incoming == 2)
        {
            // Arbitrary 10 minute limit
            if (getNewSetting("Enter the number of seconds for survey-in observation time", 60, 60 * 10,
                              &settings.observationSeconds) == INPUT_RESPONSE_VALID)
            {
                // Change GNSS receiver configuration if the receiver is in Base mode, otherwise, just change setting
                // This prevents a user, while in Rover mode but changing a Base setting, from entering Base mode
                if (gnss->gnssInBaseSurveyInMode() || gnss->gnssInBaseFixedMode())
                    gnssConfigure(GNSS_CONFIG_BASE); // Request receiver to use new settings
            }
        }
        else if (settings.fixedBase == false && incoming == 3 &&
                 (present.gnss_zedf9p || present.gnss_zedx20p || present.gnss_lg290p ||
                  present.gnss_mosaicX5)) // UM980 does not support survey in minimum deviation
        {
            // Arbitrary 1m minimum
            if (getNewSetting("Enter the number of meters for survey-in required position accuracy", 1.0,
                              (double)maxObservationPositionAccuracy,
                              &settings.observationPositionAccuracy) == INPUT_RESPONSE_VALID)
            {
                // Change GNSS receiver configuration if the receiver is in Base mode, otherwise, just change setting
                // This prevents a user, while in Rover mode but changing a Base setting, from entering Base mode
                if (gnss->gnssInBaseSurveyInMode() || gnss->gnssInBaseFixedMode())
                    gnssConfigure(GNSS_CONFIG_BASE); // Request receiver to use new settings
            }
        }
        else if (settings.fixedBase == false && incoming == 4 && (!present.gnss_mosaicX5))
        {
            // Arbitrary 0.1m minimum
            if (getNewSetting("Enter the positional accuracy required before Survey-In begins", 0.1,
                              (double)maxSurveyInStartingAccuracy,
                              &settings.surveyInStartingAccuracy) == INPUT_RESPONSE_VALID)
            {
                // Change GNSS receiver configuration if the receiver is in Base mode, otherwise, just change setting
                // This prevents a user, while in Rover mode but changing a Base setting, from entering Base mode
                if (gnss->gnssInBaseSurveyInMode() || gnss->gnssInBaseFixedMode())
                    gnssConfigure(GNSS_CONFIG_BASE); // Request receiver to use new settings
            }
        }

        else if (incoming == 7)
        {
            if (menuCommonBaseCoords()) // Commonly used base coordinates - returns true if coordinates were loaded
                // Re-apply the fixed base coordinates if operating as a fixed base, otherwise, just change setting
                gnssFixedBaseSettingsChanged();
        }

        else if (incoming == 8)
        {
            menuMessagesBaseRTCM(); // Set rates for RTCM during Base mode
        }

        else if (present.rtcm1033AntennaDescription && (incoming == 9))
        {
            menuRTCM1033AntennaDescription();
        }

        else if (incoming == 10)
        {
            settings.enableNtripServer ^= 1;
        }

        // Print the passwords only when asked, and only over USB serial. The menu shows them masked.
        else if ((settings.enableNtripServer == true) && (incoming == ntripServerOptionOffset + 7 * NTRIP_SERVER_MAX))
        {
            systemPrintln();
            if (secretsAllowedInMenu() == false)
                secretsNotAllowedMessage();
            else
            {
                for (int serverIndex = 0; serverIndex < NTRIP_SERVER_MAX; serverIndex++)
                    systemPrintf("NTRIP Server #%d: Caster User PW: %s, Mountpoint PW: %s\r\n", serverIndex + 1,
                                 &settings.ntripServer_CasterUserPW[serverIndex][0],
                                 &settings.ntripServer_MountPointPW[serverIndex][0]);
            }
        }

        // NTRIP Server entries
        else if ((settings.enableNtripServer == true) && (incoming >= ntripServerOptionOffset) &&
                 incoming < (ntripServerOptionOffset + 7 * NTRIP_SERVER_MAX))
        {
            // Down adjust user's selection
            incoming -= ntripServerOptionOffset;
            int serverNumber = incoming / 7;
            incoming -= (serverNumber * 7);

            if (incoming == 0)
            {
                settings.ntripServer_CasterEnabled[serverNumber] ^= 1; // Toggle
                ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
            }
            else if (incoming == 1)
            {
                systemPrintf("Enter Caster Address for Server %d: ", serverNumber + 1);
                if (getUserInputString(&settings.ntripServer_CasterHost[serverNumber][0], NTRIP_SERVER_STRING_SIZE) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
            else if (incoming == 2)
            {
                // Arbitrary 99k max port #
                char tempString[100];
                if (strlen(settings.ntripServer_CasterHost[serverNumber]) > 0)
                    sprintf(tempString, "Enter Caster Port for %s", settings.ntripServer_CasterHost[serverNumber]);
                else
                    sprintf(tempString, "Enter Caster Port for Server %d", serverNumber + 1);

                if (getNewSetting(tempString, 1, 99999, &settings.ntripServer_CasterPort[serverNumber]) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
            else if (incoming == 3)
            {
                if (strlen(settings.ntripServer_CasterHost[serverNumber]) > 0)
                    systemPrintf("Enter Caster User for %s: ", settings.ntripServer_CasterHost[serverNumber]);
                else
                    systemPrintf("Enter Caster User for Server %d: ", serverNumber + 1);

                if (getUserInputString(&settings.ntripServer_CasterUser[serverNumber][0], NTRIP_SERVER_STRING_SIZE) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
            else if (incoming == 4)
            {
                if (strlen(settings.ntripServer_MountPoint[serverNumber]) > 0)
                    systemPrintf("Enter password for Caster User %s: ", settings.ntripServer_CasterUser[serverNumber]);
                else
                    systemPrintf("Enter password for Caster User for Server %d: ", serverNumber + 1);

                if (getUserInputString(&settings.ntripServer_CasterUserPW[serverNumber][0], NTRIP_SERVER_STRING_SIZE) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
            else if (incoming == 5)
            {
                if (strlen(settings.ntripServer_CasterHost[serverNumber]) > 0)
                    systemPrintf("Enter Mount Point for %s: ", settings.ntripServer_CasterHost[serverNumber]);
                else
                    systemPrintf("Enter Mount Point for Server %d: ", serverNumber + 1);

                if (getUserInputString(&settings.ntripServer_MountPoint[serverNumber][0], NTRIP_SERVER_STRING_SIZE) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
            else if (incoming == 6)
            {
                if (strlen(settings.ntripServer_MountPoint[serverNumber]) > 0)
                    systemPrintf("Enter password for Mount Point %s: ", settings.ntripServer_MountPoint[serverNumber]);
                else
                    systemPrintf("Enter password for Mount Point for Server %d: ", serverNumber + 1);

                if (getUserInputString(&settings.ntripServer_MountPointPW[serverNumber][0], NTRIP_SERVER_STRING_SIZE) ==
                    INPUT_RESPONSE_VALID)
                {
                    ntripServerSettingsChanged(serverNumber); // Notify the NTRIP Server state machine of new credentials
                }
            }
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

// Set RTCM 1033 Antenna Description
void menuRTCM1033AntennaDescription()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: RTCM 1033 Antenna Description");

        systemPrintf("1) Antenna Serial Number: %s\r\n", settings.rtcm1033AntennaSerialNr);
        systemPrintf("2) Antenna Setup ID: %d\r\n", settings.rtcm1033AntennaSetupID);
        systemPrintf("3) Antenna Descriptor: %s\r\n", settings.rtcm1033AntennaDescriptor);

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
        {
            systemPrintln("Enter the Antenna Serial Number");
            char userEntry[sizeof(settings.rtcm1033AntennaSerialNr)];
            if (getUserInputString(userEntry, sizeof(userEntry)) == INPUT_RESPONSE_VALID)
            {
                strcpy(settings.rtcm1033AntennaSerialNr, userEntry);
                gnssConfigure(GNSS_CONFIG_RTCM_1033); // Request receiver to use new settings
            }
        }
        else if (incoming == 2)
        {
            if (getNewSetting("Enter the Antenna Setup ID", 0, 255,
                              &settings.rtcm1033AntennaSetupID) == INPUT_RESPONSE_VALID)
            {
                gnssConfigure(GNSS_CONFIG_RTCM_1033); // Request receiver to use new settings
            }
        }
        else if (incoming == 3)
        {
            systemPrintln("Enter the Antenna Descriptor");
            char userEntry[sizeof(settings.rtcm1033AntennaDescriptor)];
            if (getUserInputString(userEntry, sizeof(userEntry)) == INPUT_RESPONSE_VALID)
            {
                strcpy(settings.rtcm1033AntennaDescriptor, userEntry);
                gnssConfigure(GNSS_CONFIG_RTCM_1033); // Request receiver to use new settings
            }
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

// Set coordinate display format
void menuBaseCoordinateType()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Coordinate Display Type");

        systemPrintln("The coordinate type is autodetected during entry but can be changed here.");

        systemPrint("Current display format: ");
        systemPrintln(coordinatePrintableInputType(settings.coordinateInputType));

        for (int x = 0; x < COORDINATE_INPUT_TYPE_INVALID_UNKNOWN; x++)
            systemPrintf("%d) %s\r\n", x + 1, coordinatePrintableInputType((CoordinateInputType)x));

        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming >= 1 && incoming < (COORDINATE_INPUT_TYPE_INVALID_UNKNOWN + 1))
        {
            settings.coordinateInputType = (CoordinateInputType)(incoming - 1); // Align from 1-9 to 0-8
            // This setting does not affect the receiver configuration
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

// Limits for the commonly used base coordinates. The antenna limits match those used by menuBase().
static const double commonCoordsMaxAntennaHeight_mm = 15000.0; // settings.antennaHeight_mm is int16_t
static const double commonCoordsMaxAntennaPhaseCenter_mm = 200.0;

// Read a line from the commonly used coordinates file, trying the SD card then LittleFS
// Returns true if the line was found. On failure, lineData is an empty string.
bool commonCoordsReadLine(const char *fileName, int lineToFind, char *lineData, int lineDataLength)
{
    lineData[0] = 0;
    if (getFileLineSD(fileName, lineToFind, lineData, lineDataLength))
        return (true);
    if (getFileLineLFS(fileName, lineToFind, lineData, lineDataLength))
        return (true);
    lineData[0] = 0; // Never parse a partially filled buffer
    return (false);
}

// Verify that a geodetic entry from the commonly used coordinates file is usable
// The file can be edited by hand or by the web config, so the values must be checked before use
bool commonCoordsGeodeticValid(double lat, double lon, double height_m, double apc_m)
{
    if ((lat < -90.0) || (lat > 90.0) || (lon < -180.0) || (lon > 180.0))
    {
        systemPrintln("Latitude must be -90 to 90 and longitude -180 to 180. Coordinates not used.");
        return (false);
    }
    if (fabs(height_m * 1000.0) > commonCoordsMaxAntennaHeight_mm)
    {
        systemPrintf("Antenna height must be -%0.0f to %0.0fmm. Coordinates not used.\r\n",
                     commonCoordsMaxAntennaHeight_mm, commonCoordsMaxAntennaHeight_mm);
        return (false);
    }
    if (fabs(apc_m * 1000.0) > commonCoordsMaxAntennaPhaseCenter_mm)
    {
        systemPrintf("Antenna phase center must be -%0.0f to %0.0fmm. Coordinates not used.\r\n",
                     commonCoordsMaxAntennaPhaseCenter_mm, commonCoordsMaxAntennaPhaseCenter_mm);
        return (false);
    }
    return (true);
}

// Set commonly used base coordinates
bool menuCommonBaseCoords()
{
    int selectedCoords = 0;
    bool retVal = false; // Return value - set true if new coords are loaded

    static double latitude = 40.09029479;
    static double longitude = -105.18505761;
    static double haeMark = 1560.089;
    static double haeApc = haeMark + ((settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);
    static bool enteredHaeMark = true;
    static double ecefx = -1280206.568;
    static double ecefy = -4716804.403;
    static double ecefz = 4086665.484;
    static String name = "SparkFun_HQ";
    double antennaHeight_mm = settings.antennaHeight_mm;
    double antennaPhaseCenter_mm = settings.antennaPhaseCenter_mm;

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Commonly Used Base Coordinates\r\n");

        int numCoords = 0;

        // Step through the common coordinates file

        for (int index = 0; index < COMMON_COORDINATES_MAX_STATIONS; index++) // Arbitrary 50 station limit
        {
            char stationInfo[100];

            // SparkFun_HQ,40.09029479,-105.18505761,1560.089,1.8,0
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                // Try SD, then LFS
                if (getFileLineSD(stationCoordinateGeodeticFileName, index, stationInfo, sizeof(stationInfo)) ==
                    true) // fileName, lineNumber, array, arraySize
                {
                }
                else if (getFileLineLFS(stationCoordinateGeodeticFileName, index, stationInfo, sizeof(stationInfo)) ==
                        true) // fileName, lineNumber, array, arraySize
                {
                }
                else
                {
                    // We could not find this line
                    break;
                }
            }
            else // SparkFun_HQ,-1280206.568,-4716804.403,4086665.484
            {
                // Try SD, then LFS
                if (getFileLineSD(stationCoordinateECEFFileName, index, stationInfo, sizeof(stationInfo)) ==
                    true) // fileName, lineNumber, array, arraySize
                {
                }
                else if (getFileLineLFS(stationCoordinateECEFFileName, index, stationInfo, sizeof(stationInfo)) ==
                        true) // fileName, lineNumber, array, arraySize
                {
                }
                else
                {
                    // We could not find this line
                    break;
                }
            }

            trim(stationInfo); // Remove trailing whitespace

            systemPrintf("%d)%s %s %s\r\n",
                        numCoords + 1,
                        numCoords < 9 ? " " : "",
                        numCoords == selectedCoords ? "->" : "  ",
                        stationInfo
                    );
            numCoords++;
        }

        systemPrintln("c) Copy Selected Coordinates for Editing");
        systemPrintln("d) Delete Selected Coordinates");
        systemPrintln("s) Save Selected Coordinates into Fixed Base");
        systemPrintln();

        if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
        {
            systemPrintf("%d)    Latitude:       %.8lf\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 1,
                        latitude);
            systemPrintf("%d)    Longitude:      %.8lf\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 2,
                        longitude);
            systemPrintf("%d) %s HAE Mark:       %.4lfm\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 3,
                        enteredHaeMark ? "->" : "  ",
                        haeMark);
            systemPrintf("%d) %s HAE APC:        %.4lfm\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 4,
                        enteredHaeMark ? "  " : "->",
                        haeApc);
            systemPrintf("%d)    Antenna Height: %.1lfmm\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 5,
                        antennaHeight_mm);
            systemPrintf("%d)    Antenna PC:     %.1lfmm\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 6,
                        antennaPhaseCenter_mm);
        }
        else
        {
            systemPrintf("%d)    ECEF X: %.4lf\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 1,
                        ecefx);
            systemPrintf("%d)    ECEF Y: %.4lf\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 2,
                        ecefy);
            systemPrintf("%d)    ECEF Z: %.4lf\r\n",
                        COMMON_COORDINATES_MAX_STATIONS + 3,
                        ecefz);
        }
        systemPrintf("n)     Name: %s %s\r\n",
                     settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC ? "        " : "",
                     name.c_str());
        systemPrintln("a) Add These Coordinates");
        systemPrintf("l) Load %s From GNSS\r\n",
                    settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC ? "LLh" : "ECEF");

        systemPrintln();

        systemPrintln("x) Exit");

        byte incoming = getUserInputCharacterNumber();

        if ((incoming > 0) && (incoming <= numCoords))
            selectedCoords = incoming - 1;
        else if ((incoming >= (COMMON_COORDINATES_MAX_STATIONS + 1))
                 && (incoming <= (COMMON_COORDINATES_MAX_STATIONS + 6))
                 && (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC))
        {
            if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 1))
            {
                systemPrintln("Enter the Latitude in degrees");
                systemPrintln("(ex: 40.090335429, 40 05.4201257, 40-05.4201257, 4005.4201257, 40 05 25.207544, etc):");
                char userEntry[50];
                if (getUserInputString(userEntry, sizeof(userEntry)) == INPUT_RESPONSE_VALID)
                {
                    double fixedLat = 0.0;
                    // Identify which type of method they used
                    CoordinateInputType latCoordinateInputType =
                        coordinateIdentifyInputType(userEntry, &fixedLat);
                    if ((latCoordinateInputType != COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) && (fixedLat >= -90.0) &&
                        (fixedLat <= 90.0))
                        latitude = fixedLat;
                    else
                        systemPrintln("Invalid latitude. Must be -90 to 90 degrees.");
                }
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 2))
            {
                systemPrintln("Enter the Longitude in degrees");
                systemPrintln("(ex: -105.184774720, -105 11.0864832, -105-11.0864832, -105 11 05.188992, etc):");
                char userEntry[50];
                if (getUserInputString(userEntry, sizeof(userEntry)) == INPUT_RESPONSE_VALID)
                {
                    double fixedLong = 0.0;
                    // Identify which type of method they used
                    CoordinateInputType longCoordinateInputType =
                        coordinateIdentifyInputType(userEntry, &fixedLong);
                    if ((longCoordinateInputType != COORDINATE_INPUT_TYPE_INVALID_UNKNOWN) && (fixedLong >= -180.0) &&
                        (fixedLong <= 180.0))
                        longitude = fixedLong;
                    else
                        systemPrintln("Invalid longitude. Must be -180 to 180 degrees.");
                }
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 3))
            {
                systemPrintln("Enter the Height Above Ellipsoid of the mark.");
                systemPrintln("This is the coordinate or altitude of the mark or monument on the ground.");
                systemPrint("(ex: 1560.089): ");
                double fixedAltitude;
                if (getUserInputDouble(&fixedAltitude) == INPUT_RESPONSE_VALID)
                {
                    haeMark = fixedAltitude;
                    haeApc = fixedAltitude + ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                    enteredHaeMark = true;
                }
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 4))
            {
                systemPrintln("Enter the Height Above Ellipsoid of the Antenna Phase Center.");
                systemPrintln("This is the sum of the antenna height, phase center, and mark height.");
                systemPrint("(ex: 1561.889): ");
                double fixedAltitude;
                if (getUserInputDouble(&fixedAltitude) == INPUT_RESPONSE_VALID)
                {
                    haeApc = fixedAltitude;
                    haeMark = fixedAltitude - ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                    enteredHaeMark = false;
                }
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 5))
            {
                systemPrintln("Enter the Antenna Height in mm.");
                systemPrint("This is the length of the prism pole and any included extensions. No additional ARP should be included.");
                systemPrint("(ex: 1800.0): ");
                double height;
                if (getUserInputDouble(&height) == INPUT_RESPONSE_VALID)
                {
                    // Same limits as menuBase(). settings.antennaHeight_mm is int16_t.
                    if (fabs(height) <= commonCoordsMaxAntennaHeight_mm)
                    {
                        antennaHeight_mm = height;
                        // Keep the HAE values consistent with the new antenna height
                        if (enteredHaeMark)
                            haeApc = haeMark + ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                        else
                            haeMark = haeApc - ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                    }
                    else
                        systemPrintf("Invalid antenna height. Must be -%0.0f to %0.0fmm.\r\n",
                                     commonCoordsMaxAntennaHeight_mm, commonCoordsMaxAntennaHeight_mm);
                }
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 6))
            {
                systemPrintln("Enter the Antenna Phase Center in mm.");
                systemPrintln("APC is the distance from the base of the antenna to the antenna phase center.");
                systemPrintln(
                    "This is usually printed on the side of the antenna and is calculated during antenna calibration.");

                char apcPrompt[300];
                snprintf(apcPrompt, sizeof(apcPrompt),
                         "Common APCs: EVK=%.1f, Facet FP=%.1f, Facet mosaic=%.1f, Postcard=%.1f, Torch/X2=%.1f\r\n",
                         getProductHousingPropertiesFromVariant(RTK_EVK)->antennaPhaseCenter_mm,
                         getProductHousingPropertiesFromVariant(RTK_FACET_FP)->antennaPhaseCenter_mm,
                         getProductHousingPropertiesFromVariant(RTK_FACET_MOSAIC)->antennaPhaseCenter_mm,
                         getProductHousingPropertiesFromVariant(RTK_POSTCARD)->antennaPhaseCenter_mm,
                         getProductHousingPropertiesFromVariant(RTK_TORCH)->antennaPhaseCenter_mm);

                if (getNewSetting((const char *)&apcPrompt[0], -commonCoordsMaxAntennaPhaseCenter_mm,
                                  commonCoordsMaxAntennaPhaseCenter_mm, &antennaPhaseCenter_mm) == INPUT_RESPONSE_VALID)
                {
                    // antennaPhaseCenter_mm was modified. Keep the HAE values consistent with it.
                    if (enteredHaeMark)
                        haeApc = haeMark + ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                    else
                        haeMark = haeApc - ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                }
            }
        }
        else if ((incoming >= (COMMON_COORDINATES_MAX_STATIONS + 1))
                 && (incoming <= (COMMON_COORDINATES_MAX_STATIONS + 3))
                 && (settings.fixedBaseCoordinateType != COORD_TYPE_GEODETIC))
        {
            if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 1))
            {
                systemPrintln("Enter the ECEF X coordinate in meters. (ex: -1280206.568):");
                double ecef;
                if (getUserInputDouble(&ecef) == INPUT_RESPONSE_VALID)
                    ecefx = ecef;
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 2))
            {
                systemPrintln("Enter the ECEF Y coordinate in meters. (ex: -4716804.403):");
                double ecef;
                if (getUserInputDouble(&ecef) == INPUT_RESPONSE_VALID)
                    ecefy = ecef;
            }
            else if (incoming == (COMMON_COORDINATES_MAX_STATIONS + 3))
            {
                systemPrintln("Enter the ECEF Z coordinate in meters. (ex: 4086665.484):");
                double ecef;
                if (getUserInputDouble(&ecef) == INPUT_RESPONSE_VALID)
                    ecefz = ecef;
            }
        }
        else if (incoming == 'n')
        {
            systemPrintln("Enter the name for these coordinates:");
            char coordsName[50];
            if ((getUserInputString(coordsName, sizeof(coordsName)) == INPUT_RESPONSE_VALID)
                && (strlen(coordsName) > 0)
                && (strstr(coordsName, " ") == nullptr)
                && (strstr(coordsName, ",") == nullptr)) // No spaces or commas
            {
                name = String(coordsName);
            }
        }
        else if (incoming == 'a')
        {
            char newCoords[100];
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                snprintf(newCoords, sizeof(newCoords), "%s,%.8lf,%.8lf,%.4lf,%.4lf,%.4lf",
                         name.c_str(),
                         latitude,
                         longitude,
                         haeMark,
                         antennaHeight_mm / 1000.0,
                         antennaPhaseCenter_mm / 1000.0);
                recordLineToSD(stationCoordinateGeodeticFileName, newCoords);
                recordLineToLFS(stationCoordinateGeodeticFileName, newCoords);
            }
            else
            {
                snprintf(newCoords, sizeof(newCoords), "%s,%.4lf,%.4lf,%.4lf",
                         name.c_str(),
                         ecefx,
                         ecefy,
                         ecefz);
                recordLineToSD(stationCoordinateECEFFileName, newCoords);
                recordLineToLFS(stationCoordinateECEFFileName, newCoords);
            }
        }
        else if (incoming == 'c')
        {
            char newCoords[100];
            char *ptr = newCoords;
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                double lat;
                double lon;
                double alt;
                double height;
                double apc;
                char baseName[100];
                if (commonCoordsReadLine(stationCoordinateGeodeticFileName, selectedCoords, newCoords,
                                         sizeof(newCoords)) == false)
                    systemPrintln("No coordinates selected");
                else if ((sscanf(ptr, "%[^,],%lf,%lf,%lf,%lf,%lf", baseName, &lat, &lon, &alt, &height, &apc) == 6) &&
                         commonCoordsGeodeticValid(lat, lon, height, apc))
                {
                    latitude = lat;
                    longitude = lon;
                    haeMark = alt;
                    antennaHeight_mm = height * 1000.0;
                    antennaPhaseCenter_mm = apc * 1000.0;
                    haeApc = haeMark + ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                    name = String(baseName);
                }
            }
            else
            {
                double x;
                double y;
                double z;
                char baseName[100];
                if (commonCoordsReadLine(stationCoordinateECEFFileName, selectedCoords, newCoords, sizeof(newCoords)) ==
                    false)
                    systemPrintln("No coordinates selected");
                else if (sscanf(ptr, "%[^,],%lf,%lf,%lf", baseName, &x, &y, &z) == 4)
                {
                    ecefx = x;
                    ecefy = y;
                    ecefz = z;
                    name = String(baseName);
                }
            }
        }
        else if (incoming == 'd')
        {
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                removeLineFromSD(stationCoordinateGeodeticFileName, selectedCoords);
                removeLineFromLFS(stationCoordinateGeodeticFileName, selectedCoords);
            }
            else
            {
                removeLineFromSD(stationCoordinateECEFFileName, selectedCoords);
                removeLineFromLFS(stationCoordinateECEFFileName, selectedCoords);
            }

            if (selectedCoords > 0)
                selectedCoords -= 1;
        }
        else if (incoming == 'l')
        {
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                latitude = gnss->getLatitude();
                longitude = gnss->getLongitude();
                haeApc = gnss->getAltitude();
                haeMark = haeApc - ((antennaHeight_mm + antennaPhaseCenter_mm) / 1000.0);
                enteredHaeMark = false;
            }
            else
            {
                double newx;
                double newy;
                double newz;
                geodeticToEcef(gnss->getLatitude(), gnss->getLongitude(), gnss->getAltitude(), &newx, &newy, &newz);
                ecefx = newx;
                ecefy = newy;
                ecefz = newz;
            }
        }
        else if (incoming == 's')
        {
            char newCoords[100];
            char *ptr = newCoords;
            if (settings.fixedBaseCoordinateType == COORD_TYPE_GEODETIC)
            {
                double lat;
                double lon;
                double alt;
                double height;
                double apc;
                char baseName[100];
                if (commonCoordsReadLine(stationCoordinateGeodeticFileName, selectedCoords, newCoords,
                                         sizeof(newCoords)) == false)
                    systemPrintln("No coordinates selected");
                else if ((sscanf(ptr, "%[^,],%lf,%lf,%lf,%lf,%lf", baseName, &lat, &lon, &alt, &height, &apc) == 6) &&
                         commonCoordsGeodeticValid(lat, lon, height, apc))
                {
                    settings.fixedLat = lat;
                    settings.fixedLong = lon;
                    settings.fixedAltitude = alt;
                    settings.antennaHeight_mm = height * 1000.0;
                    settings.antennaPhaseCenter_mm = apc * 1000.0;
                    recordSystemSettings();
                    retVal = true; // New coords need to be applied
                }
            }
            else
            {
                double x;
                double y;
                double z;
                char baseName[100];
                if (commonCoordsReadLine(stationCoordinateECEFFileName, selectedCoords, newCoords, sizeof(newCoords)) ==
                    false)
                    systemPrintln("No coordinates selected");
                else if (sscanf(ptr, "%[^,],%lf,%lf,%lf", baseName, &x, &y, &z) == 4)
                {
                    settings.fixedEcefX = x;
                    settings.fixedEcefY = y;
                    settings.fixedEcefZ = z;
                    recordSystemSettings();
                    retVal = true; // New coords need to be applied
                }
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

    clearBuffer(); // Empty buffer of any newline chars

    return retVal;
}

#endif  // COMPILE_MENU_BASE
