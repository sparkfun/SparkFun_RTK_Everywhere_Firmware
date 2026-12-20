/*------------------------------------------------------------------------------
TiltCal.ino

  Tilt geometry calibration

  Measures where the antenna phase center sits relative to the pole tip and to the IMU, so the
  CLUB_VECTOR and LEVER_ARM sent to the tilt IMU can be checked or replaced with measured values.

  The user holds the pole tip on a fixed mark (a survey nail or a divot) with RTK Fix and:

    1. Static poses: holds the pole still, plumb (3 times) and leaning at 15, 30 and 45 degrees in
       8 directions. Every pose that fills a new angle and direction is recorded. With the tip fixed,
       the antenna phase center moves on a sphere around the tip. A least-squares fit of the averaged
       GNSS antenna positions against the IMU attitude gives the tip-to-antenna vector in the IMU frame.

    2. Twist: spins the pole back and forth about its own axis, held near plumb.

    3. Rock: sweeps the pole back and forth in different directions, tip still on the mark.

       The raw accelerometer and gyro data from steps 2 and 3 locate the IMU origin relative to the tip
       (centripetal and tangential acceleration). The IMU-to-antenna lever arm is the difference.

  Audio guides the user so no screen or laptop is needed in the field:

    Ticks, low and slow   Approaching an angle that still needs a pose
    Ticks, high and fast  At the angle: hold the pole still
    Slow high ticks       Holding: recording the pose
    Rising chime          Pose recorded, move to another angle or direction
    Falling notes         Moved too early: pose dropped, hold again
    Low double beep       Already have this angle and direction: lean another way
    Long low beep         Waiting: no RTK Fix or no IMU data (see the console)
    Arpeggio              Step finished
    Three short beeps     Twist the pole about its axis
    Two long beeps        Rock the pole back and forth
    Fanfare               Session complete

  Everything is written to LittleFS as a CSV file (/tiltcal_NN.csv), sent to the console from the menu
  and processed by Firmware/Tools/TiltCal/tiltcal_analyze.py. The unit also runs the vertical fit
  itself at the end of the static poses and prints the measured tip-to-antenna vector.

  Row types in the CSV file:
    H,key,value                                         Header: firmware, IMU, settings
    G,ms,tod,lat,lon,alt,hAcc,fixType,carrSoln,siv      GNSS antenna position, every epoch
    N,ms,imuTs,lat,lon,alt,roll,pitch,heading,status    IMU NAVI frame (tip position, attitude in radians)
    M,ms,imuTs,ax,ay,az,gx,gy,gz                        IMU MEMS frame (g, rad/s), IMU sensor frame
    P,...                                               Averaged static pose (see tiltCalCapturePose)
    E,ms,step,text                                      Event
    R,ms,key,value                                      Result of the on-unit fit
------------------------------------------------------------------------------*/

#ifdef COMPILE_IM19_IMU

//----------------------------------------
// Constants
//----------------------------------------

static const float tiltCalBandDeg[] = {15.0, 30.0, 45.0}; // Lean angles to record
#define TILT_CAL_BANDS (sizeof(tiltCalBandDeg) / sizeof(tiltCalBandDeg[0]))
#define TILT_CAL_SECTORS 8 // Lean directions, 45 degrees apart
#define TILT_CAL_PLUMB_POSES 3
#define TILT_CAL_MAX_POSES (TILT_CAL_PLUMB_POSES + (TILT_CAL_BANDS * TILT_CAL_SECTORS))

const float tiltCalZoneDeg = 3.0;           // A pose is recorded within this many degrees of a band
const float tiltCalGuideDeg = 8.0;          // Guidance ticks start this far from a band
const float tiltCalPlumbDeg = 1.5;          // Plumb pose window
const float tiltCalPlumbGuideDeg = 6.0;     // Guidance ticks toward plumb start here
const float tiltCalPlumbRearmDeg = 6.0;     // Lean past this between plumb poses
const float tiltCalStillRadS = 0.06;        // Smoothed gyro rate below which the pole counts as still
const float tiltCalMovingRadS = 0.12;       // Smoothed gyro rate that ends a hold
const uint32_t tiltCalStillMs = 500;        // Still this long before a hold starts
const uint32_t tiltCalHoldMs = 5000;        // Length of a hold
const uint8_t tiltCalHoldMinEpochs = 3;     // GNSS epochs needed in a hold
const float tiltCalHoldDriftDeg = 1.5;      // Allowed attitude drift during a hold
const float tiltCalMaxHorizontalAccuracy = 0.03; // Meters
const uint16_t tiltCalTwistSamples = 1000;  // MEMS samples spinning faster than tiltCalTwistRadS
const float tiltCalTwistRadS = 1.5;
const float tiltCalTwistMaxDeg = 20.0;      // Twist near plumb
const uint16_t tiltCalRockSamples = 600;    // MEMS samples per horizontal axis faster than tiltCalRockRadS
const float tiltCalRockRadS = 0.8;
const float tiltCalRockMaxDeg = 50.0;
const uint32_t tiltCalStaticLogMs = 200;    // NAVI and MEMS rows at 5Hz outside the twist and rock steps
const uint32_t tiltCalMinFreeBytes = 2000000; // LittleFS space needed to start a session
const uint32_t tiltCalStopFreeBytes = 64 * 1024; // Stop logging below this

#define TILT_CAL_RING_SIZE (64 * 1024) // Log lines waiting for the writer task
#define TILT_CAL_WRITE_CHUNK 4096

const char *tiltCalAutoStartFileName = "/tiltCalAutoStart.txt";
const char *tiltCalFilePrefix = "tiltcal_";

//----------------------------------------
// Session state
//----------------------------------------

enum
{
    TILT_CAL_OFF = 0,
    TILT_CAL_WAITING, // Waiting for the IMU and RTK Fix before the first pose
    TILT_CAL_STATIC,  // Recording static poses
    TILT_CAL_TWIST,
    TILT_CAL_ROCK,
};
static uint8_t tiltCalState = TILT_CAL_OFF;
static const char *tiltCalStateName[] = {"Off", "Waiting", "Static poses", "Twist", "Rock"};

static bool tiltCalAutoStartChecked;
static bool tiltCalHeaderWritten;
static char tiltCalFileName[32];
static unsigned long tiltCalStartMs;

// Recorded poses
typedef struct
{
    float bandDeg; // 0 for plumb
    uint8_t sector;
    double altitude;  // Averaged GNSS antenna altitude (m, ellipsoid)
    float up[3];      // Averaged up direction in the IMU frame
    double tipAltitude; // Averaged IMU tip altitude
    bool tipValid;      // IMU was compensating during the hold
} TiltCalPose;
static TiltCalPose *tiltCalPoses;
static uint8_t tiltCalPoseCount;
static uint8_t tiltCalPlumbCount;
static bool tiltCalPlumbArmed;
static bool tiltCalBins[TILT_CAL_BANDS][TILT_CAL_SECTORS];

// Latest attitude and motion
static float tiltCalGravity[3];  // Gravity direction in the IMU frame
static float tiltCalTiltDeg;     // Pole angle from vertical
static uint8_t tiltCalSector;    // Lean direction
static float tiltCalGyroRate;    // Smoothed gyro rate magnitude, rad/s
static unsigned long tiltCalStillSinceMs;
static float tiltCalLatestGyro[3];

