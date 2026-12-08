/*------------------------------------------------------------------------------
menuGeoid.ino

  Custom geoid separation (undulation)

  Each receiver reports the height above mean sea level (orthometric height) as the
  ellipsoidal height minus the geoid separation. By default the receiver takes the
  separation from its built-in, low resolution geoid model. A user may instead set
  the separation for their location in one of three ways:
    * Enter it manually
    * Look it up in the GEOID18 lookup table stored in flash (GeoidGrid.h, no internet needed)
    * Look it up online from the US National Geodetic Survey (NGS) geoid API
  The receiver is then configured to use that value.

  The lookup table is GEOID18 decimated to 5 arc-minutes: conterminous US, Puerto
  Rico and the US Virgin Islands. The NGS API covers the US and its territories:
    * GEOID18: conterminous US, Puerto Rico and the US Virgin Islands
    * GEOID12: Alaska, Hawaii, Guam, the Northern Mariana Islands and American Samoa

  The LG290P, mosaic-X5 and UM980 accept a custom geoid separation. The ZED-F9P and
  ZED-X20P have no such setting, so on those receivers the ESP32 replaces the
  separation in the GGA and GNS sentences, and adjusts their altitude to match, as
  the NMEA passes through (nmeaApplyGeoidSeparation). Other outputs (UBX, RTCM) are
  not changed.

  GEOID18 converts NAD83(2011) ellipsoidal heights to NAVD88. A position in another
  frame (PointPerfect, PPP and other ITRF / WGS84 solutions) gives an MSL height
  that differs from NAVD88 by the ellipsoidal height difference between the frames,
  about 1 to 2 m in the conterminous US.
------------------------------------------------------------------------------*/

//----------------------------------------
// Constants
//----------------------------------------

#define GEOID_LOOKUP_URL "https://geodesy.noaa.gov/api/geoid/ght"

// Largest separation accepted. The geoid is within about 110 m of the WGS84
// ellipsoid everywhere. The mosaic-X5 accepts -250 to 250 m.
#define GEOID_SEPARATION_MAX 200.0

//----------------------------------------
// Locals
//----------------------------------------

static uint8_t geoidLookupRequesters;       // GEOID_LOOKUP_* bits, zero when no lookup is requested
static bool geoidLookupWaitingForNetwork;   // The network consumer has been added
static uint32_t geoidLookupTimer;           // Time the lookup started waiting for the network
static double geoidLookupLatitude;          // Position captured when the lookup was requested
static double geoidLookupLongitude;

//----------------------------------------
// Determine if this platform's receiver accepts a custom geoid separation
//----------------------------------------
bool geoidSeparationSupported()
{
    return namedSettingAvailableOnPlatform("customGeoidSeparation");
}

//----------------------------------------
// Request a lookup of the geoid separation at the current position
// Inputs:
//   requester: GEOID_LOOKUP_SERIAL, GEOID_LOOKUP_CLI or GEOID_LOOKUP_WEB_CONFIG
// Outputs:
//   Returns nullptr when the lookup was started, otherwise the error text
//----------------------------------------
const char *geoidLookupRequest(uint8_t requester)
{
    if (geoidSeparationSupported() == false)
        return "Not Supported";

    if ((online.gnss == false) || (gnss == nullptr) || (gnss->isFixed() == false))
        return "No Fix";

    // The lookup needs a WiFi network to join, unless another network (Ethernet) is already up
    if ((wifiNetworkCount() == 0) && (networkHasInternet() == false))
        return "No WiFi";

    // Join a lookup already in progress
    if (geoidLookupRequesters == 0)
    {
        geoidLookupLatitude = gnss->getLatitude();
        geoidLookupLongitude = gnss->getLongitude();
    }
    geoidLookupRequesters |= requester;
    return nullptr;
}

//----------------------------------------
// Use a looked up geoid separation: save it and reconfigure the receiver
//----------------------------------------
void geoidSeparationUse(double separation)
{
    settings.customGeoidSeparation = separation;
    settings.enableCustomGeoidSeparation = true;
    gnssConfigure(GNSS_CONFIG_GEOID);
    recordSystemSettings();
}

//----------------------------------------
// Look up the geoid separation in the GEOID18 lookup table
// Inputs:
//   latitude, longitude: Position in degrees
//   separation: Address of the geoid separation in meters
// Outputs:
//   Returns the name of the grid used or nullptr if the position is outside the grids
//----------------------------------------
const char *geoidGridLookup(double latitude, double longitude, double *separation)
{
    for (int index = 0; index < (int)(sizeof(geoidGrids) / sizeof(geoidGrids[0])); index++)
    {
        const GEOID_GRID *grid = &geoidGrids[index];

        // Locate the position in the grid. Row 0 is the north edge, column 0 the west edge.
        double rowF = (grid->north - latitude) / grid->spacing;
        double colF = (longitude - grid->west) / grid->spacing;
        if ((rowF < 0) || (rowF > (grid->rows - 1)) || (colF < 0) || (colF > (grid->cols - 1)))
            continue;
        int row0 = (int)floor(rowF);
        int col0 = (int)floor(colF);
        double rowT = rowF - row0;
        double colT = colF - col0;

        // Catmull-Rom (bicubic) weights for the points at -1, 0, 1 and 2
        double rowW[4];
        double colW[4];
        geoidGridWeights(rowT, rowW);
        geoidGridWeights(colT, colW);

        // Columns needed, clamped to the grid edges
        int cols[4];
        for (int x = 0; x < 4; x++)
            cols[x] = constrain(col0 + x - 1, 0, grid->cols - 1);

        double sum = 0;
        for (int y = 0; y < 4; y++)
        {
            int16_t values[4];
            geoidGridRowValues(grid, constrain(row0 + y - 1, 0, grid->rows - 1), cols, values);
            for (int x = 0; x < 4; x++)
                sum += rowW[y] * colW[x] * values[x];
        }
        *separation = sum * grid->unit;
        return grid->name;
    }
    return nullptr;
}

//----------------------------------------
// Catmull-Rom interpolation weights
// Inputs:
//   t: Fraction of the way from point 0 to point 1
//   weights: Address of the weights for points -1, 0, 1 and 2
//----------------------------------------
void geoidGridWeights(double t, double *weights)
{
    double t2 = t * t;
    double t3 = t2 * t;
    weights[0] = (-t3 + 2 * t2 - t) / 2;
    weights[1] = (3 * t3 - 5 * t2 + 2) / 2;
    weights[2] = (-3 * t3 + 4 * t2 + t) / 2;
    weights[3] = (t3 - t2) / 2;
}

//----------------------------------------
// Decode values from one row of a grid. See Firmware/Tools/make_geoid_grid.py for the encoding.
// Inputs:
//   grid: Address of the grid
//   row: Row number
//   cols: Address of the four column numbers wanted
//   values: Address of the four values, in grid units
//----------------------------------------
void geoidGridRowValues(const GEOID_GRID *grid, int row, const int *cols, int16_t *values)
{
    const uint8_t *data = &grid->data[grid->rowOffsets[row]];
    int lastCol = max(cols[0], cols[3]);

    uint8_t k = data[0];
    int32_t value = (int16_t)(data[1] | (data[2] << 8));
    int32_t difference = (int16_t)(data[3] | (data[4] << 8));
    uint32_t bit = 5 * 8;

    for (int col = 0; col <= lastCol; col++)
    {
        if (col == 1)
            value += difference;
        else if (col > 1)
        {
            // Rice code: quotient in unary, then k bits of remainder
            uint32_t zigzag = 0;
            while ((data[bit >> 3] >> (7 - (bit & 7))) & 1)
            {
                zigzag++;
                bit++;
            }
            bit++;
            for (int x = 0; x < k; x++)
            {
                zigzag = (zigzag << 1) | ((data[bit >> 3] >> (7 - (bit & 7))) & 1);
                bit++;
            }

            // Second difference
            difference += (zigzag & 1) ? -(int32_t)((zigzag + 1) >> 1) : (int32_t)(zigzag >> 1);
            value += difference;
        }

        for (int x = 0; x < 4; x++)
            if (cols[x] == col)
                values[x] = value;
    }
}