// Frame detection: the library keeps only the latest frame of each type. A frame is new when its timestamp or
// readings change: consecutive frames never match in every value, since the sensors are noisy.
static double tiltCalLastNaviTs;
static float tiltCalLastNaviRoll;
static float tiltCalLastNaviPitch;
static double tiltCalLastMemsTs;
static float tiltCalLastMemsAccelX;
static float tiltCalLastMemsGyroZ;
static unsigned long tiltCalLastNaviLogMs;
static unsigned long tiltCalLastMemsLogMs;
static uint32_t tiltCalNaviFrames;
static uint32_t tiltCalMemsFrames;

// GNSS epochs
static double tiltCalLastGnssTod = -1;
static bool tiltCalGnssNewEpoch;

// Hold in progress
static bool tiltCalHolding;
static unsigned long tiltCalHoldStartMs;
static float tiltCalHoldBandDeg;
static uint8_t tiltCalHoldSector;
static float tiltCalHoldStartGravity[3];
static double tiltCalHoldRefAlt;
static double tiltCalHoldRefLat;
static double tiltCalHoldRefLon;
static double tiltCalSumLat, tiltCalSumLon, tiltCalSumAlt, tiltCalSumAlt2;
static uint16_t tiltCalHoldEpochs;
static double tiltCalSumGravity[3];
static double tiltCalSumHeadingSin, tiltCalSumHeadingCos;
static double tiltCalSumTipLat, tiltCalSumTipLon, tiltCalSumTipAlt;
static uint16_t tiltCalHoldNavi;
static double tiltCalSumAccel[3], tiltCalSumGyro[3];
static uint16_t tiltCalHoldMems;

// Dynamic steps
static uint16_t tiltCalTwistCount;
static uint16_t tiltCalRockCountX;
static uint16_t tiltCalRockCountY;
static uint8_t tiltCalProgressStep;
static unsigned long tiltCalLastMotionCountMs;

// Sounds
static unsigned long tiltCalLastTickMs;
static unsigned long tiltCalLastPromptMs;
static unsigned long tiltCalLastWaitPrintMs;
static unsigned long tiltCalLastSpaceCheckMs;

// Log writer: loop() fills a ring buffer, a low priority task writes it to LittleFS
static uint8_t *tiltCalRing;
static volatile uint32_t tiltCalRingHead; // Total bytes added
static volatile uint32_t tiltCalRingTail; // Total bytes written
static volatile bool tiltCalWriterStop;
static volatile bool tiltCalWriterRunning;
static volatile uint32_t tiltCalWriteErrors;
static uint32_t tiltCalRingOverflows;
static File tiltCalFile;
static bool tiltCalLogFull;

//----------------------------------------
// Log writer
//----------------------------------------

// Write the ring buffer to the file. Runs until tiltCalWriterStop is set and the buffer is empty.
static void tiltCalWriterTask(void *parameter)
{
    unsigned long lastWriteMs = millis();
    unsigned long lastFlushMs = millis();

    while (true)
    {
        uint32_t used = tiltCalRingHead - tiltCalRingTail;
        bool stopping = tiltCalWriterStop;

        if ((used >= TILT_CAL_WRITE_CHUNK) || ((used > 0) && (stopping || ((millis() - lastWriteMs) > 1000))))
        {
            uint32_t position = tiltCalRingTail % TILT_CAL_RING_SIZE;
            uint32_t length = used;
            if (length > (TILT_CAL_RING_SIZE - position))
                length = TILT_CAL_RING_SIZE - position; // Up to the end of the ring, the rest next pass
            if (length > TILT_CAL_WRITE_CHUNK)
                length = TILT_CAL_WRITE_CHUNK;

            if (tiltCalFile.write(&tiltCalRing[position], length) != length)
                tiltCalWriteErrors++;

            __sync_synchronize(); // Finish reading the data before releasing the space
            tiltCalRingTail += length;
            lastWriteMs = millis();
            continue;
        }

        // Commit to flash every few seconds so a power loss keeps most of the session
        if ((millis() - lastFlushMs) > 5000)
        {
            tiltCalFile.flush();
            lastFlushMs = millis();
        }

        if (stopping && (used == 0))
            break;

        vTaskDelay(pdMS_TO_TICKS(20));
    }

    tiltCalFile.close();
    tiltCalWriterRunning = false;
    vTaskDelete(nullptr);
}

// Add a line to the log. Called only from loop().
static void tiltCalLog(const char *format, ...)
{
    if ((tiltCalRing == nullptr) || tiltCalLogFull)
        return;

    char line[300];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    if (length <= 0)
        return;
    if (length > (int)(sizeof(line) - 2))
        length = sizeof(line) - 2;
    line[length++] = '\n';

    uint32_t used = tiltCalRingHead - tiltCalRingTail;
    if ((TILT_CAL_RING_SIZE - used) < (uint32_t)length)
    {
        tiltCalRingOverflows++;
        return;
    }

    uint32_t position = tiltCalRingHead % TILT_CAL_RING_SIZE;
    uint32_t first = TILT_CAL_RING_SIZE - position;
    if (first > (uint32_t)length)
        first = length;
    memcpy(&tiltCalRing[position], line, first);
    if (first < (uint32_t)length)
        memcpy(tiltCalRing, &line[first], length - first);

    __sync_synchronize(); // Finish writing the data before publishing it
    tiltCalRingHead += length;
}

// Start the writer task on a new session file
static bool tiltCalLogOpen()
{
    // Find an unused file name
    tiltCalFileName[0] = '\0';
    for (int x = 1; x < 100; x++)
    {
        char name[sizeof(tiltCalFileName)];
        snprintf(name, sizeof(name), "/%s%02d.csv", tiltCalFilePrefix, x);
        if (LittleFS.exists(name) == false)
        {
            strncpy(tiltCalFileName, name, sizeof(tiltCalFileName));
            break;
        }
    }
    if (tiltCalFileName[0] == '\0')
    {
        systemPrintln("Tilt calibration: 99 session files exist. Delete some from the menu.");
        return false;
    }

    tiltCalRing = (uint8_t *)rtkMalloc(TILT_CAL_RING_SIZE, "Tilt calibration log");
    if (tiltCalRing == nullptr)
    {
        systemPrintln("Tilt calibration: no memory for the log buffer");
        return false;
    }

    tiltCalFile = LittleFS.open(tiltCalFileName, FILE_WRITE);
    if (!tiltCalFile)
    {
        systemPrintf("Tilt calibration: failed to create %s\r\n", tiltCalFileName);
        rtkFree(tiltCalRing, "Tilt calibration log");
        tiltCalRing = nullptr;
        return false;
    }

    tiltCalRingHead = 0;
    tiltCalRingTail = 0;
    tiltCalRingOverflows = 0;
    tiltCalWriteErrors = 0;
    tiltCalLogFull = false;
    tiltCalWriterStop = false;
    tiltCalWriterRunning = true;

    if (xTaskCreate(tiltCalWriterTask, "TiltCalLog", 4096, nullptr, 1, nullptr) != pdPASS)
    {
        tiltCalWriterRunning = false;
        tiltCalFile.close();
        rtkFree(tiltCalRing, "Tilt calibration log");
        tiltCalRing = nullptr;
        systemPrintln("Tilt calibration: failed to start the log task");
        return false;
    }
    return true;
}