//----------------------------------------
// Set the geoid separation from the lookup table at the current position
// Inputs:
//   separation: Address of the geoid separation in meters
// Outputs:
//   Returns nullptr when successful, otherwise the error text
//----------------------------------------
const char *geoidLookupInternal(double *separation)
{
    if (geoidSeparationSupported() == false)
        return "Not Supported";

    if ((online.gnss == false) || (gnss == nullptr) || (gnss->isFixed() == false))
        return "No Fix";

    double latitude = gnss->getLatitude();
    double longitude = gnss->getLongitude();
    const char *gridName = geoidGridLookup(latitude, longitude, separation);
    if (gridName == nullptr)
    {
        systemPrintf("Geoid separation lookup failed: %0.6f, %0.6f is outside the lookup table\r\n", latitude,
                     longitude);
        return "Outside Coverage";
    }

    systemPrintf("Geoid separation at %0.6f, %0.6f: %0.4f m (%s lookup table, 99%% within %d cm, %d cm worst case)\r\n",
                 latitude, longitude, *separation, gridName, GEOID_GRID_P99_CM, GEOID_GRID_WORST_CASE_CM);
    geoidSeparationUse(*separation);
    return nullptr;
}

//----------------------------------------
// Report the end of a lookup to each requester
// Inputs:
//   errorText: nullptr on success, otherwise the error to report
//   separation: Geoid separation in meters when successful
//----------------------------------------
void geoidLookupReport(const char *errorText, double separation)
{
    char value[40];

    if (errorText == nullptr)
    {
        geoidSeparationUse(separation);

        if (geoidLookupRequesters & GEOID_LOOKUP_CLI)
        {
            snprintf(value, sizeof(value), "%0.4f", separation);
            commandSendValueResponse("SPGET", "customGeoidSeparation", value);
        }
        if (geoidLookupRequesters & GEOID_LOOKUP_WEB_CONFIG)
        {
            snprintf(value, sizeof(value), "geoidLookupResult,%0.4f,", separation);
            webServerSendString(value);
        }
    }
    else
    {
        systemPrintf("Geoid separation lookup failed: %s\r\n", errorText);

        if (geoidLookupRequesters & GEOID_LOOKUP_CLI)
            commandSendExecuteErrorResponse("SPEXE", "LOOKUPGEOID", errorText);
        if (geoidLookupRequesters & GEOID_LOOKUP_WEB_CONFIG)
        {
            snprintf(value, sizeof(value), "geoidLookupError,%s,", errorText);
            webServerSendString(value);
        }
    }

    // Done with this lookup
    if (geoidLookupWaitingForNetwork)
        networkConsumerRemove(NETCONSUMER_GEOID_LOOKUP, NETWORK_ANY, __FILE__, __LINE__);
    geoidLookupWaitingForNetwork = false;
    geoidLookupRequesters = 0;
}

//----------------------------------------
// Find a value in the API response
// Inputs:
//   response: Text of the API response
//   name: Name of the value, including the quotes and colon, ie: "geoidHeight":
// Outputs:
//   Returns a pointer to the value or nullptr if not found
//----------------------------------------
const char *geoidLookupFindValue(const char *response, const char *name)
{
    const char *value = strstr(response, name);
    if (value == nullptr)
        return nullptr;
    value += strlen(name);
    while (*value == ' ')
        value++;
    return value;
}

#ifdef COMPILE_NETWORK

//----------------------------------------
// Get the geoid separation from the NGS API
// Inputs:
//   latitude, longitude: Position in degrees
//   model: Value for the API's model parameter, nullptr for its default (GEOID18)
//   separation: Address of the geoid separation in meters
// Outputs:
//   Returns nullptr when successful, otherwise the error text
//----------------------------------------
const char *geoidLookupFetch(double latitude, double longitude, const char *model, double *separation)
{
    // The API reply is JSON with chunked transfer encoding:
    //   {"geoidModel": "GEOID18", ..., "units": "m", "geoidHeight": -24.369, "error": 0.03}
    // Outside of the model's area the reply is {}. GEOID12 replies hold "error": NaN, which is not
    // valid JSON, so the values are located by name rather than with a JSON parser.
    char url[120];
    snprintf(url, sizeof(url), "%s?lat=%0.6f&lon=%0.6f%s%s", GEOID_LOOKUP_URL, latitude, longitude,
             model ? "&model=" : "", model ? model : "");
    if (settings.debugFirmwareUpdate)
        systemPrintf("Geoid lookup URL: %s\r\n", url);

    NetworkClientSecure secureClient;
    secureClient.setTimeout(10000);       // milliseconds: TCP connect + socket read/write
    secureClient.setHandshakeTimeout(15); // seconds: TLS handshake
    secureClient.setCACert(getCertFromUrl(url));

    HTTPClient https;
    if (https.begin(secureClient, url) == false)
        return "No Server";
    https.setTimeout(10000);

    int httpResponseCode = https.GET();
    if (httpResponseCode != HTTP_CODE_OK)
    {
        systemPrintf("Geoid lookup server response %d: %s\r\n", httpResponseCode,
                     https.errorToString(httpResponseCode).c_str());
        https.end();
        return "No Server";
    }

    String response = https.getString();
    https.end();
    if (settings.debugFirmwareUpdate)
        systemPrintf("Geoid lookup response: %s\r\n", response.c_str());

    // Get the separation
    const char *value = geoidLookupFindValue(response.c_str(), "\"geoidHeight\":");
    if (value == nullptr)
        return "Outside Coverage";
    char *end;
    double height = strtod(value, &end);
    if ((end == value) || (height < -GEOID_SEPARATION_MAX) || (height > GEOID_SEPARATION_MAX))
        return "Bad Response";
    *separation = height;

    // Display the model name
    char modelName[16];
    modelName[0] = 0;
    value = geoidLookupFindValue(response.c_str(), "\"geoidModel\":");
    if (value && (*value == '"'))
    {
        value++;
        int length = 0;
        while ((length < (int)sizeof(modelName) - 1) && value[length] && (value[length] != '"'))
        {
            modelName[length] = value[length];
            length++;
        }
        modelName[length] = 0;
    }
    systemPrintf("Geoid separation at %0.6f, %0.6f: %0.4f m (%s)\r\n", latitude, longitude, height,
                 modelName[0] ? modelName : "NGS");
    return nullptr;
}