// Write what is waiting and close the file
static void tiltCalLogClose()
{
    if (tiltCalRing == nullptr)
        return;

    tiltCalWriterStop = true;
    unsigned long startMs = millis();
    while (tiltCalWriterRunning && ((millis() - startMs) < 10000))
        delay(10);

    if (tiltCalWriterRunning)
        systemPrintln("Tilt calibration: log task did not finish");
    else
    {
        rtkFree(tiltCalRing, "Tilt calibration log");
        tiltCalRing = nullptr;
    }

    if (tiltCalRingOverflows || tiltCalWriteErrors)
        systemPrintf("Tilt calibration: %lu log lines dropped, %lu write errors\r\n", tiltCalRingOverflows,
                     (unsigned long)tiltCalWriteErrors);
}

//----------------------------------------
// Attitude helpers
//----------------------------------------

// Update the pole angle and lean direction from the latest NAVI roll and pitch
static void tiltCalAttitudeUpdate()
{
    float roll = tiltSensor->getNaviRollAngle();
    float pitch = tiltSensor->getNaviPitchAngle();
    tiltCalGravity[0] = -sin(pitch);
    tiltCalGravity[1] = sin(roll) * cos(pitch);
    tiltCalGravity[2] = cos(roll) * cos(pitch);

    // Either end of Z may point down the pole (see tiltGetPoleAngle)
    float cosAngle = fabs(tiltCalGravity[2]);
    if (cosAngle > 1.0)
        cosAngle = 1.0;
    tiltCalTiltDeg = acos(cosAngle) * RAD_TO_DEG;

    // Lean direction in the IMU frame: sector 0 is +X, sector 2 is +Y
    float azimuth = atan2(tiltCalGravity[1], tiltCalGravity[0]) * RAD_TO_DEG;
    if (azimuth < 0)
        azimuth += 360.0;
    tiltCalSector = ((int)((azimuth + (360.0 / TILT_CAL_SECTORS / 2)) / (360.0 / TILT_CAL_SECTORS))) %
                    TILT_CAL_SECTORS;
}