#endif // COMPILE_NETWORK

//----------------------------------------
// Perform a requested geoid separation lookup, called from loop()
//----------------------------------------
void geoidLookupUpdate()
{
    if (geoidLookupRequesters == 0)
        return;

#ifdef COMPILE_NETWORK
    // Start the network if necessary
    if (geoidLookupWaitingForNetwork == false)
    {
        if (networkHasInternet())
            systemPrintln("Looking up the geoid separation at NGS");
        else
            systemPrintln("Connecting to WiFi to look up the geoid separation at NGS");
        networkConsumerAdd(NETCONSUMER_GEOID_LOOKUP, NETWORK_ANY, __FILE__, __LINE__);
        geoidLookupWaitingForNetwork = true;
        geoidLookupTimer = millis();
        return;
    }

    // Wait for the network
    if (networkConsumerIsConnected(NETCONSUMER_GEOID_LOOKUP) == false)
    {
        if ((millis() - geoidLookupTimer) > settings.wifiConnectTimeoutMs)
            geoidLookupReport("No Internet", 0);
        return;
    }
    networkUserAdd(NETCONSUMER_GEOID_LOOKUP, __FILE__, __LINE__);

    // Try GEOID18 first, then GEOID12 for Alaska, Hawaii and the Pacific territories
    double separation = 0;
    const char *errorText = geoidLookupFetch(geoidLookupLatitude, geoidLookupLongitude, nullptr, &separation);
    if (errorText && (strcmp(errorText, "Outside Coverage") == 0))
        errorText = geoidLookupFetch(geoidLookupLatitude, geoidLookupLongitude, "12", &separation);
    geoidLookupReport(errorText, separation);
#else  // COMPILE_NETWORK
    geoidLookupReport("No Internet", 0);
#endif // COMPILE_NETWORK
}

//----------------------------------------
// Serial menu for the geoid separation
//----------------------------------------
void menuGeoid()
{
    bool feet = (settings.measurementScale == MEASUREMENT_UNITS_FEET_INCHES);
    double scale = feet ? FEET_IN_A_METER : 1.0;
    char text[32];

    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Geoid Separation");
        systemPrintln("Height above mean sea level is the ellipsoidal height minus the geoid separation. When disabled, "
                      "the GNSS receiver uses its built-in geoid model.");
        systemPrintf("Current geoid separation: %s\r\n", geoidSeparationText(text, sizeof(text)));
        systemPrintf("1) Look up the exact value online (NGS, US only, requires WiFi): %s\r\n",
                     (geoidLookupRequesters & GEOID_LOOKUP_SERIAL) ? "Requested" : "Not Requested");
        systemPrintf("2) Look up the value in the lookup table (GEOID18, CONUS, PR, VI; within %d cm for 99%% of "
                     "locations)\r\n",
                     GEOID_GRID_P99_CM);
        systemPrintln("3) Enter a custom geoid separation");
        if (settings.enableCustomGeoidSeparation)
            systemPrintln("4) Disable the geoid separation (use the GNSS receiver's built-in model)");
        systemPrintln("x) Exit");

        int incoming = getUserInputNumber(); // Returns EXIT, TIMEOUT, or long

        if (incoming == 1)
        {
            if (geoidLookupRequesters & GEOID_LOOKUP_SERIAL)
            {
                // Cancel the request if the lookup has not started yet
                if (geoidLookupWaitingForNetwork == false)
                    geoidLookupRequesters &= ~GEOID_LOOKUP_SERIAL;
            }
            else
            {
                const char *errorText = geoidLookupRequest(GEOID_LOOKUP_SERIAL);
                if (errorText == nullptr)
                    systemPrintln("The lookup runs once the menus are closed. The result is printed here.");
                else if (strcmp(errorText, "No WiFi") == 0)
                    systemPrintln("Lookup not possible: no WiFi network is set. Add one in the WiFi menu.");
                else if (strcmp(errorText, "No Fix") == 0)
                    systemPrintln("Lookup not possible: the GNSS receiver has no position fix.");
                else
                    systemPrintf("Lookup not possible: %s\r\n", errorText);
            }
        }
        else if (incoming == 2)
        {
            double separation;
            const char *errorText = geoidLookupInternal(&separation);
            if (errorText == nullptr)
                ; // The lookup printed the result and requested the receiver configuration
            else if (strcmp(errorText, "No Fix") == 0)
                systemPrintln("Lookup not possible: the GNSS receiver has no position fix.");
            else if (strcmp(errorText, "Outside Coverage") == 0)
                systemPrintln("Lookup not possible: this position is outside the lookup table. Look up the exact "
                              "value online or enter a custom separation.");
            else
                systemPrintf("Lookup not possible: %s\r\n", errorText);
        }
        else if (incoming == 3)
        {
            double separation = settings.customGeoidSeparation * scale;
            char prompt[48];
            snprintf(prompt, sizeof(prompt), "Enter the geoid separation in %s", feet ? "feet" : "meters");
            if (getNewSetting(prompt, -GEOID_SEPARATION_MAX * scale, GEOID_SEPARATION_MAX * scale, &separation) ==
                INPUT_RESPONSE_VALID)
            {
                settings.customGeoidSeparation = separation / scale;
                settings.enableCustomGeoidSeparation = true;
                gnssConfigure(GNSS_CONFIG_GEOID);
            }
        }
        else if ((incoming == 4) && settings.enableCustomGeoidSeparation)
        {
            settings.enableCustomGeoidSeparation = false;
            gnssConfigure(GNSS_CONFIG_GEOID);
        }
        else if (incoming == INPUT_RESPONSE_GETNUMBER_EXIT)
            break;
        else if (incoming == INPUT_RESPONSE_GETNUMBER_TIMEOUT)
            break;
        else
            printUnknown(incoming);
    }

    if (geoidLookupRequesters & GEOID_LOOKUP_SERIAL)
        systemPrintln("The online geoid separation lookup starts when the menus are closed.");

    clearBuffer(); // Empty buffer of any newline chars
}

//----------------------------------------
// Describe the geoid separation in use, in the user's units
// Inputs:
//   text: Buffer to receive the description
//   length: Size of the buffer in bytes
// Outputs:
//   Returns text: "Disabled" or the separation, ie: "-16.3850 m"
//----------------------------------------
const char *geoidSeparationText(char *text, size_t length)
{
    if (settings.enableCustomGeoidSeparation == false)
        snprintf(text, length, "Disabled");
    else if (settings.measurementScale == MEASUREMENT_UNITS_FEET_INCHES)
        snprintf(text, length, "%0.3f ft", settings.customGeoidSeparation * FEET_IN_A_METER);
    else
        snprintf(text, length, "%0.4f m", settings.customGeoidSeparation);
    return text;
}

//----------------------------------------
// Locate a field in an NMEA sentence
// Inputs:
//   sentence: NMEA sentence
//   length: Number of bytes in the sentence
//   field: Field number, 0 is the talker and sentence name
//   start: Address to receive the offset of the first character of the field
//   stop: Address to receive the offset of the comma or asterisk following the field
// Outputs:
//   Returns true if the field was found
//----------------------------------------
bool geoidNmeaFindField(const char *sentence, int length, int field, int *start, int *stop)
{
    int count = 0;
    int fieldStart = 0;
    for (int offset = 0; offset < length; offset++)
    {
        if ((sentence[offset] == ',') || (sentence[offset] == '*'))
        {
            if (count == field)
            {
                *start = fieldStart;
                *stop = offset;
                return true;
            }
            if (sentence[offset] == '*')
                break;
            count++;
            fieldStart = offset + 1;
        }
    }
    return false;
}