// Angle in degrees between two unit vectors
static float tiltCalAngleBetween(const float *a, const float *b)
{
    float dot = (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
    if (dot > 1.0)
        dot = 1.0;
    if (dot < -1.0)
        dot = -1.0;
    return (acos(dot) * RAD_TO_DEG);
}

//----------------------------------------
// Frame parsing
//----------------------------------------

// Handle a new NAVI frame
static void tiltCalNaviFrame()
{
    tiltCalNaviFrames++;
    tiltCalAttitudeUpdate();

    bool fullRate = (tiltCalState == TILT_CAL_TWIST) || (tiltCalState == TILT_CAL_ROCK);
    if (tiltCalHeaderWritten && (fullRate || ((millis() - tiltCalLastNaviLogMs) >= tiltCalStaticLogMs)))
    {
        tiltCalLastNaviLogMs = millis();
        tiltCalLog("N,%lu,%0.3f,%0.10f,%0.10f,%0.4f,%0.6f,%0.6f,%0.6f,0x%08lX", millis(),
                   tiltSensor->getNaviTimestamp(), tiltSensor->getNaviLatitude(), tiltSensor->getNaviLongitude(),
                   tiltSensor->getNaviAltitude(), tiltSensor->getNaviRollAngle(), tiltSensor->getNaviPitchAngle(),
                   tiltSensor->getNaviHeading(), (unsigned long)tiltSensor->getNaviStatus());
    }

    if (tiltCalHolding)
    {
        for (int x = 0; x < 3; x++)
            tiltCalSumGravity[x] += tiltCalGravity[x];
        float heading = tiltSensor->getNaviHeading();
        tiltCalSumHeadingSin += sin(heading);
        tiltCalSumHeadingCos += cos(heading);
        tiltCalSumTipLat += tiltSensor->getNaviLatitude() - tiltCalHoldRefLat;
        tiltCalSumTipLon += tiltSensor->getNaviLongitude() - tiltCalHoldRefLon;
        tiltCalSumTipAlt += tiltSensor->getNaviAltitude() - tiltCalHoldRefAlt;
        tiltCalHoldNavi++;
    }
}

// Handle a new MEMS frame
static void tiltCalMemsFrame()
{
    tiltCalMemsFrames++;

    IM19_MEMS_data_t mems;
    if (tiltSensor->getMems(mems) == false)
        return;

    tiltCalLatestGyro[0] = mems.gyroX;
    tiltCalLatestGyro[1] = mems.gyroY;
    tiltCalLatestGyro[2] = mems.gyroZ;

    // Smooth the gyro rate over about 0.2 seconds at 100Hz
    float rate = sqrt((mems.gyroX * mems.gyroX) + (mems.gyroY * mems.gyroY) + (mems.gyroZ * mems.gyroZ));
    tiltCalGyroRate += (rate - tiltCalGyroRate) * 0.05;
    if (tiltCalGyroRate > tiltCalStillRadS)
        tiltCalStillSinceMs = 0;
    else if (tiltCalStillSinceMs == 0)
        tiltCalStillSinceMs = millis();

    bool fullRate = (tiltCalState == TILT_CAL_TWIST) || (tiltCalState == TILT_CAL_ROCK);
    if (tiltCalHeaderWritten && (fullRate || ((millis() - tiltCalLastMemsLogMs) >= tiltCalStaticLogMs)))
    {
        tiltCalLastMemsLogMs = millis();
        tiltCalLog("M,%lu,%0.3f,%0.6f,%0.6f,%0.6f,%0.6f,%0.6f,%0.6f", millis(), mems.timestamp, mems.accelX,
                   mems.accelY, mems.accelZ, mems.gyroX, mems.gyroY, mems.gyroZ);
    }

    if (tiltCalHolding)
    {
        tiltCalSumAccel[0] += mems.accelX;
        tiltCalSumAccel[1] += mems.accelY;
        tiltCalSumAccel[2] += mems.accelZ;
        tiltCalSumGyro[0] += mems.gyroX;
        tiltCalSumGyro[1] += mems.gyroY;
        tiltCalSumGyro[2] += mems.gyroZ;
        tiltCalHoldMems++;
    }

    // Motion counts for the twist and rock steps. The IMU Z axis runs along the pole.
    if ((tiltCalState == TILT_CAL_TWIST) && (tiltCalTiltDeg < tiltCalTwistMaxDeg) &&
        (fabs(mems.gyroZ) > tiltCalTwistRadS))
    {
        if (tiltCalTwistCount < 0xFFFF)
            tiltCalTwistCount++;
        tiltCalLastMotionCountMs = millis();
    }
    else if ((tiltCalState == TILT_CAL_ROCK) && (tiltCalTiltDeg < tiltCalRockMaxDeg))
    {
        if ((fabs(mems.gyroX) > tiltCalRockRadS) && (tiltCalRockCountX < 0xFFFF))
        {
            tiltCalRockCountX++;
            tiltCalLastMotionCountMs = millis();
        }
        if ((fabs(mems.gyroY) > tiltCalRockRadS) && (tiltCalRockCountY < 0xFFFF))
        {
            tiltCalRockCountY++;
            tiltCalLastMotionCountMs = millis();
        }
    }
}

// Replaces tiltSensor->update() in tiltUpdate(). During a session every frame is handled, not only the latest.
void tiltCalParse()
{
    if (tiltCalState == TILT_CAL_OFF)
    {
        tiltSensor->update();
        return;
    }

    while (tiltSensor->serialAvailable())
    {
        tiltSensor->updateOnce(); // One byte

        // Check for a completed frame of either type
        double naviTs = tiltSensor->getNaviTimestamp();
        float roll = tiltSensor->getNaviRollAngle();
        float pitch = tiltSensor->getNaviPitchAngle();
        if ((naviTs != tiltCalLastNaviTs) || (roll != tiltCalLastNaviRoll) || (pitch != tiltCalLastNaviPitch))
        {
            tiltCalLastNaviTs = naviTs;
            tiltCalLastNaviRoll = roll;
            tiltCalLastNaviPitch = pitch;
            tiltCalNaviFrame();
        }

        double memsTs = tiltSensor->getMemsTimestamp();
        float accelX = tiltSensor->getMemsAccelX();
        float gyroZ = tiltSensor->getMemsGyroZ();
        if ((memsTs != tiltCalLastMemsTs) || (accelX != tiltCalLastMemsAccelX) || (gyroZ != tiltCalLastMemsGyroZ))
        {
            tiltCalLastMemsTs = memsTs;
            tiltCalLastMemsAccelX = accelX;
            tiltCalLastMemsGyroZ = gyroZ;
            tiltCalMemsFrame();
        }
    }
}

//----------------------------------------
// GNSS
//----------------------------------------

// Log each new GNSS epoch and add it to a hold
static void tiltCalGnssUpdate()
{
    tiltCalGnssNewEpoch = false;
    if ((gnss == nullptr) || (online.gnss == false))
        return;

    double tod = (gnss->getHour() * 3600.0) + (gnss->getMinute() * 60.0) + gnss->getSecond() +
                 (gnss->getMillisecond() / 100.0);
    if (tod == tiltCalLastGnssTod)
        return;
    tiltCalLastGnssTod = tod;
    tiltCalGnssNewEpoch = true;

    double latitude = gnss->getLatitude();
    double longitude = gnss->getLongitude();
    double altitude = gnss->getAltitude();

    if (tiltCalHeaderWritten)
        tiltCalLog("G,%lu,%0.2f,%0.10f,%0.10f,%0.4f,%0.4f,%d,%d,%d", millis(), tod, latitude, longitude, altitude,
                   gnss->getHorizontalAccuracy(), gnss->getFixType(), gnss->getCarrierSolution(),
                   gnss->getSatellitesInView());

    if (tiltCalHolding)
    {
        double deltaAlt = altitude - tiltCalHoldRefAlt;
        tiltCalSumLat += latitude - tiltCalHoldRefLat;
        tiltCalSumLon += longitude - tiltCalHoldRefLon;
        tiltCalSumAlt += deltaAlt;
        tiltCalSumAlt2 += deltaAlt * deltaAlt;
        tiltCalHoldEpochs++;
    }
}

// Return nullptr when ready to record, else the reason
static const char *tiltCalNotReadyReason()
{
    if ((online.imu_im19 == false) || (tiltSensor == nullptr))
        return "tilt IMU is not online";
    if (tiltSensor->getNaviAge() > 500)
        return "no IMU attitude (NAVI) data";
    if (tiltSensor->getMemsAge() > 500)
        return "no raw IMU (MEMS) data";
    if ((gnss == nullptr) || (online.gnss == false))
        return "GNSS is not online";
    if (gnss->isRTKFix() == false)
        return "waiting for RTK Fix";
    if (gnss->getHorizontalAccuracy() > tiltCalMaxHorizontalAccuracy)
        return "horizontal accuracy is above 30mm";
    return nullptr;
}

//----------------------------------------
// Header
//----------------------------------------

static void tiltCalWriteHeader()
{
    char version[40];
    espFirmwareVersionGet(version, sizeof(version), true);

    tiltCalLog("H,format,tiltcal 1");
    tiltCalLog("H,firmware,%s", version);
    tiltCalLog("H,productVariant,%d", productVariant);
    tiltCalLog("H,imuFirmware,%s", imuFirmwareVersionStr);
    tiltCalLog("H,installAngle,%s", variantHousingProperties->installAngle);
    tiltCalLog("H,leverArm,%s", variantHousingProperties->leverArm);
    tiltCalLog("H,antennaHeight_mm,%d", settings.antennaHeight_mm);
    tiltCalLog("H,antennaPhaseCenter_mm,%0.2f", settings.antennaPhaseCenter_mm);
    tiltCalLog("H,clubVector,CLUB_VECTOR=0,0,%0.3f",
               (settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0);
    tiltCalLog("H,enableTiltCompensation,%d", settings.enableTiltCompensation);
    tiltCalLog("H,gnssRate_s,%0.3f", gnss->getRateS());
    tiltCalLog("H,bandsDeg,%0.0f/%0.0f/%0.0f", tiltCalBandDeg[0], tiltCalBandDeg[1], tiltCalBandDeg[2]);
    tiltCalLog("H,sectors,%d", TILT_CAL_SECTORS);
    tiltCalLog("H,holdMs,%lu", tiltCalHoldMs);
    tiltCalLog("H,columns,G,ms,tod,lat,lon,alt,hAcc,fixType,carrSoln,siv");
    tiltCalLog("H,columns,N,ms,imuTs,lat,lon,alt,roll,pitch,heading,status");
    tiltCalLog("H,columns,M,ms,imuTs,ax,ay,az,gx,gy,gz");
    tiltCalLog("H,columns,P,ms,index,bandDeg,sector,tiltDeg,nGnss,lat,lon,alt,altStd,gravX,gravY,gravZ,heading,"
               "headingValid,nNavi,tipLat,tipLon,tipAlt,tipValid,nMems,ax,ay,az,wx,wy,wz");
    tiltCalHeaderWritten = true;
}

//----------------------------------------
// Static poses
//----------------------------------------

static void tiltCalHoldStart(float bandDeg, uint8_t sector)
{
    tiltCalHolding = true;
    tiltCalHoldStartMs = millis();
    tiltCalHoldBandDeg = bandDeg;
    tiltCalHoldSector = sector;
    memcpy(tiltCalHoldStartGravity, tiltCalGravity, sizeof(tiltCalGravity));

    // Sums are kept relative to the current position to hold precision in doubles
    tiltCalHoldRefLat = gnss->getLatitude();
    tiltCalHoldRefLon = gnss->getLongitude();
    tiltCalHoldRefAlt = gnss->getAltitude();
    tiltCalSumLat = tiltCalSumLon = tiltCalSumAlt = tiltCalSumAlt2 = 0;
    tiltCalHoldEpochs = 0;
    for (int x = 0; x < 3; x++)
    {
        tiltCalSumGravity[x] = 0;
        tiltCalSumAccel[x] = 0;
        tiltCalSumGyro[x] = 0;
    }
    tiltCalSumHeadingSin = tiltCalSumHeadingCos = 0;
    tiltCalSumTipLat = tiltCalSumTipLon = tiltCalSumTipAlt = 0;
    tiltCalHoldNavi = 0;
    tiltCalHoldMems = 0;

    tiltCalLog("E,%lu,static,hold start %0.0f deg sector %d", millis(), bandDeg, sector);
    beepPlay(BEEP_CAL_TICK_HOLD, true);
    tiltCalLastTickMs = millis();
}

static void tiltCalHoldAbort(const char *reason)
{
    tiltCalHolding = false;
    tiltCalStillSinceMs = 0; // Wait for the pole to settle again
    tiltCalLog("E,%lu,static,hold dropped: %s", millis(), reason);
    systemPrintf("Tilt calibration: pose dropped, %s\r\n", reason);
    beepPlay(BEEP_CAL_LOST, true);
    tiltCalLastTickMs = millis();
}

// Average the hold, record the pose and mark its bin
static void tiltCalCapturePose()
{
    tiltCalHolding = false;

    TiltCalPose *pose = &tiltCalPoses[tiltCalPoseCount];
    double epochs = tiltCalHoldEpochs;
    double meanAlt = tiltCalSumAlt / epochs;
    double altVariance = (tiltCalSumAlt2 / epochs) - (meanAlt * meanAlt);
    double latitude = tiltCalHoldRefLat + (tiltCalSumLat / epochs);
    double longitude = tiltCalHoldRefLon + (tiltCalSumLon / epochs);

    // Average gravity direction, normalized
    double norm = sqrt((tiltCalSumGravity[0] * tiltCalSumGravity[0]) + (tiltCalSumGravity[1] * tiltCalSumGravity[1]) +
                       (tiltCalSumGravity[2] * tiltCalSumGravity[2]));
    float gravity[3];
    for (int x = 0; x < 3; x++)
        gravity[x] = tiltCalSumGravity[x] / norm;
    float cosAngle = fabs(gravity[2]);
    float tiltDeg = acos(cosAngle > 1.0 ? 1.0 : cosAngle) * RAD_TO_DEG;

    double navi = tiltCalHoldNavi;
    double mems = (tiltCalHoldMems > 0) ? tiltCalHoldMems : 1;
    double heading = atan2(tiltCalSumHeadingSin, tiltCalSumHeadingCos);
    bool headingValid = tiltSensor->isHeadingValid();
    bool tipValid = tiltSensor->isCorrectingAnyFix() && (tiltCalHoldNavi > 0);
    if (navi == 0)
        navi = 1;
    double tipLat = tiltCalHoldRefLat + (tiltCalSumTipLat / navi);
    double tipLon = tiltCalHoldRefLon + (tiltCalSumTipLon / navi);
    double tipAlt = tiltCalHoldRefAlt + (tiltCalSumTipAlt / navi);

    pose->bandDeg = tiltCalHoldBandDeg;
    pose->sector = tiltCalHoldSector;
    pose->altitude = tiltCalHoldRefAlt + meanAlt;
    for (int x = 0; x < 3; x++)
        pose->up[x] = -gravity[x];
    pose->tipAltitude = tipAlt;
    pose->tipValid = tipValid;

    tiltCalLog("P,%lu,%d,%0.0f,%d,%0.3f,%d,%0.10f,%0.10f,%0.4f,%0.4f,%0.6f,%0.6f,%0.6f,%0.6f,%d,%d,%0.10f,%0.10f,%0.4f,"
               "%d,%d,%0.6f,%0.6f,%0.6f,%0.6f,%0.6f,%0.6f",
               millis(), tiltCalPoseCount, pose->bandDeg, pose->sector, tiltDeg, tiltCalHoldEpochs, latitude,
               longitude, pose->altitude, sqrt(altVariance > 0 ? altVariance : 0), gravity[0], gravity[1], gravity[2],
               heading, headingValid, tiltCalHoldNavi, tipLat, tipLon, tipAlt, tipValid, tiltCalHoldMems,
               tiltCalSumAccel[0] / mems, tiltCalSumAccel[1] / mems, tiltCalSumAccel[2] / mems,
               tiltCalSumGyro[0] / mems, tiltCalSumGyro[1] / mems, tiltCalSumGyro[2] / mems);

    tiltCalPoseCount++;
    if (pose->bandDeg == 0)
    {
        tiltCalPlumbCount++;
        tiltCalPlumbArmed = false; // Lean away before the next plumb pose
    }
    else
    {
        for (int band = 0; band < TILT_CAL_BANDS; band++)
            if (tiltCalBandDeg[band] == pose->bandDeg)
                tiltCalBins[band][pose->sector] = true;
    }

    char poseName[32];
    if (pose->bandDeg == 0)
        snprintf(poseName, sizeof(poseName), "plumb");
    else
        snprintf(poseName, sizeof(poseName), "%0.0f deg sector %d", pose->bandDeg, pose->sector);
    systemPrintf("Tilt calibration: pose %d of %d recorded (%s, measured %0.1f deg, %d GNSS epochs)\r\n",
                 tiltCalPoseCount, TILT_CAL_MAX_POSES, poseName, tiltDeg, tiltCalHoldEpochs);
    beepPlay(BEEP_CAL_CAPTURED, true);
    tiltCalLastTickMs = millis();
}

// Print the poses still needed
static void tiltCalPrintRemaining()
{
    systemPrintf("Tilt calibration: %d of %d poses. Plumb %d of %d.", tiltCalPoseCount, TILT_CAL_MAX_POSES,
                 tiltCalPlumbCount, TILT_CAL_PLUMB_POSES);
    for (int band = 0; band < TILT_CAL_BANDS; band++)
    {
        systemPrintf(" %0.0f deg sectors needed:", tiltCalBandDeg[band]);
        bool any = false;
        for (int sector = 0; sector < TILT_CAL_SECTORS; sector++)
            if (tiltCalBins[band][sector] == false)
            {
                systemPrintf(" %d", sector);
                any = true;
            }
        if (any == false)
            systemPrint(" none");
        systemPrint(".");
    }
    systemPrintln();
}

// Solve a small linear system in place (Gaussian elimination, partial pivoting). Returns false if singular.
static bool tiltCalSolve4(double a[4][4], double b[4], double x[4])
{
    const int n = 4;
    for (int col = 0; col < n; col++)
    {
        int pivot = col;
        for (int row = col + 1; row < n; row++)
            if (fabs(a[row][col]) > fabs(a[pivot][col]))
                pivot = row;
        if (fabs(a[pivot][col]) < 1e-12)
            return false;
        if (pivot != col)
        {
            for (int k = 0; k < n; k++)
            {
                double t = a[col][k];
                a[col][k] = a[pivot][k];
                a[pivot][k] = t;
            }
            double t = b[col];
            b[col] = b[pivot];
            b[pivot] = t;
        }
        for (int row = col + 1; row < n; row++)
        {
            double factor = a[row][col] / a[col][col];
            for (int k = col; k < n; k++)
                a[row][k] -= factor * a[col][k];
            b[row] -= factor * b[col];
        }
    }
    for (int row = n - 1; row >= 0; row--)
    {
        double sum = b[row];
        for (int k = row + 1; k < n; k++)
            sum -= a[row][k] * x[k];
        x[row] = sum / a[row][row];
    }
    return true;
}

// Fit the antenna heights to the attitudes: altitude_i = tipAltitude + up_i . r, where r runs from the tip to the
// antenna phase center in the IMU frame. Needs no heading. Print and log the result.
static void tiltCalFitVertical()
{
    if (tiltCalPoseCount < 6)
    {
        systemPrintln("Tilt calibration: too few poses to fit");
        return;
    }

    double ata[4][4] = {0};
    double atb[4] = {0};
    double reference = tiltCalPoses[0].altitude;
    for (int i = 0; i < tiltCalPoseCount; i++)
    {
        double row[4] = {1.0, tiltCalPoses[i].up[0], tiltCalPoses[i].up[1], tiltCalPoses[i].up[2]};
        double h = tiltCalPoses[i].altitude - reference;
        for (int j = 0; j < 4; j++)
        {
            for (int k = 0; k < 4; k++)
                ata[j][k] += row[j] * row[k];
            atb[j] += row[j] * h;
        }
    }

    double x[4];
    if (tiltCalSolve4(ata, atb, x) == false)
    {
        systemPrintln("Tilt calibration: fit failed, the poses do not cover enough directions");
        tiltCalLog("R,%lu,fit,failed", millis());
        return;
    }

    double tipAltitude = reference + x[0];
    double r[3] = {x[1], x[2], x[3]};
    double length = sqrt((r[0] * r[0]) + (r[1] * r[1]) + (r[2] * r[2]));

    double sumSquares = 0;
    for (int i = 0; i < tiltCalPoseCount; i++)
    {
        const float *u = tiltCalPoses[i].up;
        double predicted = tipAltitude + (u[0] * r[0]) + (u[1] * r[1]) + (u[2] * r[2]);
        double residual = tiltCalPoses[i].altitude - predicted;
        sumSquares += residual * residual;
    }
    double rms = sqrt(sumSquares / tiltCalPoseCount);

    double configured = (settings.antennaHeight_mm + settings.antennaPhaseCenter_mm) / 1000.0;

    systemPrintln();
    systemPrintln("Tilt calibration: vertical fit of the static poses");
    systemPrintf("  Tip to antenna phase center, IMU frame: %0.4f, %0.4f, %0.4f m (length %0.4f m)\r\n", r[0], r[1],
                 r[2], length);
    systemPrintf("  Measured club vector:   CLUB_VECTOR=%0.4f,%0.4f,%0.4f\r\n", -r[0], -r[1], -r[2]);
    systemPrintf("  Configured club vector: CLUB_VECTOR=0,0,%0.4f\r\n", configured);
    systemPrintf("  Length difference, measured - configured: %+0.1f mm\r\n", (length - configured) * 1000.0);
    systemPrintf("  Fit residual: %0.1f mm RMS over %d poses\r\n", rms * 1000.0, tiltCalPoseCount);

    tiltCalLog("R,%lu,tipToApc_m,%0.5f,%0.5f,%0.5f", millis(), r[0], r[1], r[2]);
    tiltCalLog("R,%lu,length_m,%0.5f", millis(), length);
    tiltCalLog("R,%lu,configuredLength_m,%0.5f", millis(), configured);
    tiltCalLog("R,%lu,tipAltitude_m,%0.4f", millis(), tipAltitude);
    tiltCalLog("R,%lu,residualRms_m,%0.5f", millis(), rms);

    // How high the IMU's own tip position reads, by lean angle
    for (int band = -1; band < (int)TILT_CAL_BANDS; band++)
    {
        float bandDeg = (band < 0) ? 0 : tiltCalBandDeg[band];
        double sum = 0;
        int count = 0;
        for (int i = 0; i < tiltCalPoseCount; i++)
            if ((tiltCalPoses[i].bandDeg == bandDeg) && tiltCalPoses[i].tipValid)
            {
                sum += tiltCalPoses[i].tipAltitude - tipAltitude;
                count++;
            }
        if (count == 0)
            continue;
        systemPrintf("  IMU tip height at %2.0f deg: %+0.1f mm vs the fitted tip (%d poses)\r\n", bandDeg,
                     sum / count * 1000.0, count);
        tiltCalLog("R,%lu,imuTipBias_%0.0fdeg_m,%0.5f,%d", millis(), bandDeg, sum / count, count);
    }
    systemPrintln("  The full fit, with heading and the lever arm, runs in tiltcal_analyze.py");
    systemPrintln();
}

// Guide the user to the poses still needed and record them
static void tiltCalStaticUpdate()
{
    // Lean past the plumb window between plumb poses
    if (tiltCalTiltDeg > tiltCalPlumbRearmDeg)
        tiltCalPlumbArmed = true;

    bool still = (tiltCalStillSinceMs != 0) && ((millis() - tiltCalStillSinceMs) >= tiltCalStillMs);

    if (tiltCalHolding)
    {
        float drift = tiltCalAngleBetween(tiltCalGravity, tiltCalHoldStartGravity);
        if (tiltCalGyroRate > tiltCalMovingRadS)
            tiltCalHoldAbort("the pole moved");
        else if (drift > tiltCalHoldDriftDeg)
            tiltCalHoldAbort("the pole angle changed");
        else if (gnss->isRTKFix() == false)
            tiltCalHoldAbort("RTK Fix lost");
        else if ((millis() - tiltCalHoldStartMs) >= tiltCalHoldMs)
        {
            if (tiltCalHoldEpochs >= tiltCalHoldMinEpochs)
                tiltCalCapturePose();
            else
                tiltCalHoldAbort("too few GNSS epochs");
        }
        else if ((millis() - tiltCalLastTickMs) >= 1000)
        {
            beepPlay(BEEP_CAL_TICK_HOLD);
            tiltCalLastTickMs = millis();
        }
        return;
    }

    // Find the nearest target and whether it is still needed
    float distance; // Degrees outside the capture window, 0 inside
    float guide;    // Guidance starts this far out
    float bandDeg;
    bool needed;
    if (tiltCalTiltDeg <= tiltCalPlumbGuideDeg)
    {
        bandDeg = 0;
        distance = max(0.0f, tiltCalTiltDeg - tiltCalPlumbDeg);
        guide = tiltCalPlumbGuideDeg - tiltCalPlumbDeg;
        needed = (tiltCalPlumbCount < TILT_CAL_PLUMB_POSES) && tiltCalPlumbArmed;
    }
    else
    {
        int nearest = 0;
        for (int band = 1; band < TILT_CAL_BANDS; band++)
            if (fabs(tiltCalTiltDeg - tiltCalBandDeg[band]) < fabs(tiltCalTiltDeg - tiltCalBandDeg[nearest]))
                nearest = band;
        bandDeg = tiltCalBandDeg[nearest];
        distance = max(0.0f, (float)fabs(tiltCalTiltDeg - bandDeg) - tiltCalZoneDeg);
        guide = tiltCalGuideDeg - tiltCalZoneDeg;
        needed = (tiltCalBins[nearest][tiltCalSector] == false);
    }

    if (beepIsBusy())
        return; // Let the current sound finish

    unsigned long sinceTick = millis() - tiltCalLastTickMs;

    if (distance == 0)
    {
        if (needed == false)
        {
            // Already have this one: lean another way
            if (sinceTick >= 2000)
            {
                beepPlay(BEEP_CAL_DUPLICATE);
                tiltCalLastTickMs = millis();
            }
        }
        else if (still)
            tiltCalHoldStart(bandDeg, (bandDeg == 0) ? 0 : tiltCalSector);
        else if (sinceTick >= 300)
        {
            beepPlay(BEEP_CAL_TICK_ZONE); // At the angle: hold still
            tiltCalLastTickMs = millis();
        }
    }
    else if (needed && (distance <= guide))
    {
        // Closer is faster and higher
        bool near = (distance <= (guide / 2));
        if (sinceTick >= (near ? 450UL : 800UL))
        {
            beepPlay(near ? BEEP_CAL_TICK_NEAR : BEEP_CAL_TICK_FAR);
            tiltCalLastTickMs = millis();
        }
    }
}

//----------------------------------------
// Session control
//----------------------------------------

// Return true while a session runs: tiltUpdate() keeps the IMU and its raw output on
bool tiltCalIsActive()
{
    return (tiltCalState != TILT_CAL_OFF);
}

// Start a session. Recording begins once the IMU is up and GNSS has RTK Fix.
bool tiltCalStart()
{
    if (tiltCalState != TILT_CAL_OFF)
    {
        systemPrintln("Tilt calibration: a session is already running");
        return false;
    }

    size_t freeBytes = LittleFS.totalBytes() - LittleFS.usedBytes();
    if (freeBytes < tiltCalMinFreeBytes)
    {
        systemPrintf("Tilt calibration: %d bytes free in LittleFS, %lu needed. Delete old sessions.\r\n", freeBytes,
                     tiltCalMinFreeBytes);
        return false;
    }

    if (tiltCalPoses == nullptr)
        tiltCalPoses = (TiltCalPose *)rtkMalloc(sizeof(TiltCalPose) * TILT_CAL_MAX_POSES, "Tilt calibration poses");
    if (tiltCalPoses == nullptr)
    {
        systemPrintln("Tilt calibration: no memory for the poses");
        return false;
    }

    if (tiltCalLogOpen() == false)
        return false;

    tiltCalPoseCount = 0;
    tiltCalPlumbCount = 0;
    tiltCalPlumbArmed = true;
    memset(tiltCalBins, 0, sizeof(tiltCalBins));
    tiltCalHolding = false;
    tiltCalHeaderWritten = false;
    tiltCalTwistCount = 0;
    tiltCalRockCountX = 0;
    tiltCalRockCountY = 0;
    tiltCalNaviFrames = 0;
    tiltCalMemsFrames = 0;
    tiltCalStillSinceMs = 0;
    tiltCalGyroRate = 1.0; // Start as moving
    tiltCalLastGnssTod = -1;
    tiltCalLastWaitPrintMs = 0;
    tiltCalStartMs = millis();
    tiltCalState = TILT_CAL_WAITING;

    systemPrintf("Tilt calibration: session started, logging to %s\r\n", tiltCalFileName);
    systemPrintln("Tilt calibration: put the pole tip on a fixed mark. Recording starts at RTK Fix.");
    return true;
}

// End the session and close the log
static void tiltCalFinish(bool complete)
{
    if (tiltCalState == TILT_CAL_OFF)
        return;

    tiltCalLog("E,%lu,%s,session %s. NAVI frames %lu, MEMS frames %lu, dropped lines %lu", millis(),
               tiltCalStateName[tiltCalState], complete ? "complete" : "stopped", tiltCalNaviFrames,
               tiltCalMemsFrames, tiltCalRingOverflows);
    tiltCalState = TILT_CAL_OFF;
    tiltCalHolding = false;
    tiltCalLogClose();

    if (complete)
    {
        // One session per auto-start request, so repeated power cycles don't fill LittleFS
        if (LittleFS.exists(tiltCalAutoStartFileName))
            LittleFS.remove(tiltCalAutoStartFileName);
        beepPlay(BEEP_CAL_COMPLETE, true);
        systemPrintf("Tilt calibration: session complete, saved to %s\r\n", tiltCalFileName);
        systemPrintln("Tilt calibration: pull it with Firmware/Tools/TiltCal/tiltcal_pull.py");
    }
    else
        systemPrintf("Tilt calibration: session stopped, partial data in %s\r\n", tiltCalFileName);
}

void tiltCalStop()
{
    tiltCalFinish(false);
}

// Move from the static poses to the motion steps
static void tiltCalStartTwist()
{
    tiltCalFitVertical();
    tiltCalLog("E,%lu,twist,start", millis());
    tiltCalState = TILT_CAL_TWIST;
    tiltCalTwistCount = 0;
    tiltCalProgressStep = 0;
    tiltCalLastPromptMs = 0;
    tiltCalLastMotionCountMs = 0;
    beepPlay(BEEP_CAL_STEP_DONE, true);
    systemPrintln("Tilt calibration: static poses done. Now hold the pole near plumb, tip on the mark, and twist it");
    systemPrintln("Tilt calibration: back and forth about its own axis, quickly, until the step-done sound");
}

// Called from tiltUpdate() on every loop
void tiltCalUpdate()
{
    // Auto-start once, at the first call after power on
    if (tiltCalAutoStartChecked == false)
    {
        tiltCalAutoStartChecked = true;
        if (online.fs && LittleFS.exists(tiltCalAutoStartFileName))
        {
            systemPrintln("Tilt calibration: auto-start is on");
            tiltCalStart();
        }
    }

    if (tiltCalState == TILT_CAL_OFF)
        return;

    tiltCalGnssUpdate();

    // Stop logging before LittleFS fills: settings must still save. usedBytes() walks the file system, so not
    // on every loop.
    if ((millis() - tiltCalLastSpaceCheckMs) >= 5000)
    {
        tiltCalLastSpaceCheckMs = millis();
        if ((LittleFS.totalBytes() - LittleFS.usedBytes()) < tiltCalStopFreeBytes)
            tiltCalLogFull = true;
    }
    if (tiltCalLogFull)
    {
        systemPrintln("Tilt calibration: LittleFS is nearly full, logging stopped");
        tiltCalFinish(false);
        return;
    }

    const char *notReady = tiltCalNotReadyReason();

    if (notReady != nullptr)
    {
        if (tiltCalHolding)
            tiltCalHoldAbort(notReady);

        if ((millis() - tiltCalLastWaitPrintMs) >= 5000)
        {
            tiltCalLastWaitPrintMs = millis();
            if (inMainMenu == false)
                systemPrintf("Tilt calibration: %s, %s\r\n", tiltCalStateName[tiltCalState], notReady);
            beepPlay(BEEP_CAL_WAITING);
        }
        return;
    }

    switch (tiltCalState)
    {
    case TILT_CAL_WAITING:
        tiltCalWriteHeader();
        tiltCalLog("E,%lu,static,start", millis());
        tiltCalState = TILT_CAL_STATIC;
        beepPlay(BEEP_CAL_STEP_DONE, true);
        systemPrintln("Tilt calibration: ready. Hold the pole plumb and still, then lean it to 15, 30 and 45 degrees");
        systemPrintln("Tilt calibration: in every direction. Follow the ticks; the chime means a pose was recorded.");
        break;

    case TILT_CAL_STATIC:
        tiltCalStaticUpdate();
        if (tiltCalPoseCount >= TILT_CAL_MAX_POSES)
            tiltCalStartTwist();
        else if ((tiltCalHolding == false) && ((millis() - tiltCalLastWaitPrintMs) >= 30000))
        {
            tiltCalLastWaitPrintMs = millis();
            if (inMainMenu == false)
                tiltCalPrintRemaining();
        }
        break;

    case TILT_CAL_TWIST: {
        uint8_t step = (tiltCalTwistCount * 5) / tiltCalTwistSamples; // 20% steps
        if (step > tiltCalProgressStep)
        {
            tiltCalProgressStep = step;
            if (step < 5)
                beepPlay(BEEP_CAL_PROGRESS);
        }
        if (tiltCalTwistCount >= tiltCalTwistSamples)
        {
            tiltCalLog("E,%lu,rock,start", millis());
            tiltCalState = TILT_CAL_ROCK;
            tiltCalProgressStep = 0;
            tiltCalLastPromptMs = 0;
            tiltCalLastMotionCountMs = 0;
            beepPlay(BEEP_CAL_STEP_DONE, true);
            systemPrintln("Tilt calibration: twist done. Now rock the pole back and forth, tip on the mark, up to");
            systemPrintln("Tilt calibration: about 30 degrees, in several directions, until the fanfare");
        }
        else if (((millis() - tiltCalLastMotionCountMs) > 3000) && ((millis() - tiltCalLastPromptMs) > 6000))
        {
            tiltCalLastPromptMs = millis();
            beepPlay(BEEP_CAL_TWIST_PROMPT);
        }
        break;
    }

    case TILT_CAL_ROCK: {
        uint32_t progress = min(tiltCalRockCountX, tiltCalRockSamples) + min(tiltCalRockCountY, tiltCalRockSamples);
        uint8_t step = (progress * 5) / (2 * tiltCalRockSamples);
        if (step > tiltCalProgressStep)
        {
            tiltCalProgressStep = step;
            if (step < 5)
                beepPlay(BEEP_CAL_PROGRESS);
        }
        if ((tiltCalRockCountX >= tiltCalRockSamples) && (tiltCalRockCountY >= tiltCalRockSamples))
            tiltCalFinish(true);
        else if (((millis() - tiltCalLastMotionCountMs) > 3000) && ((millis() - tiltCalLastPromptMs) > 6000))
        {
            tiltCalLastPromptMs = millis();
            beepPlay(BEEP_CAL_ROCK_PROMPT);
        }
        break;
    }
    }
}

//----------------------------------------
// Files
//----------------------------------------

// CRC-32 as computed by zlib.crc32() in Python
static uint32_t tiltCalCrc32(uint32_t crc, const uint8_t *data, size_t length)
{
    crc = ~crc;
    while (length--)
    {
        crc ^= *data++;
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
    }
    return ~crc;
}

// Call the given function for each session file. Returns the number of files.
static int tiltCalForEachFile(void (*callback)(const char *path, size_t size))
{
    int count = 0;
    File root = LittleFS.open("/", FILE_READ);
    if (!root)
        return 0;

    File file = root.openNextFile();
    while (file)
    {
        const char *name = file.name();
        if (name[0] == '/')
            name++;
        if (strncmp(name, tiltCalFilePrefix, strlen(tiltCalFilePrefix)) == 0)
        {
            char path[40];
            snprintf(path, sizeof(path), "/%s", name);
            size_t size = file.size();
            file.close();
            count++;
            if (callback != nullptr)
                callback(path, size);
        }
        else
            file.close();
        file = root.openNextFile();
    }
    root.close();
    return count;
}

static void tiltCalPrintFile(const char *path, size_t size)
{
    systemPrintf("  %s  %d bytes\r\n", path, size);
}

// Send a file to the console between marker lines that tiltcal_pull.py looks for
static void tiltCalSendFile(const char *path, size_t size)
{
    File file = LittleFS.open(path, FILE_READ);
    if (!file)
    {
        systemPrintf("#TILTCAL-ERROR %s could not be opened\r\n", path);
        return;
    }

    systemPrintf("\r\n#TILTCAL-BEGIN %s %d\r\n", path, size);
    uint8_t buffer[512];
    uint32_t crc = 0;
    size_t total = 0;
    while (file.available())
    {
        int length = file.read(buffer, sizeof(buffer));
        if (length <= 0)
            break;
        crc = tiltCalCrc32(crc, buffer, length);
        systemWrite(buffer, length);
        total += length;
    }
    file.close();
    systemPrintf("\r\n#TILTCAL-END %s %d %08lX\r\n", path, total, (unsigned long)crc);
}

static void tiltCalDeleteFile(const char *path, size_t size)
{
    LittleFS.remove(path);
}

//----------------------------------------
// Menu: System > Debug hardware > Tilt geometry calibration
//----------------------------------------

void menuTiltCal()
{
    while (1)
    {
        systemPrintln();
        systemPrintln("Menu: Tilt Geometry Calibration");
        systemPrintln();
        systemPrintf("Session: %s", tiltCalStateName[tiltCalState]);
        if (tiltCalState != TILT_CAL_OFF)
            systemPrintf(", %s, %d of %d poses", tiltCalFileName, tiltCalPoseCount, TILT_CAL_MAX_POSES);
        systemPrintln();
        systemPrintf("LittleFS: %d of %d bytes used\r\n", LittleFS.usedBytes(), LittleFS.totalBytes());
        systemPrintln("A running session records only while the menus are closed.");
        systemPrintln();

        systemPrintln("1) Start a session now");
        systemPrintf("2) Start a session at the next power on: %s\r\n",
                     LittleFS.exists(tiltCalAutoStartFileName) ? "Enabled" : "Disabled");
        systemPrintln("3) Stop the session");
        systemPrintln("4) Skip the remaining static poses");
        systemPrintln("5) List session files");
        systemPrintln("d) Send all session files to this console");
        systemPrintln("e) Delete all session files");
        systemPrintln("x) Exit");

        byte incoming = getUserInputCharacterNumber();

        if (incoming == 1)
            tiltCalStart();
        else if (incoming == 2)
        {
            if (LittleFS.exists(tiltCalAutoStartFileName))
                LittleFS.remove(tiltCalAutoStartFileName);
            else
            {
                File file = LittleFS.open(tiltCalAutoStartFileName, FILE_WRITE);
                if (file)
                {
                    file.println("Start a tilt calibration session at power on");
                    file.close();
                }
            }
        }
        else if (incoming == 3)
            tiltCalStop();
        else if (incoming == 4)
        {
            if (tiltCalState == TILT_CAL_STATIC)
            {
                tiltCalHolding = false;
                tiltCalLog("E,%lu,static,skipped with %d poses", millis(), tiltCalPoseCount);
                tiltCalStartTwist();
            }
            else
                systemPrintln("Not recording static poses");
        }
        else if (incoming == 5)
        {
            if (tiltCalForEachFile(tiltCalPrintFile) == 0)
                systemPrintln("No session files");
        }
        else if (incoming == 'd')
        {
            if (tiltCalState != TILT_CAL_OFF)
                systemPrintln("Stop the session first");
            else
            {
                tiltCalForEachFile(tiltCalSendFile);
                systemPrintln("#TILTCAL-DONE");
            }
        }
        else if (incoming == 'e')
        {
            if (tiltCalState != TILT_CAL_OFF)
                systemPrintln("Stop the session first");
            else
            {
                tiltCalForEachFile(tiltCalDeleteFile);
                systemPrintln("Session files deleted");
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
}

#endif // COMPILE_IM19_IMU