//----------------------------------------
// Count the digits after the decimal point
//----------------------------------------
int geoidNmeaDecimals(const char *field, int length)
{
    for (int offset = 0; offset < length; offset++)
        if (field[offset] == '.')
            return length - offset - 1;
    return 0;
}

//----------------------------------------
// Replace the geoid separation in a GGA or GNS sentence and adjust the altitude to match
// Used on receivers that have no geoid separation setting (ZED-F9P, ZED-X20P). Called from
// processUart1Message in gnssReadTask before the sentence is used or sent anywhere.
//   altitude (MSL) = ellipsoidal height - separation
//   new altitude = altitude + receiver's separation - custom separation
// Inputs:
//   parse: Address of the parser state holding the NMEA sentence
//----------------------------------------
void nmeaApplyGeoidSeparation(SEMP_PARSE_STATE *parse)
{
    if (geoidNmeaRewrite == false)
        return;

    char *sentence = (char *)parse->buffer;
    int length = parse->length;
    if ((length < 10) || (sentence[0] != '$'))
        return;

    // GGA: altitude in field 9, separation in field 11. GNS: altitude in 9, separation in 10.
    int separationField;
    if (strncmp(&sentence[3], "GGA,", 4) == 0)
        separationField = 11;
    else if (strncmp(&sentence[3], "GNS,", 4) == 0)
        separationField = 10;
    else
        return;

    int altitudeStart;
    int altitudeStop;
    int separationStart;
    int separationStop;
    int checksumStart;
    if ((geoidNmeaFindField(sentence, length, 9, &altitudeStart, &altitudeStop) == false) ||
        (geoidNmeaFindField(sentence, length, separationField, &separationStart, &separationStop) == false))
        return;
    char *asterisk = (char *)memchr(sentence, '*', length);
    if (asterisk == nullptr)
        return;
    checksumStart = asterisk - sentence;

    // Leave sentences without a position alone
    if ((altitudeStop == altitudeStart) || (separationStop == separationStart))
        return;

    double altitude = strtod(&sentence[altitudeStart], nullptr);
    double receiverSeparation = strtod(&sentence[separationStart], nullptr);
    double separation = geoidNmeaSeparation;
    altitude += receiverSeparation - separation;

    // Keep the receiver's altitude resolution, and at least as much for the separation
    int altitudeDecimals = geoidNmeaDecimals(&sentence[altitudeStart], altitudeStop - altitudeStart);
    int separationDecimals = geoidNmeaDecimals(&sentence[separationStart], separationStop - separationStart);
    if (separationDecimals < altitudeDecimals)
        separationDecimals = altitudeDecimals;
    if (separationDecimals > 4)
        separationDecimals = 4;

    // Build the new sentence: everything up to the altitude, the new altitude, the fields between,
    // the new separation and the rest up to the asterisk
    char newSentence[200];
    if ((size_t)length >= sizeof(newSentence) - 24)
        return;
    memcpy(newSentence, sentence, altitudeStart);
    int newLength = altitudeStart;
    newLength += snprintf(&newSentence[newLength], sizeof(newSentence) - newLength, "%0.*f", altitudeDecimals,
                          altitude);
    memcpy(&newSentence[newLength], &sentence[altitudeStop], separationStart - altitudeStop);
    newLength += separationStart - altitudeStop;
    newLength += snprintf(&newSentence[newLength], sizeof(newSentence) - newLength, "%0.*f", separationDecimals,
                          separation);
    memcpy(&newSentence[newLength], &sentence[separationStop], checksumStart - separationStop);
    newLength += checksumStart - separationStop;

    // Add the checksum: XOR of the characters between $ and *
    uint8_t checksum = 0;
    for (int offset = 1; offset < newLength; offset++)
        checksum ^= newSentence[offset];
    newLength += snprintf(&newSentence[newLength], sizeof(newSentence) - newLength, "*%02X\r\n", checksum);

    // Replace the sentence, keeping the zero termination
    if ((size_t)newLength >= parse->bufferLength)
        return;
    memcpy(sentence, newSentence, newLength);
    sentence[newLength] = 0;
    parse->length = newLength;
}
